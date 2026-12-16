/** test_arbiter.c - two arbiters, one delayed link (see README.md). */
#include <stdio.h>
#include <string.h>
#include "arbiter.h"
#include "config.h"

/* ---------- The world ---------- */

typedef struct { uint32_t due; ctrl_msg_t m; } pkt_t;
typedef struct { pkt_t q[256]; int head, tail; uint32_t last_due; } pipe_t;

static uint32_t now;
static arbiter_t A, B;
static pipe_t to_a, to_b;
static uint32_t audio_to_a[256]; static int audio_head, audio_tail; static uint32_t audio_last;
static int blink_a, blink_b;
static uint32_t lat_min, lat_max;
static bool b_dead, drop_msgs;
static uint32_t overlap_ms;
static int failures;
static const char *scenario;
static uint32_t rng = 1;

#define CHECK(c) do { if (!(c)) { printf("    FAIL [%s] t=%u: %s\n", scenario, (unsigned)now, #c); failures++; } } while (0)

static uint32_t rnd(void) { rng = rng * 1664525u + 1013904223u; return rng >> 8; }
static uint32_t latency(void) { return lat_min + (lat_max > lat_min ? rnd() % (lat_max - lat_min + 1) : 0); }

static void push_msg(pipe_t *p, const ctrl_msg_t *m)
{
    if (drop_msgs) return;
    uint32_t due = now + latency();
    if (due < p->last_due) due = p->last_due;          /* the link keeps order */
    p->last_due = due;
    p->q[p->tail % 256] = (pkt_t){ due, *m };
    p->tail++;
}

static void dispatch(bool from_a, const arb_out_t *o)
{
    if (o->has_msg) push_msg(from_a ? &to_b : &to_a, &o->msg);
    if (o->blink) { if (from_a) blink_a++; else blink_b++; }
}

static void reset(const char *name, uint32_t lo, uint32_t hi)
{
    scenario = name; now = 0; lat_min = lo; lat_max = hi;
    memset(&to_a, 0, sizeof to_a); memset(&to_b, 0, sizeof to_b);
    audio_head = audio_tail = 0; audio_last = 0;
    blink_a = blink_b = 0; b_dead = drop_msgs = false; overlap_ms = 0;
    arb_init(&A, ROLE_A); arb_init(&B, ROLE_B);
    arb_out_t o;
    arb_on_link(&A, true, 0, &o);
    arb_on_link(&B, true, 0, &o);
}

static void step(void)
{
    arb_out_t o;
    now++;

    while (to_a.head < to_a.tail && to_a.q[to_a.head % 256].due <= now) {
        arb_on_msg(&A, &to_a.q[to_a.head % 256].m, now, &o); to_a.head++; dispatch(true, &o);
    }
    while (to_b.head < to_b.tail && to_b.q[to_b.head % 256].due <= now) {
        ctrl_msg_t m = to_b.q[to_b.head % 256].m; to_b.head++;
        if (!b_dead) { arb_on_msg(&B, &m, now, &o); dispatch(false, &o); }
    }
    while (audio_head < audio_tail && audio_to_a[audio_head % 256] <= now) {
        audio_head++; arb_on_audio(&A, now);
    }
    if (now % 20 == 0 && !b_dead && arb_talking(&B)) {          /* B's audio, 50 packets/s */
        uint32_t due = now + latency();
        if (due < audio_last) due = audio_last;
        audio_last = due;
        audio_to_a[audio_tail++ % 256] = due;
    }
    if (now % 10 == 0) {
        arb_tick(&A, now, &o); dispatch(true, &o);
        if (!b_dead) { arb_tick(&B, now, &o); dispatch(false, &o); }
    }
    if (arb_talking(&A) && arb_talking(&B)) overlap_ms++;
}

static void run_to(uint32_t t) { while (now < t) step(); }

static void press_a(bool down)   { arb_out_t o; arb_button(&A, down, now, &o); dispatch(true, &o); }
static void press_b(bool down)   { arb_out_t o; arb_button(&B, down, now, &o); dispatch(false, &o); }
static void link_a(bool up)      { arb_out_t o; arb_on_link(&A, up, now, &o); dispatch(true, &o); }
static void link_b(bool up)      { arb_out_t o; arb_on_link(&B, up, now, &o); dispatch(false, &o); }
static bool talk_a(void) { return arb_talking(&A); }
static bool talk_b(void) { return arb_talking(&B); }
static void all_idle(void) { CHECK(A.owner == FLOOR_IDLE && B.owner == FLOOR_IDLE && !talk_a() && !talk_b()); }

/* ---------- Definition-of-done rows ---------- */

static void t_press_a(void)
{
    reset("press and release A", 20, 20);
    run_to(100); press_a(true);
    CHECK(talk_a());                              /* A talks at once          */
    run_to(130); CHECK(B.owner == FLOOR_A);       /* B knows, and listens     */
    run_to(500); press_a(false);
    CHECK(!talk_a());
    run_to(540); all_idle();
    CHECK(A.busy == 0 && B.busy == 0 && overlap_ms == 0);
}

static void t_press_b(void)
{
    reset("press and release B", 20, 20);
    run_to(100); press_b(true);
    run_to(110); CHECK(!talk_b());                /* waiting for the grant    */
    run_to(150); CHECK(talk_b() && A.owner == FLOOR_B);
    run_to(500); press_b(false);
    CHECK(!talk_b());                             /* stops at once            */
    run_to(540); all_idle();
    CHECK(A.busy == 0 && B.busy == 0 && blink_b == 0);
}

static void t_hold_a_press_b(void)
{
    reset("hold A, press B", 20, 20);
    run_to(100); press_a(true);
    run_to(200); press_b(true);
    run_to(300);
    CHECK(B.busy == 1 && blink_b == 1);           /* refused, LED blinks      */
    CHECK(talk_a() && !talk_b() && A.owner == FLOOR_A);
    run_to(400); press_b(false);
    run_to(450); CHECK(talk_a() && A.owner == FLOOR_A && B.busy == 1);
    press_a(false); run_to(520); all_idle();
    CHECK(overlap_ms == 0);
}

static void t_hold_b_press_a(void)
{
    reset("hold B, press A", 20, 20);
    run_to(100); press_b(true);
    run_to(200); CHECK(talk_b());
    press_a(true);
    CHECK(A.busy == 1 && blink_a == 1 && !talk_a());
    run_to(300); CHECK(talk_b() && A.owner == FLOOR_B);
    press_a(false); run_to(400); CHECK(talk_b());
    press_b(false); run_to(460); all_idle();
    CHECK(overlap_ms == 0);
}

static void t_simultaneous(void)
{
    reset("press both together at every offset", 20, 20);
    for (int off = -60; off <= 60; off += 1) {
        uint32_t base = now + 200;
        run_to(base);
        if (off < 0) { press_b(true); run_to(base + (uint32_t)-off); press_a(true); }
        else         { press_a(true); run_to(base + (uint32_t)off);  press_b(true); }
        run_to(base + 300);
        CHECK(talk_a() != talk_b());              /* exactly one talker       */
        press_a(false); press_b(false);
        run_to(base + 400); all_idle();
    }
    CHECK(overlap_ms == 0);
    CHECK(A.busy + B.busy == 121);                /* one refusal per attempt  */
}

static void t_b_silent(void)
{
    reset("B switched off while holding PTT (no link event)", 20, 20);
    run_to(100); press_b(true);
    run_to(300); CHECK(talk_b() && A.owner == FLOOR_B);
    uint32_t off = now; b_dead = true;            /* audio stops, no REL      */
    run_to(off + 300); CHECK(A.owner == FLOOR_B); /* not freed too early      */
    run_to(off + 40 + FLOOR_PEER_TIMEOUT_MS + 20);
    CHECK(A.owner == FLOOR_IDLE);                 /* within 500 ms of silence */
    press_a(true); CHECK(talk_a());               /* A can talk again         */
}

static void t_link_drop(void)
{
    reset("switch B off and on: link drops and returns", 20, 20);
    run_to(100); press_b(true); run_to(200); CHECK(talk_b());
    link_b(false); link_a(false);
    CHECK(!talk_b() && A.owner == FLOOR_IDLE);    /* both idle at once        */
    press_a(true);                                /* no link: blink only      */
    CHECK(!talk_a() && blink_a == 1 && A.busy == 0);
    press_a(false);
    arb_init(&B, ROLE_B);                         /* B really was switched off: it rebooted */
    link_a(true); link_b(true);
    all_idle();
    press_a(true); CHECK(talk_a()); run_to(now + 100); press_a(false); run_to(now + 60); all_idle();
    press_b(true); run_to(now + 100); CHECK(talk_b()); press_b(false); run_to(now + 60); all_idle();

    reset("button held while the link comes back does nothing until pressed again", 20, 20);
    link_a(false); link_b(false);
    press_b(true);                                /* held with no link: blink only */
    link_a(true); link_b(true);
    run_to(200); CHECK(!talk_b() && A.owner == FLOOR_IDLE);
    press_b(false); press_b(true); run_to(300);
    CHECK(talk_b());                              /* a fresh press works      */
}

static void t_rapid_b(void)
{
    reset("B releases before the grant arrives", 20, 20);
    run_to(100); press_b(true);
    run_to(110); press_b(false);
    run_to(300); all_idle();
    CHECK(!talk_b() && B.busy == 0 && overlap_ms == 0);

    reset("B presses again before the first grant arrives", 20, 20);
    run_to(100); press_b(true);
    run_to(110); press_b(false);
    run_to(120); press_b(true);                   /* second press, first still in flight */
    run_to(400);
    CHECK(talk_b() && A.owner == FLOOR_B);        /* the second press wins    */
    press_b(false); run_to(460); all_idle();
}

static void t_stale_answer(void)
{
    reset("answer to an old request is ignored", 20, 20);
    run_to(100); press_b(true);
    ctrl_msg_t stale = { CTRL_FLOOR, FLOOR_B, (uint8_t)(B.req_id + 5) };
    arb_out_t o; arb_on_msg(&B, &stale, now, &o);
    CHECK(!talk_b() && B.requesting && !o.has_msg);
}

static void t_req_lost(void)
{
    reset("A never answers: B gives up", 20, 20);
    drop_msgs = true;
    run_to(100); press_b(true);
    run_to(100 + FLOOR_REQ_TIMEOUT_MS - 50); CHECK(B.requesting);
    run_to(100 + FLOOR_REQ_TIMEOUT_MS + 30);
    CHECK(!B.requesting && !talk_b() && blink_b == 1 && B.busy == 0);
}

static void t_talk_limit(void)
{
    if (MAX_TALK_MS == 0) return;
    reset("talk limit frees the floor", 20, 20);
    run_to(100); press_a(true);
    run_to(100 + MAX_TALK_MS - 100); CHECK(talk_a());
    run_to(100 + MAX_TALK_MS + 100);
    CHECK(!talk_a() && A.owner == FLOOR_IDLE && B.owner == FLOOR_IDLE);
    press_b(true); run_to(now + 150); CHECK(talk_b());   /* channel is free again    */
}

/* ---------- Random torture ---------- */

static void t_random(uint32_t seed)
{
    char name[48]; snprintf(name, sizeof name, "random 5-minute run, seed %u", (unsigned)seed);
    reset(name, 5, 40); rng = seed * 7919u + 17;
    uint32_t last_change = 0;
    for (uint32_t t = 0; t < 300000; t++) {
        step();
        if (rnd() % 700 == 0) { press_a(!A.pressed); last_change = now; }
        if (rnd() % 700 == 0) { press_b(!B.pressed); last_change = now; }

        if (talk_a() && talk_b()) { CHECK(0 && "two talkers"); break; }
        if (talk_b() && A.owner != FLOOR_B) { CHECK(0 && "B talks without A's grant"); break; }
        if (!A.pressed && !B.pressed && now - last_change > 300 &&
            !(A.owner == FLOOR_IDLE && B.owner == FLOOR_IDLE && !talk_a() && !talk_b())) {
            CHECK(0 && "floor stuck after both released"); break;
        }
    }
}

int main(void)
{
    t_press_a(); t_press_b(); t_hold_a_press_b(); t_hold_b_press_a();
    t_simultaneous(); t_b_silent(); t_link_drop(); t_rapid_b();
    t_stale_answer(); t_req_lost(); t_talk_limit();
    for (uint32_t s = 1; s <= 20; s++) t_random(s);
    printf("%s\n", failures ? "SOME CHECKS FAILED" : "all arbitration checks pass");
    return failures ? 1 : 0;
}
