/**
 * host_task.c - Host and evidence role.
 * Reads command lines from USB serial, replies ok/err, sends a status line
 * 5 times a second. Writes never block, so a pulled cable stalls nothing.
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

static void handle_line(const char *line)
{
    command_t cmd = {0};
    char reply[HOST_LINE_MAX];

    switch (protocol_parse(line, &cmd, reply, sizeof(reply))) {
    case PARSE_QUEUE:
        if (xQueueSend(g_cmd_queue, &cmd, 0) != pdTRUE) {
            strncpy(reply, "err busy", sizeof(reply));
        }
        break;
    case PARSE_LOCAL:
        if (strcmp(reply, "stress") == 0) {
            stress_set(cmd.value != 0);
            strncpy(reply, "ok", sizeof(reply));
        } else {
            static char report[1024];
            stats_report(report, sizeof(report));
            send_line(report);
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
    char status_buf[128];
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
                protocol_format_status(&st, status_buf, sizeof(status_buf));
                send_line(status_buf);
            }
        }
    }
}
