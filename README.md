# CS4447 walkie-talkie

Two FireBeetle ESP32 handsets that talk to each other over Bluetooth Low
Energy with push-to-talk buttons. Mic audio is sampled at 16 kHz, compressed
4:1 with IMA ADPCM and sent in 20 ms packets. A laptop plugged into board A
over USB shows live status for both boards and sends commands to either;
board A relays board B's over BLE. FreeRTOS on ESP-IDF, written in C.

Design and reasons: `docs/architecture.md`; optional MQTT telemetry: `docs/mqtt.md`. Requirements and evidence:
`docs/requirements-map.md`.

## Repository layout

| Folder | Contents | Submission |
| --- | --- | --- |
| `embedded/walkie/` | Main firmware, one folder per role under `src/` | Zip 1 (with `tests/`) |
| `embedded/tests/` | Laptop simulators (`*_sim`, `*_test` with a Makefile) and small hardware test targets (`tone_test`, `loopback_test`, `ble_ping`) | Zip 1 |
| `host/` | Laptop app (`walkie_host.py`) | Zip 2 |
| `docs/` | Requirement map, protocols, wiring, architecture diagram | Slides |
| `evidence/` | Timing and disconnect logs, run-time stats, build size | Slides |
| `slides/` | Interview deck | Deck |

## Who owns what

| Role | Folders |
| --- | --- |
| Audio | `src/audio/`, `tests/tone_test/`, `tests/loopback_test/` |
| Bluetooth and control | `src/radio/` (BLE link), `src/control/`, `tests/ble_ping/` |
| Host and evidence | `src/host/`, `src/stats/`, `host/`, `evidence/`, `slides/` |
| Everyone (agree first) | `include/common.h`, `include/config.h`, `include/pins.h` |

## Tasks

| Task | Priority | Core | Trigger | Stack (bytes) | Min free, measured |
| --- | --- | --- | --- | --- | --- |
| Capture | 10 | 1 | ADC DMA block, every 20 ms | 4096 | 2836 |
| Playback | 10 | 1 | Speaker ISR frees a buffer, every 20 ms | 4096 | 3148 |
| Radio (audio over BLE) | 7 | 0 | TX queue item / BLE receive | 4096 | 3384 |
| BLE link (`blelink`) | 6 | 0 | Control message on `g_ctrl_tx_queue` | 3072 | 1612 |
| Control | 5 | 1 | PTT notification / command queue | 3072 | 2408 |
| Host comms | 3 | 0 | Serial line / status every 200 ms | 4096 | 2900 |
| Stress (test only) | 2 | 1 | `stress a on` | 2048 | 1520 |
| Stats | 1 | 0 | Every 5 s | 4096 | 2904 |

| Interrupt | Does | Hands over with |
| --- | --- | --- |
| PTT button (GPIO any edge) | Nothing but notify | `xTaskNotifyFromISR` → control task debounces |
| Speaker timer, 16 kHz | Writes one sample to the DAC | `vTaskNotifyGiveFromISR` once per 20 ms block → playback task |
| Mic ADC DMA frame done | Nothing but notify (a second callback counts frames dropped when the pool is full) | `vTaskNotifyGiveFromISR` → capture task |

Numbers live in `embedded/walkie/include/config.h`. "Min free" is from the
`stats a` report on board A (`evidence/logs/stress-test.csv`, 16 Dec, real
audio over BLE, lowest of the three reports in that log).

## Build and flash

With PlatformIO, build and flash (find the port with `pio device list`). The
boards need different builds: A is the one with the laptop, B is the other.

```bash
cd embedded/walkie
pio run -e firebeetle32   -t upload --upload-port /dev/cu.usbserial-XXXX   # board A
pio run -e firebeetle32_b -t upload --upload-port /dev/cu.usbserial-XXXX   # board B
```

If you built before Bluetooth was added, delete `embedded/walkie/sdkconfig.firebeetle32*`
first: `sdkconfig.defaults` is only read when that file does not exist.

The project path must not contain spaces: ESP-IDF refuses to build there.

## Host app

One-off setup, from the repo root (`.venv/` is git-ignored):

```bash
python3 -m venv .venv && .venv/bin/pip install -r host/requirements.txt
```

Run it (find the port with `pio device list`):

```bash
.venv/bin/python host/walkie_host.py /dev/cu.usbserial-XXXX
```

Add `--log` to save the session as CSV in `evidence/logs/`. Commands name a
board, e.g. `vol b 4`, `mute a on`, `stress a on`, `stats a`; type `help` in
the app for the list. Full protocol: `docs/protocol.md`.

## Demo

1. Two boards talking with push-to-talk; laptop shows both boards' status and changes each board's volume.
2. Press both buttons: the second is refused (`busy` goes up), the first keeps talking.
3. `stress a on` mid-call: `stats a` shows the stress task taking ~90% of core 1, while the capture and playback periods stay at 20 ms and `under=0 over=0`.
4. Quit the host app mid-call and start it again: audio keeps flowing and the counters carry on (pulling A's cable would power A off). Pull the cable afterwards to show the app reconnects by itself.
