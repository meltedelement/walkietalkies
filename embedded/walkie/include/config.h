/**
 * config.h - every tuning number in one place (no magic numbers in src/).
 * The priority/core/stack table here is the one on the task slide.
 */
#pragma once

/* ---------- Audio timing ---------- */
#define SAMPLE_RATE_HZ       16000
#define BLOCK_MS             20
#define SAMPLES_PER_BLOCK    (SAMPLE_RATE_HZ * BLOCK_MS / 1000)   /* 320 */

/* ---------- Mic ---------- */
#define MIC_OVERSAMPLE       2   /* ADC runs at 32 kHz: its DMA driver refuses less than 20 kHz */
#define MIC_POOL_FRAMES      4   /* frames that can wait for the capture task: 80 ms */
#define MIC_GAIN             16  /* 12-bit readings to 16-bit samples. TODO: tune with the real mic */
#define DC_FILTER_SHIFT      8   /* DC average over 2^8 samples: removes sound below about 10 Hz */

/* ---------- Speaker ---------- */
#define SPEAKER_TIMER_HZ     10000000  /* 0.1 us ticks: 625 per sample at 16 kHz */
#define DAC_SILENCE          128       /* middle of the DAC's 0-255 range        */

/* ---------- Cores ---------- */
#define CORE_AUDIO           1   /* hard 20 ms deadlines, nothing else that can stall */
#define CORE_COMMS           0   /* the Bluetooth stack already lives here            */

/* ---------- Priorities (higher = more urgent) ---------- */
#define PRIO_CAPTURE         10  /* a missed block is lost audio                     */
#define PRIO_PLAYBACK        10  /* a late block is an audible click                 */
#define PRIO_RADIO           7   /* 50 packets/s, queues absorb a few ms of jitter    */
#define PRIO_CONTROL         5   /* human-speed events                               */
#define PRIO_HOST            3   /* display only, must survive the cable being pulled */
#define PRIO_STATS           1   /* reporting only                                   */
#define PRIO_BLELINK         6   /* control messages between boards: human-speed, but above host */
#define PRIO_MQTT            1   /* optional telemetry: nothing depends on it         */
#define PRIO_STRESS          2   /* CPU hog for the overload test, below everything real */

/* ---------- Stack sizes in bytes (replace with measured high-water marks + margin) ---------- */
#define STACK_CAPTURE        4096
#define STACK_PLAYBACK       4096
#define STACK_RADIO          4096
#define STACK_CONTROL        3072
#define STACK_HOST           4096
#define STACK_STATS          4096
#define STACK_BLELINK        3072
#define STACK_STRESS         2048
#define STACK_MQTT           4096

/* ---------- Queues ---------- */
#define TX_QUEUE_LEN         8   /* 160 ms of audio */
#define RX_QUEUE_LEN         8
#define RAW_RX_QUEUE_LEN     8   /* BLE receive callback -> radio task */
#define CMD_QUEUE_LEN        8
#define CTRL_QUEUE_LEN       8   /* board-to-board control messages, each direction */
#define JB_START_PACKETS     3   /* jitter buffer: start playing at 60 ms queued */
#define JB_CATCH_UP_BLOCKS   25  /* more than that queued for this long (0.5 s): skip a packet to cut the delay */
#define JB_MAX_FILL          5   /* lost packets in a row to replace with silence; more = a new sender */

/* ---------- Loss counting (seq_track.h) ---------- */
#define SEQ_MAX_GAP          50   /* a forward gap up to this is loss (50 = 1 s of audio)   */
#define SEQ_SILENCE_MS       500  /* quiet this long: next packet starts a new baseline     */

/* ---------- Control ---------- */
#define DEBOUNCE_MS          20
#define CONTROL_PERIOD_MS    10
#define RX_ACTIVE_TIMEOUT_MS 200 /* no packet for this long -> leave RX state */
#define DEFAULT_VOLUME       6
#define MAX_VOLUME           10

/* ---------- Talk arbitration (docs/talk-arbitration.md) ---------- */
#define FLOOR_PEER_TIMEOUT_MS 500   /* A frees the floor if B sends no audio for this long    */
#define FLOOR_REQ_TIMEOUT_MS  500   /* B gives up if A has not answered its REQ in this time  */
#define MAX_TALK_MS           60000 /* free the floor after this long held; 0 = no limit      */
#define LED_BLINK_MS          300   /* blink after a refused press: total time ...            */
#define LED_BLINK_HALF_MS     50    /* ... and on/off phase length                            */

/* ---------- BLE link between the boards (src/radio/ble_link.c) ---------- */
#define BLE_CONN_ITVL_MIN    12   /* x 1.25 ms = 15 ms: a REQ/FLOOR round trip is 1-2 intervals */
#define BLE_CONN_ITVL_MAX    16   /* x 1.25 ms = 20 ms: one audio block, so packets do not bunch up */
#define BLE_LL_OCTETS        251  /* longest link-layer packet: an audio packet goes in one piece */
#define BLE_LL_TIME_US       2120 /* air time of that packet at 1 Mbit/s                        */
#define BLE_AUDIO_BACKLOG_MAX 8   /* packets waiting in NimBLE, 160 ms: more = drop new audio (the controller holds a few too) */
#define BLE_SUPERVISION_TIMEOUT 200  /* x 10 ms = 2 s: how long a dead link takes to be noticed */
#define BLE_WRITE_TIMEOUT_MS 300  /* wait this long for A's write to be acknowledged            */
#define STATUS_RELAY_MS      200  /* B sends its counters to A this often (5 per second)         */

/* ---------- Host link ---------- */
#define HOST_BAUD            115200
#define HOST_STATUS_PERIOD_MS 200  /* 5 status lines per second */
#define HOST_LINE_MAX        64   /* command and reply lines */
#define HOST_STATUS_MAX      320  /* status line with both boards, worst case ~280 */

/* ---------- MQTT telemetry (optional, src/stats/mqtt_task.c) ---------- */
#define MQTT_PERIOD_MS       5000
#define MQTT_ACK_TIMEOUT_MS  3000  /* no acknowledgement by then: keep the sample, try later */
#define MQTT_ACK_POLL_MS     20
#define TELEMETRY_BUF_LEN    60    /* samples kept while offline: 5 minutes, then oldest go */

/* ---------- Stats / stress ---------- */
#define STATS_PERIOD_MS      5000
#define STRESS_CORE          CORE_AUDIO /* hog the audio core: the hardest version of the test */
#define STRESS_BUSY_MS       95         /* busy 95 ms, sleep 5 ms so the idle task still runs  */
#define STRESS_REST_MS       5
