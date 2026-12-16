/**
 * fake_board.c - runs the real mqtt_task.c on the laptop against a local broker,
 * with invented status numbers. Wi-Fi is pretended; publishing uses mosquitto_pub.
 *   ./fake_board <seconds> [port]      (real time: one sample every 5 s)
 */
#define _DEFAULT_SOURCE
#include <arpa/inet.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "common.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "telemetry_task.h"

QueueHandle_t g_status_queue;
const char *const WIFI_EVENT = "WIFI_EVENT";

static int s_port = 1883, s_seconds = 60;
static esp_event_handler_t s_on_mqtt;
static bool s_up;
static int s_pending_ack;

int64_t esp_timer_get_time(void)
{
    static struct timespec start;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (!start.tv_sec) start = now;
    return (int64_t)(now.tv_sec - start.tv_sec) * 1000000 + (now.tv_nsec - start.tv_nsec) / 1000;
}

TickType_t xTaskGetTickCount(void) { return (TickType_t)(esp_timer_get_time() / 1000); }

static bool broker_reachable(void)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons((uint16_t)s_port) };
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    bool ok = connect(fd, (struct sockaddr *)&a, sizeof a) == 0;
    close(fd);
    return ok;
}

void vTaskDelay(TickType_t ticks)
{
    usleep(ticks * 1000);
    if (s_pending_ack) {
        struct { int msg_id; } ev = { s_pending_ack };
        s_pending_ack = 0;
        s_on_mqtt(NULL, "mqtt", MQTT_EVENT_PUBLISHED, &ev);
    }
}

/* The task's other wait: also where the pretend connection comes and goes */
void vTaskDelayUntil(TickType_t *wake, TickType_t ticks)
{
    *wake += ticks;
    while (xTaskGetTickCount() < *wake) usleep(20000);
    if (xTaskGetTickCount() > (TickType_t)s_seconds * 1000) exit(0);
    bool up = broker_reachable();
    if (up != s_up) {
        s_up = up;
        printf("t=%2us broker %s\n", xTaskGetTickCount() / 1000, up ? "connected" : "DOWN");
        s_on_mqtt(NULL, "mqtt", up ? MQTT_EVENT_CONNECTED : MQTT_EVENT_DISCONNECTED, NULL);
    }
}

BaseType_t xQueuePeek(QueueHandle_t q, void *buf, TickType_t ticks)
{
    (void)q; (void)ticks;
    static uint32_t n;
    n++;
    board_status_t a = { n % 2 ? STATE_TX : STATE_RX, 6, false, (uint16_t)(200 + 37 * (n % 9)),
                         250 * n, n / 3, n / 4, 0, n / 7 };
    board_status_t b = a;
    b.level = (uint16_t)(150 + 53 * (n % 7));
    b.lost = n / 2;
    *(status_t *)buf = (status_t){ .link = true, .floor = n % 2 ? FLOOR_A : FLOOR_B,
                                   .a = a, .b = b, .b_valid = true, .b_age_ms = 100 };
    printf("t=%2us sample %u taken (a.rx=%u)\n", xTaskGetTickCount() / 1000, n, 250 * n);
    return pdTRUE;
}

int esp_mqtt_client_publish(esp_mqtt_client_handle_t c, const char *topic, const char *data,
                            int len, int qos, int retain)
{
    (void)c; (void)retain;
    char cmd[200];
    snprintf(cmd, sizeof cmd, "mosquitto_pub -h 127.0.0.1 -p %d -q %d -t '%s' -s", s_port, qos, topic);
    FILE *p = popen(cmd, "w");
    if (!p) return -1;
    fwrite(data, 1, (size_t)len, p);
    int ok = pclose(p) == 0;
    printf("t=%2us publish %s %s\n", xTaskGetTickCount() / 1000, ok ? "ok  " : "FAIL", data);
    if (!ok) return -1;
    /* mosquitto_pub -q 1 succeeds only once the broker has acknowledged */
    static int id;
    s_pending_ack = ++id;
    return id;
}

esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t *c) { (void)c; return (void *)1; }
esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t c, int32_t id, esp_event_handler_t h, void *arg)
{ (void)c; (void)id; (void)arg; s_on_mqtt = h; return 0; }
esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t c) { (void)c; return 0; }
void vTaskDelete(TaskHandle_t t) { (void)t; exit(1); }
esp_err_t esp_netif_init(void) { return 0; }
void *esp_netif_create_default_wifi_sta(void) { return NULL; }
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *c) { (void)c; return 0; }
esp_err_t esp_event_loop_create_default(void) { return 0; }
esp_err_t esp_event_handler_register(esp_event_base_t b, int32_t i, esp_event_handler_t h, void *a)
{ (void)b; (void)i; (void)h; (void)a; return 0; }
esp_err_t esp_wifi_init(const wifi_init_config_t *c) { (void)c; return 0; }
esp_err_t esp_wifi_set_mode(int m) { (void)m; return 0; }
esp_err_t esp_wifi_set_config(int i, wifi_config_t *c) { (void)i; (void)c; return 0; }
esp_err_t esp_wifi_start(void) { return 0; }
esp_err_t esp_wifi_connect(void) { return 0; }

int main(int argc, char **argv)
{
    if (argc > 1) s_seconds = atoi(argv[1]);
    if (argc > 2) s_port = atoi(argv[2]);
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    mqtt_task(NULL);
}
