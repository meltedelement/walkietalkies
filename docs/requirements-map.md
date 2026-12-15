# Brief requirements → walkie-talkie features

Tick a row only when it can be shown live or with captured evidence.

| # | Requirement | How it is met | Evidence | Done |
| --- | --- | --- | --- | --- |
| Platform | FreeRTOS + ESP-IDF on FireBeetle-ESP32, compiled language | C firmware, `framework = espidf` | Repo, `idf.py size` | [ ] |
| 1 | ≥ 3 tasks at clearly different priorities, justified | 6 tasks (see README task table) | Task slide | [ ] |
| 2 | Short ISR deferring via FromISR APIs | `ptt_isr.c` → `xTaskNotifyFromISR`; ADC conv-done → `vTaskNotifyGiveFromISR` | Code walkthrough | [ ] |
| 3 | Queues, incl. one bi-directional exchange | TX/RX audio queues; command queue in, status queue out | Queue diagram, `vol 5` → `ok vol=5` | [ ] |
| 4 | Real-time acquisition and control that never fails | 16 kHz capture and playback every 20 ms | `under=0 over=0` | [ ] |
| 5 | Sensor or actuator | SEN0487 mic (ADC), speaker (DAC), PTT button, LED | Live demo | [ ] |
| 6 | Host link with own protocol, display + commands, survives disconnects | USB serial text protocol, `host/walkie_host.py` | Cable pull mid-call | [ ] |
| 7 | Evidence of timing | Timing pins, timing log, `stress on` overload test | `evidence/` | [ ] |
| Optional | MQTT + Grafana in its own task | `stats/mqtt_task.c` | Grafana panel | [ ] |
| Stretch | RT tasks on one core, comms on the other | Audio + control on core 1; radio, host, stats on core 0 | One slide | [ ] |
