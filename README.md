# CS4447 walkie-talkie

Two FireBeetle ESP32 handsets that talk to each other over ESP-NOW with
push-to-talk. Mic audio is sampled at 16 kHz, compressed 4:1 with IMA ADPCM and
sent in 20 ms packets; a laptop app shows live status and sends commands over
USB serial. FreeRTOS on ESP-IDF, written in C.

## Repository layout

| Folder | Contents | Submission |
| --- | --- | --- |
| `embedded/walkie/` | Main firmware, one folder per role under `src/` | Zip 1 (with `tests/`) |
| `embedded/tests/` | Small standalone targets for build steps 1–2 | Zip 1 |
| `embedded/legacy/` | Working BLE streaming / WAV recording firmware (fallback demo) | – |
| `firmware/` | Prebuilt `.bin` files, flashed with `flash.sh` | – |
| `host/` | Laptop app and existing Python tools | Zip 2 |
| `docs/` | Requirement map, protocols, wiring, architecture diagram | Slides |
| `evidence/` | Scope screenshots, timing logs, run-time stats, build size | Slides |
| `slides/` | Interview deck | Deck |

## Who owns what

| Role | Folders |
| --- | --- |
| Audio | `src/audio/`, `tests/tone_test/`, `tests/loopback_test/` |
| Radio and control | `src/radio/`, `src/control/`, `tests/espnow_ping/` |
| Host and evidence | `src/host/`, `src/stats/`, `host/`, `evidence/`, `slides/` |
| Everyone (agree first) | `include/common.h`, `include/config.h`, `include/pins.h` |

## Tasks

| Task | Priority | Core | Trigger | Stack |
| --- | --- | --- | --- | --- |
| Capture | 10 | 1 | ADC DMA block, every 20 ms | 4096 |
| Playback | 10 | 1 | Room in DAC buffer, every 20 ms | 4096 |
| Radio | 7 | 0 | TX queue item / ESP-NOW receive | 4096 |
| Control | 5 | 1 | PTT notification / command queue | 3072 |
| Host comms | 3 | 0 | Serial line / status every 200 ms | 4096 |
| BLE link | 6 | 0 | Control message on `g_ctrl_tx_queue` | 3072 |
| Stress (test only) | 2 | 1 | `stress on` | 2048 |
| Stats | 1 | 0 | Every 5 s | 4096 |

Numbers live in `embedded/walkie/include/config.h`. Replace stack sizes with
measured high-water marks before the resource slide.

## Build and flash

Build machine (PlatformIO):

```bash
cd embedded/walkie && pio run
```

Everyone else, from the repo root:

```bash
sh flash.sh walkie
```

`flash.sh` is the existing script; copy it to the repo root.

## Host app

```bash
cd host && pip install -r requirements.txt && python walkie_host.py /dev/cu.usbserial-XXXX
```

## Demo

1. Two boards talking with push-to-talk; laptop shows status, changes channel and volume.
2. `stress on` with the scope running: period and `under=0 over=0` unchanged.
3. Pull the host cable mid-call: audio keeps flowing; the app reconnects.

## Team

- Audio: _name_
- Radio and control: _name_
- Host and evidence: _name_
