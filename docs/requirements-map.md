# Brief requirements → walkie-talkie features

Tick a row only when it can be shown live or with captured evidence.
Evidence files are in `evidence/` (see `evidence/logs/README.md`).

| # | Requirement | How it is met | Evidence | Done |
| --- | --- | --- | --- | --- |
| Platform | FreeRTOS + ESP-IDF on FireBeetle-ESP32, compiled language | C firmware, `framework = espidf` (ESP-IDF 6.1) | Repo; `evidence/size/firmware-size.txt` (RAM 8.9%, flash 75.3% of the 1 MB app partition) | [x] |
| 1 | ≥ 3 tasks at clearly different priorities, justified | 7 tasks at priorities 10/10/7/5/3/2/1 (see README task table) | `stats a` report lists every task with core, priority, CPU % and stack headroom (`evidence/logs/stress-test.csv`) | [x] |
| 2 | Short ISR deferring via FromISR APIs | PTT: `ptt_isr.c` → `xTaskNotifyFromISR`, debounced in the control task. Speaker: 16 kHz timer ISR writes one sample, `vTaskNotifyGiveFromISR` once per 20 ms block (`speaker.c`). Mic: ADC conversion-done callback still to do | Code walkthrough; `tone_test` (speaker late blocks and CPU cost); PTT on the board (test 8, needs a button) | [ ] |
| 3 | Queues, incl. one bi-directional exchange | TX/RX audio queues; host → control command queue, control → host status queue (length 1, `xQueueOverwrite`) | Live: `vol a 4` → `ok vol a=4`, then the next status line shows `vol=4` (tested on the board; not in a saved log yet) | [x] |
| 4 | Real-time acquisition and control that never fails | 16 kHz capture and playback every 20 ms on core 1 at priority 10 | Task timing: 20000–20000 µs in every 5 s window, also under stress (`stress-test.csv`). Still needed: real mic/speaker audio, `under=0 over=0` in a two-board call | [ ] |
| 5 | Sensor or actuator | SEN0487 mic (ADC), speaker (DAC via timer ISR), PTT button, LED | Speaker driver plays a test tone in `tone_test` (audio role's test, not re-checked here); mic, PTT and the full walkie still to show | [ ] |
| 6 | Host link with own protocol, display + commands, survives disconnects | USB serial text protocol to board A (`docs/protocol.md`); commands name a board (A will relay B's over BLE); `host/walkie_host.py` split-screen app, reconnects by itself | `evidence/logs/disconnect-reset.csv`: cable pull and reset button, status back within 0.3 s / 0.9 s, app never restarted. Mid-call version once audio works | [x] |
| 7 | Evidence of timing | Timing pins (GPIO16/17), timing log per 5 s and since boot, `stress a on` overload test | `stress-test.csv`: stress task 94% of core 1, audio periods unchanged. Still needed: scope screenshots of the timing pins | [ ] |
| Optional | MQTT + Grafana in its own task | `stats/mqtt_task.c`: board A publishes link stats over Wi-Fi every 5 s to the course broker, buffering while offline (`docs/mqtt.md`) | Messages seen on the course broker. Still needed: saved log, timing with Wi-Fi on, Grafana panel | [ ] |
| Stretch | RT tasks on one core, comms on the other | Audio + control on core 1; BLE, host, stats on core 0 | `stats a` core column (`stress-test.csv`) | [x] |

## Notes for the interview

- Capture and playback are still stubs in the walkie firmware: their timing is
  real (task wake-ups, timing pins), the ADC/DAC work is not in yet. Say so
  if the stress numbers come up.
- A single 1.6 ms disturbance happens about 20–25 s after every boot with
  the board idle (likely Wi-Fi start-up in the old ESP-NOW radio code, which
  BLE replaces). The per-period timing makes it visible instead of hiding it.
