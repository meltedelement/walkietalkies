/**
 * host_task.c - Host and evidence role.
 * Reads command lines from USB serial, replies ok/err, sends a status line
 * covering both boards 5 times a second (see docs/protocol.md). Status and
 * replies never wait for room, so a pulled cable stalls nothing; only the
 * requested stats report waits, for a bounded time.
 * Core 0, priority 3.
 */
#include <string.h>
#include "driver/uart.h"
#include "common.h"
#include "config.h"
#include "host.h"
#include "stats.h"

#define HOST_UART      UART_NUM_0
#define UART_BUF_SIZE  1024
#define REPORT_DRAIN_MS 200   /* 1 kB TX buffer drains in ~90 ms at 115200 */

/* The board the laptop is plugged into: A, unless built as board B */
#ifdef BOARD_IS_B
#define HOST_SELF BOARD_B
#else
#define HOST_SELF BOARD_A
#endif

/* Drop the line if it does not fit: never wait on the host. */
static void send_line(const char *s)
{
    size_t len = strlen(s);
    size_t free_space = 0;
    uart_get_tx_buffer_free_size(HOST_UART, &free_space);
    if (free_space >= len) {
        uart_write_bytes(HOST_UART, s, len);
    }
}

/*
 * The stats report is 1-2 kB, more than the 1 kB TX buffer, so it is sent
 * a line at a time and waits for room. Only on request, and the UART always
 * drains at 115200 baud (no flow control), so the wait is bounded: under
 * 180 ms for the largest report. The next status line is just late.
 */
static void send_report(const char *report)
{
    const char *p = report;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) + 1 : strlen(p);
        uart_write_bytes(HOST_UART, p, len);
        if (!nl) uart_write_bytes(HOST_UART, "\n", 1);
        p += len;
    }
    /* Let the buffer drain so the "end" line and the next status line have
     * room and are not dropped by send_line(). Bounded like the writes. */
    uart_wait_tx_done(HOST_UART, pdMS_TO_TICKS(REPORT_DRAIN_MS));
}

static void handle_line(const char *line)
{
    command_t cmd = {0};
    char reply[HOST_LINE_MAX];

    switch (protocol_parse(line, HOST_SELF, &cmd, reply, sizeof(reply))) {
    case PARSE_QUEUE:
        /* A command for the other board can only go over the BLE link. If it
         * is down, refuse now rather than hold the command: a held one would
         * change the other board seconds later, at a surprising moment. The
         * link state comes from the latest status (the control task fills it). */
        if (cmd.target != HOST_SELF) {
            status_t st;
            if (xQueuePeek(g_status_queue, &st, 0) != pdTRUE || !st.link) {
                strncpy(reply, "err link down", sizeof(reply));
                break;
            }
        }
        /* This board's vol/mute, or a command A's control task relays to B */
        if (xQueueSend(g_cmd_queue, &cmd, 0) != pdTRUE) {
            strncpy(reply, "err busy", sizeof(reply));
        }
        break;
    case PARSE_LOCAL:
        if (cmd.type == CMD_STRESS) {
            stress_set(cmd.value != 0);
        } else {
            /* "stats <this board>": reply first, then the report, then "end" */
            static char report[STATS_REPORT_MAX];
            stats_report(report, sizeof(report));
            strncat(reply, "\n", sizeof(reply) - strlen(reply) - 1);
            send_line(reply);
            send_report(report);
            strncpy(reply, "end", sizeof(reply));
        }
        break;
    case PARSE_ERROR:
        break;
    }
    strncat(reply, "\n", sizeof(reply) - strlen(reply) - 1);
    send_line(reply);
}

void host_task(void *arg)
{
    (void)arg;
    char line[HOST_LINE_MAX];
    size_t pos = 0;
    static char status_buf[HOST_STATUS_MAX];
    status_t st;

    uart_config_t cfg = {
        .baud_rate = HOST_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(HOST_UART, UART_BUF_SIZE, UART_BUF_SIZE, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(HOST_UART, &cfg));

    TickType_t next_status = xTaskGetTickCount();

    for (;;) {
        /* Read whatever arrived, waiting at most until the next status line */
        TickType_t now = xTaskGetTickCount();
        TickType_t wait = (int32_t)(next_status - now) > 0 ? next_status - now : 0;
        uint8_t c;
        while (uart_read_bytes(HOST_UART, &c, 1, wait) == 1) {
            wait = 0;
            if (c == '\r') continue;
            if (c == '\n') {
                line[pos] = '\0';
                if (pos > 0) handle_line(line);
                pos = 0;
            } else if (pos < sizeof(line) - 1) {
                line[pos++] = (char)c;
            }
        }

        if ((int32_t)(xTaskGetTickCount() - next_status) >= 0) {
            next_status += pdMS_TO_TICKS(HOST_STATUS_PERIOD_MS);
            if (xQueuePeek(g_status_queue, &st, 0) == pdTRUE) {
                protocol_format_status(&st, HOST_SELF, status_buf, sizeof(status_buf));
                send_line(status_buf);
            }
        }
    }
}
