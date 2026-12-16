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
#define CORE_COMMS           0   /* Wi-Fi/ESP-NOW stack already lives here            */

/* ---------- Priorities (higher = more urgent) ---------- */
#define PRIO_CAPTURE         10  /* a missed block is lost audio                     */
#define PRIO_PLAYBACK        10  /* a late block is an audible click                 */
#define PRIO_RADIO           7   /* 50 packets/s, queues absorb a few ms of jitter    */
#define PRIO_CONTROL         5   /* human-speed events                               */
#define PRIO_HOST            3   /* display only, must survive the cable being pulled */
#define PRIO_STATS           1   /* reporting only                                   */
#define PRIO_STRESS          2   /* CPU hog for the overload test, below everything real */

/* ---------- Stack sizes in bytes (replace with measured high-water marks + margin) ---------- */
#define STACK_CAPTURE        4096
#define STACK_PLAYBACK       4096
#define STACK_RADIO          4096
#define STACK_CONTROL        3072
#define STACK_HOST           4096
#define STACK_STATS          4096
#define STACK_STRESS         2048

/* ---------- Queues ---------- */
#define TX_QUEUE_LEN         8   /* 160 ms of audio */
#define RX_QUEUE_LEN         8
#define RAW_RX_QUEUE_LEN     8   /* ESP-NOW callback -> radio task */
#define CMD_QUEUE_LEN        8
#define JB_START_PACKETS     3   /* jitter buffer: start playing at 60 ms queued */
#define JB_MAX_FILL          5   /* lost packets in a row to replace with silence; more = a new sender */

/* ---------- Control ---------- */
#define DEBOUNCE_MS          20
#define CONTROL_PERIOD_MS    10
#define RX_ACTIVE_TIMEOUT_MS 200 /* no packet for this long -> leave RX state */
#define DEFAULT_VOLUME       6
#define DEFAULT_CHANNEL      0
#define MAX_VOLUME           10
#define MAX_CHANNEL          9

/* ---------- Host link ---------- */
#define HOST_BAUD            115200
#define HOST_STATUS_PERIOD_MS 200  /* 5 status lines per second */
#define HOST_LINE_MAX        64

/* ---------- Stats / stress ---------- */
#define STATS_PERIOD_MS      5000
#define STRESS_CORE          CORE_AUDIO /* hog the audio core: the hardest version of the test */
#define STRESS_BUSY_MS       95         /* busy 95 ms, sleep 5 ms so the idle task still runs  */
#define STRESS_REST_MS       5
