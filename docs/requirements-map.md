# Brief requirements → walkie-talkie features

Tick a row only when it can be shown live or with captured evidence.
Evidence files are in `evidence/` (see `evidence/logs/README.md`).

| # | Requirement | How it is met | Evidence | Done |
| --- | --- | --- | --- | --- |
| Platform | FreeRTOS + ESP-IDF on FireBeetle-ESP32, compiled language | C firmware, `framework = espidf` (ESP-IDF 6.1), same firmware on both boards (`-DBOARD_IS_B` for B) | Repo; `evidence/size/firmware-size.txt` (board A with MQTT: RAM 12.4%, flash 76.9% of the 1.5 MB app partition; without: 7.4%, 32.7%) | [x] |
| 1 | ≥ 3 tasks at clearly different priorities, justified | 8 tasks at priorities 10/10/7/6/5/3/2/1: capture, playback, radio, BLE link, control, host, stress, stats (README task table) | `stats a` report lists every task with core, priority, CPU % and stack headroom (`evidence/logs/stress-test.csv`) | [x] |
| 2 | Short ISR deferring via FromISR APIs | PTT: `ptt_isr.c` → `xTaskNotifyFromISR`, debounced in the control task. Mic: ADC DMA frame-done callback → `vTaskNotifyGiveFromISR` to the capture task (`mic.c`). Speaker: 16 kHz timer ISR writes one sample, `vTaskNotifyGiveFromISR` once per 20 ms block (`speaker.c`) | Code walkthrough; PTT tested on both boards (floor handover over BLE); audio runs from the mic and speaker interrupts in every capture | [x] |
| 3 | Queues, incl. one bi-directional exchange | Audio TX/RX queues; BLE control TX/RX queues; host → control command queue, control → host status queue (length 1, `xQueueOverwrite`) | `stress-test.csv`: `stress a on` → `ok stress a=on`, and every `stats a` → report; commands for B relayed over BLE and confirmed in B's status (tested live) | [x] |
| 4 | Real-time acquisition and control that never fails | Mic sampled by ADC DMA at 16 kHz, speaker fed by a 16 kHz timer, 20 ms blocks on core 1 at priority 10 | `stress-test.csv`: during a real call, stress task 90.9% of core 1, capture 19995–20004 µs, 2020 packets with `lost=0 under=0 over=0` | [x] |
| 5 | Sensor or actuator | SEN0487 mic (ADC), speaker (DAC via timer ISR), PTT button (GPIO27), LED (GPIO2) | Live demo; mic `level` and `rx` counts in every log; PTT and LED tested on both boards | [x] |
| 6 | Host link with own protocol, display + commands, survives disconnects | USB serial text protocol to board A (`docs/protocol.md`); commands name a board, A relays B's over BLE; `host/walkie_host.py` split-screen app, reconnects by itself | `call-host-closed.csv`: port closed for 7.1 s mid-call, A kept receiving (+360 packets), no reset. `disconnect-reset.csv`: cable pull and reset button, status back within 0.5 s / 0.9 s, BLE link to B back within 1.4 s | [x] |
| 7 | Evidence of timing | Timing pins (GPIO16/17), timing log per 5 s and since boot, `stress a on` overload test | `stress-test.csv` (above) | [x] |
| Optional | MQTT + Grafana in its own task | `stats/mqtt_task.c`: board A publishes link stats over Wi-Fi every 5 s to the course broker, buffering while offline (`docs/mqtt.md`) | Messages seen on the course broker. Still needed: saved log, timing with Wi-Fi on, Grafana panel | [ ] |
| Stretch | RT tasks on one core, comms on the other | Audio + control on core 1; BLE, host, stats on core 0 | `stats a` core column (`stress-test.csv`) | [x] |

## Notes for the interview

- Playback shows one block of about 21.2 ms in every 5 s window, with or
  without stress. The speaker plays from two 20 ms buffers driven by a
  hardware timer, so a refill 1.3 ms late never reaches the speaker:
  `under` stays 0.
- The `since boot` timing figures include start-up (BLE connecting,
  buffers filling); use the `last 5.0 s` figures for the deadline claim.
- PTT is the physical buttons only; there is no `ptt` command from the
  laptop.
