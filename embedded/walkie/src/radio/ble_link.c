/**
 * ble_link.c - Radio and control role. The BLE link between the boards.
 *
 *   Board B = peripheral: advertises one service with two characteristics.
 *   Board A = central: scans for that service, connects, subscribes to both.
 *
 *   Control characteristic (ctrl_msg.h, docs/talk-arbitration.md)
 *     A -> B  GATT write with response      (FLOOR, CTRL_CMD)
 *     B -> A  GATT notification             (REQ, REL, STATUS)
 *   Audio characteristic (audio_packet_t, one packet per message)
 *     A -> B  GATT write without response
 *     B -> A  GATT notification
 *
 * The link layer retransmits until a packet gets through, so nothing is lost on
 * the air while the link is up: a bad link makes packets late instead. Late audio
 * is useless, so ble_link_send_audio() drops new packets once too many are waiting.
 *
 * Connecting, on A: longer packets and a bigger MTU (an audio packet does not fit
 * the defaults) -> find the service -> find both characteristics -> subscribe to
 * audio -> subscribe to control. The link counts as up after that last step, so
 * both boards flip to "up" together with audio ready, and both go back to "down"
 * on any disconnect.
 *
 * Rules: a BLE callback only copies into a queue (or sets a flag) and returns.
 * The control task never calls into here; it uses radio_send_ctrl() /
 * radio_link_up() in ctrl_link.c. Control messages are sent by the task below, one
 * at a time, so order is kept. Audio is sent by the radio task (radio_task.c).
 *
 * The NimBLE host task runs on core 0 (sdkconfig.defaults).
 */
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"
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
static const ble_uuid128_t CTRL_UUID =
    BLE_UUID128_INIT(0x5b, 0x1e, 0x7a, 0x02, 0x6c, 0x2d, 0x4f, 0x90,
                     0x8a, 0x3e, 0x57, 0x41, 0x4c, 0x4b, 0x49, 0x45);
static const ble_uuid128_t AUDIO_UUID =
    BLE_UUID128_INIT(0x5b, 0x1e, 0x7a, 0x03, 0x6c, 0x2d, 0x4f, 0x90,
                     0x8a, 0x3e, 0x57, 0x41, 0x4c, 0x4b, 0x49, 0x45);

/* An audio packet in one ATT message: 1 byte opcode + 2 bytes handle + packet */
#define AUDIO_MTU_MIN (3 + sizeof(audio_packet_t))

static uint8_t           s_own_addr_type;
static uint16_t          s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t          s_ctrl_handle;      /* value handles: ours (B) or B's (A)    */
static uint16_t          s_audio_handle;
static volatile bool     s_subscribed;       /* A has enabled both: audio, then control */
static uint16_t          s_svc_start, s_svc_end;   /* A: handle range of B's service  */
static SemaphoreHandle_t s_write_done;       /* A: given by the write-complete callback */

/* ---------- Link state ---------- */

static void link_set(bool up)
{
    radio_set_link(up);
    ESP_LOGW(TAG, "link %s", up ? "up" : "down");
}

static void start_gap(void);   /* advertise (B) or scan (A) */

/* ---------- Receiving audio (both boards) ---------- */

static void on_audio_mbuf(const struct os_mbuf *om)
{
    audio_packet_t pkt;
    if (OS_MBUF_PKTLEN(om) != sizeof pkt) return;
    if (ble_hs_mbuf_to_flat(om, &pkt, sizeof pkt, NULL) != 0) return;
    radio_on_audio(&pkt);
}

/* ---------- Board B: GATT server ---------- */

/* Write from A. Copy into the audio or control queue and return. */
static int chr_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;

    if (attr == s_audio_handle) {
        on_audio_mbuf(ctxt->om);   /* no response to send, so no error to report */
        return 0;
    }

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
                .uuid       = &CTRL_UUID.u,
                .access_cb  = chr_access,
                .val_handle = &s_ctrl_handle,
                .flags      = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY,
            },
            {
                .uuid       = &AUDIO_UUID.u,
                .access_cb  = chr_access,
                .val_handle = &s_audio_handle,
                .flags      = BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 },
        },
    },
    { 0 },
};

/* ---------- Board A: setting up the link, one step per callback ---------- */

static int on_write_done(uint16_t conn, const struct ble_gatt_error *err,
                         struct ble_gatt_attr *attr, void *arg)
{
    (void)conn; (void)err; (void)attr; (void)arg;
    xSemaphoreGive(s_write_done);   /* done, or failed: either way the next one may go */
    return 0;
}

/* Any step failed: drop the connection and try again from scratch. */
static void give_up(uint16_t conn)
{
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
}

/* Enable notifications. The client characteristic configuration descriptor
 * is the attribute right after the value in a NimBLE-built server (both
 * boards run this same code), so no descriptor discovery is needed. */
static void subscribe(uint16_t conn, uint16_t val_handle, ble_gatt_attr_fn *done)
{
    const uint8_t enable_notify[2] = { 0x01, 0x00 };
    if (ble_gattc_write_flat(conn, val_handle + 1, enable_notify, sizeof enable_notify,
                             done, NULL) != 0) {
        give_up(conn);
    }
}

static int on_ctrl_subscribed(uint16_t conn, const struct ble_gatt_error *err,
                              struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    if (err->status == 0) {
        s_subscribed = true;
        link_set(true);
    } else {
        give_up(conn);
    }
    return 0;
}

static int on_audio_subscribed(uint16_t conn, const struct ble_gatt_error *err,
                               struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    if (err->status == 0) subscribe(conn, s_ctrl_handle, on_ctrl_subscribed);
    else                  give_up(conn);
    return 0;
}

static int on_chr_found(uint16_t conn, const struct ble_gatt_error *err,
                        const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    if (err->status == 0 && chr) {
        if (ble_uuid_cmp(&chr->uuid.u, &CTRL_UUID.u) == 0)  s_ctrl_handle  = chr->val_handle;
        if (ble_uuid_cmp(&chr->uuid.u, &AUDIO_UUID.u) == 0) s_audio_handle = chr->val_handle;
        return 0;
    }
    if (err->status != BLE_HS_EDONE || s_ctrl_handle == 0 || s_audio_handle == 0) {
        ESP_LOGE(TAG, "characteristics not found: is board B running the same version?");
        give_up(conn);
        return 0;
    }
    subscribe(conn, s_audio_handle, on_audio_subscribed);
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
        give_up(conn);
        return 0;
    }
    s_ctrl_handle = s_audio_handle = 0;
    if (ble_gattc_disc_all_chrs(conn, s_svc_start, s_svc_end, on_chr_found, NULL) != 0) {
        give_up(conn);
    }
    return 0;
}

static int on_mtu(uint16_t conn, const struct ble_gatt_error *err, uint16_t mtu, void *arg)
{
    (void)arg;
    if (err->status != 0 || mtu < AUDIO_MTU_MIN) {
        ESP_LOGE(TAG, "MTU exchange failed: status %d, MTU %u", err->status, (unsigned)mtu);
        give_up(conn);
        return 0;
    }
    s_svc_start = s_svc_end = 0;
    if (ble_gattc_disc_svc_by_uuid(conn, &SVC_UUID.u, on_svc_found, NULL) != 0) give_up(conn);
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
        /* Each board asks for its own sending direction. If refused, audio still
         * works, but each packet is cut into 27-byte pieces and costs more air time. */
        if (ble_gap_set_data_len(s_conn, BLE_LL_OCTETS, BLE_LL_TIME_US) != 0) {
            ESP_LOGW(TAG, "long packets refused");
        }
        if (!IS_PERIPHERAL && ble_gattc_exchange_mtu(s_conn, on_mtu, NULL) != 0) give_up(s_conn);
        break;

    case BLE_GAP_EVENT_DISCONNECT:
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        s_subscribed = false;
        link_set(false);                           /* both boards fall back to idle */
        start_gap();
        break;

    case BLE_GAP_EVENT_SUBSCRIBE:                  /* B: A turned control on, its last step */
        if (IS_PERIPHERAL && ev->subscribe.attr_handle == s_ctrl_handle) {
            s_subscribed = ev->subscribe.cur_notify != 0;
            link_set(s_subscribed);
        }
        break;

    case BLE_GAP_EVENT_NOTIFY_RX: {                /* A: audio or a message from B */
        if (ev->notify_rx.attr_handle == s_audio_handle) {
            on_audio_mbuf(ev->notify_rx.om);
            break;
        }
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

/* ---------- Sending audio (called by the radio task) ---------- */

bool ble_link_send_audio(const audio_packet_t *pkt)
{
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || !s_subscribed) return false;

    /* Every packet waiting to go out holds one buffer. The limit keeps a bad link
     * from building up old audio, and keeps buffers free for control messages. */
    if (os_msys_count() - os_msys_num_free() >= BLE_AUDIO_BACKLOG_MAX) return false;

    if (IS_PERIPHERAL) {
        struct os_mbuf *om = ble_hs_mbuf_from_flat(pkt, sizeof *pkt);
        if (!om) return false;
        return ble_gatts_notify_custom(s_conn, s_audio_handle, om) == 0;
    }
    return ble_gattc_write_no_rsp_flat(s_conn, s_audio_handle, pkt, sizeof *pkt) == 0;
}

/* ---------- Sending control messages (the only place that does) ---------- */

static bool send_one(const ctrl_frame_t *f)
{
    size_t len = ctrl_frame_len(f->type);
    if (len == 0) return false;
    if (s_conn == BLE_HS_CONN_HANDLE_NONE || !s_subscribed) return false;

    if (IS_PERIPHERAL) {
        struct os_mbuf *om = ble_hs_mbuf_from_flat(f->raw, len);
        if (!om) return false;
        return ble_gatts_notify_custom(s_conn, s_ctrl_handle, om) == 0;
    }

    xSemaphoreTake(s_write_done, 0);                         /* clear any stale give */
    if (ble_gattc_write_flat(s_conn, s_ctrl_handle, f->raw, len, on_write_done, NULL) != 0) {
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
