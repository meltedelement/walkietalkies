# Architecture

## One board

```
core 1: audio and control                    core 0: communications

mic --ADC DMA--> [capture 10] --TX queue--> [radio 7] --BLE--> other board
speaker <--timer ISR-- [playback 10] <--RX queue-- [radio 7] <--BLE-- other board

PTT --GPIO ISR--> [control 5] <--command queue-- [host 3] <-- laptop
                  [control 5] --status queue---> [host 3] --> laptop
                  [control 5] <--control queues--> [blelink 6] <--BLE--> other board

                                             [stats 1]  task and timing report, every 5 s
[stress 2]  test load                        [mqtt 1]   status queue -> Wi-Fi -> broker
```

The number after each task is its priority.

## Two boards and the laptop

```
laptop --USB serial-- board A --BLE-- board B
                        |
                        +--Wi-Fi-- MQTT broker (optional)
```

- Board A is the BLE central and decides who may talk (`talk-arbitration.md`).
  Board B is the peripheral.
- The laptop connects to A only. A passes commands for B over BLE, and B sends
  its counters back to A.
- USB carries text lines only, no audio (`protocol.md`).
- MQTT runs on board A, and only when built with `mqtt_secrets.h` (`mqtt.md`).

## Design decisions

| Decision | Reason |
| --- | --- |
| Audio and control on core 1, communications on core 0 | Audio has a 20 ms deadline. Bluetooth, Wi-Fi and USB can stall |
| Capture and playback at priority 10 | A late block can be heard |
| Radio 7, BLE link 6, control 5, host 3, stats and MQTT 1 | Higher where a delay does more harm |
| ISRs only move data or notify a task | Keeps interrupts short |
| Speaker driven by a timer ISR | The ADC and DAC DMA both need I2S0, and the mic uses it |
| Status queue of length 1, overwritten | Readers only need the latest status, and control never waits |
| Status lines dropped if the USB buffer is full | An unplugged cable cannot stall the host task |

## Tested

- Two boards: audio and talk control over BLE.
- Overload: with the stress task using 90.9% of core 1, capture stayed at 20 ms
  and there were no underruns (`evidence/logs/stress-test.csv`).
- Host disconnect during a call (`evidence/logs/`).
- MQTT: messages from board A received on the course broker.

Not yet measured: audio timing with Wi-Fi on.
