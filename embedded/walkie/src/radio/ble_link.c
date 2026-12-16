/**
 * ble_link.c - Radio and control role. The BLE control link between the boards
 * (docs/talk-arbitration.md). Carries control frames (ctrl_msg.h) only, never audio.
 *
 *   Board B = peripheral: advertises one service with one characteristic.
 *   Board A = central: scans for that service, connects, subscribes.
 *
 *   A -> B  GATT write with response   (FLOOR, CTRL_CMD)
 *   B -> A  GATT notification          (REQ, REL, STATUS)
 *
 * Link-layer retransmission means a message is only lost if the link drops.
 * The link counts as up once A has subscribed, so both boards flip to "up"
 * together and both go back to "down" on any disconnect.
 *
 * Rules, same as the ESP-NOW side: a BLE callback only copies into a queue (or
 * sets a flag) and returns. The control task never calls into here; it uses
 * radio_send_ctrl() / radio_link_up() in ctrl_link.c. The task below does the
 * actual sending, one message at a time, so order is kept.
 *
 * NimBLE host runs on core 0 (menuconfig default), next to Wi-Fi.
 */
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "common.h"
#include "config.h"
#include "radio.h"

#ifdef BOARD_IS_B
#define IS_PERIPHERAL 1
#else
#define IS_PERIPHERAL 0
#endif

static const char *TAG = "ble_link";

/* Random 128-bit UUIDs for this project (little-endian byte order, as NimBLE wants) */
static const ble_uuid128_t SVC_UUID =
    BLE_UUID128_INIT(0x5b, 0x1e, 0x7a, 0x01, 0x6c, 0x2d, 0x4f, 0x90,
                     0x8a, 0x3e, 0x57, 0x41, 0x4c, 0x4b, 0x49, 0x45);
static const ble_uuid128_t CHR_UUID =
    BLE_UUID128_INIT(0x5b, 0x1e, 0x7a, 0x02, 0x6c, 0x2d, 0x4f, 0x90,
                     0x8a, 0x3e, 0x57, 0x41, 0x4c, 0x4b, 0x49, 0x45);

static uint8_t           s_own_addr_type;
static uint16_t          s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t          s_chr_handle;       /* value handle: ours (B) or B's (A)     */
static volatile bool     s_subscribed;       /* A has enabled notifications           */
static uint16_t          s_svc_start, s_svc_end;   /* A: handle range of B's service  */
static SemaphoreHandle_t s_write_done;       /* A: given by the write-complete callback */

/* ---------- Link state ---------- */

static void link_set(bool up)
{
    radio_set_link(up);
    ESP_LOGW(TAG, "link %s", up ? "up" : "down");
}

static void start_gap(void);   /* advertise (B) or scan (A) */

/* ---------- Board B: GATT server ---------- */

/* Write from A. Copy into the control queue and return. */
static int chr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn; (void)attr; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;

    uint8_t  buf[CTRL_FRAME_MAX];
    uint16_t len = OS_MBUF_PKTLEN(ctxt->om);
    if (len == 0 || len > sizeof buf) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof buf, NULL) != 0) return BLE_ATT_ERR_UNLIKELY;
    if (!radio_on_ctrl_frame(buf, len)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    return 0;
}

static const struct ble_gatt_svc_def GATT_SVCS[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &SVC_UUID.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid       = &CHR_UUID.u,
                .access_cb  = chr_access,
                .val_handle = &s_chr_handle,
                .flags      = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 },
        },
    },
    { 0 },
};

/* ---------- Board A: finding the characteristic ---------- */

static int on_write_done(uint16_t conn, const struct ble_gatt_error *err,
                         struct ble_gatt_attr *attr, void *arg)
{
    (void)conn; (void)err; (void)attr; (void)arg;
    xSemaphoreGive(s_write_done);   /* done, or failed: either way the next one may go */
    return 0;
}

static int on_subscribed(uint16_t conn, const struct ble_gatt_error *err,
                         struct ble_gatt_attr *attr, void *arg)
{
    (void)conn; (void)attr; (void)arg;
    if (err->status == 0) {
        s_subscribed = true;
        link_set(true);
    } else {
        ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);   /* try again from scratch */
    }
    return 0;
}

static int on_chr_found(uint16_t conn, const struct ble_gatt_error *err,
                        const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    if (err->status == 0 && chr) {
        s_chr_handle = chr->val_handle;
        return 0;
    }
    if (err->status != BLE_HS_EDONE || s_chr_handle == 0) {
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
    }
    /* Enable notifications. The client characteristic configuration descriptor
     * is the attribute right after the value in a NimBLE-built server (both
     * boards run this same code), so no descriptor discovery is needed. */
    const uint8_t enable_notify[2] = { 0x01, 0x00 };
    if (ble_gattc_write_flat(conn, s_chr_handle + 1, enable_notify, sizeof enable_notify,
                             on_subscribed, NULL) != 0) {
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    }
    return 0;
}

static int on_svc_found(uint16_t conn, const struct ble_gatt_error *err,
                        const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    if (err->status == 0 && svc) {
        s_svc_start = svc->start_handle;
        s_svc_end   = svc->end_handle;
        return 0;
    }
    if (err->status != BLE_HS_EDONE || s_svc_start == 0) {
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
    }
    s_chr_handle = 0;
    if (ble_gattc_disc_chrs_by_uuid(conn, s_svc_start, s_svc_end, &CHR_UUID.u, on_chr_found, NULL) != 0) {
        ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
    }
    return 0;
}

/* ---------- GAP events (both boards) ---------- */

static int gap_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    switch (ev->type) {

    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status != 0) {            /* failed: try again */
            s_conn = BLE_HS_CONN_HANDLE_NONE;
            start_gap();
            break;
        }
        s_conn = ev->connect.conn_handle;
        s_subscribed = false;
        if (!IS_PERIPHERAL) {                      /* A: look for the control characteristic */
            s_svc_start = s_svc_end = 0;
            if (ble_gattc_disc_svc_by_uuid(s_conn, &SVC_UUID.u, on_svc_found, NULL) != 0) {
                ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
            }
        }
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        s_subscribed = false;
        link_set(false);                           /* both boards fall back to idle */
        start_gap();
        break;

    case BLE_GAP_EVENT_SUBSCRIBE:                  /* B: A turned notifications on */
        if (IS_PERIPHERAL && ev->subscribe.attr_handle == s_chr_handle) {
            s_subscribed = ev->subscribe.cur_notify != 0;
            link_set(s_subscribed);
        }
        break;

    case BLE_GAP_EVENT_NOTIFY_RX: {                /* A: a message from B */
        uint8_t  buf[CTRL_FRAME_MAX];
        uint16_t len = OS_MBUF_PKTLEN(ev->notify_rx.om);
        if (len > 0 && len <= sizeof buf &&
            ble_hs_mbuf_to_flat(ev->notify_rx.om, buf, sizeof buf, NULL) == 0) {
            radio_on_ctrl_frame(buf, len);   /* malformed: dropped there */
        }
        break;
    }

    case BLE_GAP_EVENT_ADV_COMPLETE:
        start_gap();
        break;

    case BLE_GAP_EVENT_DISC: {                     /* A: an advertiser; is it B? */
        struct ble_hs_adv_fields f;
        if (ble_hs_adv_parse_fields(&f, ev->disc.data, ev->disc.length_data) != 0) break;
        bool match = false;
        for (int i = 0; i < f.num_uuids128; i++) {
            if (ble_uuid_cmp(&f.uuids128[i].u, &SVC_UUID.u) == 0) match = true;
        }
        if (!match) break;
        ble_gap_disc_cancel();
        struct ble_gap_conn_params cp = {
            .scan_itvl = 0x10, .scan_window = 0x10,
            .itvl_min = BLE_CONN_ITVL_MIN, .itvl_max = BLE_CONN_ITVL_MAX,
            .latency = 0, .supervision_timeout = BLE_SUPERVISION_TIMEOUT,
            .min_ce_len = 0, .max_ce_len = 0,
        };
        if (ble_gap_connect(s_own_addr_type, &ev->disc.addr, 3000, &cp, gap_event, NULL) != 0) {
            start_gap();
        }
        break;
    }

    case BLE_GAP_EVENT_DISC_COMPLETE:
        start_gap();
        break;

    default:
        break;
    }
    return 0;
}

/* B advertises, A scans. Called at start and after every disconnect or failure. */
static void start_gap(void)
{
    if (IS_PERIPHERAL) {
        struct ble_hs_adv_fields f = {0};
        f.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
        f.uuids128 = (ble_uuid128_t *)&SVC_UUID;
        f.num_uuids128 = 1;
        f.uuids128_is_complete = 1;
        if (ble_gap_adv_set_fields(&f) != 0) return;
        struct ble_gap_adv_params ap = {
            .conn_mode = BLE_GAP_CONN_MODE_UND,
            .disc_mode = BLE_GAP_DISC_MODE_GEN,
        };
        int rc = ble_gap_adv_start(s_own_addr_type, NULL, BLE_HS_FOREVER, &ap, gap_event, NULL);
        if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGE(TAG, "adv start rc=%d", rc);
    } else {
        struct ble_gap_disc_params dp = { .filter_duplicates = 1, .passive = 0 };
        int rc = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &dp, gap_event, NULL);
        if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGE(TAG, "scan start rc=%d", rc);
    }
}

static void on_sync(void)
{
    ble_hs_id_infer_auto(0, &s_own_addr_type);
    start_gap();
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();               /* returns only when nimble_port_stop() is called */
    nimble_port_freertos_deinit();
}

void ble_link_init(void)
{
    s_write_done = xSemaphoreCreateBinary();
    configASSERT(s_write_done);

    ESP_ERROR_CHECK(nimble_port_init());
    ble_hs_cfg.sync_cb = on_sync;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    if (IS_PERIPHERAL) {
        ESP_ERROR_CHECK(ble_gatts_count_cfg(GATT_SVCS));
        ESP_ERROR_CHECK(ble_gatts_add_svcs(GATT_SVCS));
    }
    ble_svc_gap_device_name_set(IS_PERIPHERAL ? "walkie-b" : "walkie-a");
    nimble_port_freertos_init(host_task);
}

/* ---------- Sending (the only place that sends) ---------- */

static bool send_one(const ctrl_frame_t *f)
{
    size_t len = ctrl_frame_len(f->type);
    if (len == 0) return false;
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || !s_subscribed) return false;

    if (IS_PERIPHERAL) {
        struct os_mbuf *om = ble_hs_mbuf_from_flat(f->raw, len);
        if (!om) return false;
        return ble_gatts_notify_custom(s_conn, s_chr_handle, om) == 0;
    }

    xSemaphoreTake(s_write_done, 0);                         /* clear any stale give */
    if (ble_gattc_write_flat(s_conn, s_chr_handle, f->raw, len, on_write_done, NULL) != 0) {
        return false;
    }
    /* Wait for the acknowledgement so the next message cannot overtake this one.
     * Bounded: a dead link is the supervision timeout's job, not ours. */
    return xSemaphoreTake(s_write_done, pdMS_TO_TICKS(BLE_WRITE_TIMEOUT_MS)) == pdTRUE;
}

void ble_link_task(void *arg)
{
    (void)arg;
    ctrl_frame_t f;
    for (;;) {
        xQueueReceive(g_ctrl_tx_queue, &f, portMAX_DELAY);
        if (!send_one(&f)) {
            ESP_LOGW(TAG, "control message type %u not sent (link down or busy)", (unsigned)f.type);
        }
    }
}
