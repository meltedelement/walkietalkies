/** test_telemetry.c - offline buffer and JSON. Prints one worst-case line for a JSON check. */
#include <stdio.h>
#include <string.h>
#include "telemetry.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("    FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static telemetry_buf_t B;

int main(void)
{
    telemetry_sample_t s = {0};
    CHECK(telemetry_oldest(&B) == NULL);
    telemetry_pop(&B);
    CHECK(B.count == 0);

    for (uint32_t i = 0; i < TELEMETRY_BUF_LEN + 7; i++) { s.taken_s = i; telemetry_push(&B, &s); }
    CHECK(B.count == TELEMETRY_BUF_LEN && B.dropped == 7);
    for (uint32_t i = 7; i < TELEMETRY_BUF_LEN + 7; i++) {
        CHECK(telemetry_oldest(&B) && telemetry_oldest(&B)->taken_s == i);
        telemetry_pop(&B);
    }
    CHECK(telemetry_oldest(&B) == NULL);

    char json[TELEMETRY_JSON_MAX];
    s = (telemetry_sample_t){0};
    CHECK(telemetry_json(&s, 0, 0, json, sizeof json) == (int)strlen(json));
    CHECK(!strstr(json, "\"ts\"") && !strstr(json, "\"b\":"));

    board_status_t big = { STATE_RX, 10, true, 65535, UINT32_MAX, UINT32_MAX,
                           UINT32_MAX, UINT32_MAX, UINT32_MAX };
    s.st = (status_t){ .link = true, .floor = FLOOR_B, .a = big, .b = big,
                       .b_valid = true, .b_age_ms = UINT32_MAX };
    s.taken_s = UINT32_MAX;
    int n = telemetry_json(&s, 4000000000LL, UINT32_MAX, json, sizeof json);
    CHECK(n > 0 && n == (int)strlen(json));
    CHECK(telemetry_json(&s, 0, 0, json, 100) == -1);
    CHECK(telemetry_json(&s, 0, 0, json, 0) == -1);

    telemetry_json(&s, 4000000000LL, UINT32_MAX, json, sizeof json);
    printf("%s\n", json);
    fprintf(stderr, "%s (%d bytes worst case)\n", failures ? "FAILED" : "all passed", n);
    return failures != 0;
}
