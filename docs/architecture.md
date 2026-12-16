# Architecture

Export the task/queue diagram as `architecture.png` in this folder.

## One board

```
                 core 1 (hard 20 ms deadlines)                core 0 (comms, can stall)

 mic ──ADC──▶ [capture p10] ──TX queue(8)────────────▶ [BLE p7] ════════▶ other board
 speaker ◀── timer ISR 16 kHz ◀── [playback p10] ◀─RX queue(8)── [BLE p7] ◀════════ other board
                (one sample per tick, notifies once per 20 ms block)

 PTT ──GPIO ISR──▶ [control p5] ◀──command queue(8)── [host p3] ◀── laptop (USB, board A only)
                   [control p5] ──status queue(1)───▶ [host p3] ──▶ laptop, 5 lines/s
                        │                              [stats p1] every 5 s: CPU %, stacks, timing
                        └─ floor messages and relayed commands/counters ═BLE═ other board
 [stress p2] (test only, core 1): busy 95 ms of every 100 ms when "stress a on"
```

## Two boards and the laptop

```
 laptop ──USB serial──▶ board A ══BLE══ board B
   commands name a board:   vol a 5   → A applies it
                            vol b 5   → A's control task relays it to B
   one status line for both: st link=up floor=A | A ... | B ... age=180
```

- **Board A** is the BLE central and the floor referee (who may talk; see
  `talk-arbitration.md`). **Board B** is the peripheral.
- The laptop only ever talks to A, so one cable shows and controls both
  boards, and the USB link takes nothing from the Bluetooth link.
- Audio never goes over USB: the host link carries text lines only
  (`protocol.md`).

## Why it is split this way

| Decision | Reason |
| --- | --- |
| Audio and control on core 1, comms on core 0 | The Bluetooth stack and USB can stall for milliseconds; the 20 ms audio deadlines cannot. ESP-IDF runs the Bluetooth stack on core 0 by default |
| Capture and playback at priority 10 | Nothing else may delay a 20 ms block. Shown with the stress test: a priority-2 task using 94% of core 1 leaves their period at exactly 20 ms |
| BLE 7, control 5, host 3, stats 1 | Ordered by how much a delay hurts: lost audio packets, then late button response, then a late status line, then a late report |
| ISRs only notify | The PTT ISR and the speaker ISR do the minimum and wake a task with a `FromISR` call; debouncing, state changes and decoding happen in tasks |
| Speaker by timer ISR, not DAC DMA | On the ESP32 the continuous ADC and continuous DAC both need the I2S0 peripheral, so the mic gets DMA and the speaker is driven by a 16 kHz timer writing the DAC directly |
| Status queue of length 1 with `xQueueOverwrite` | The host only ever wants the latest status; the control task never blocks on a slow host |
| Host writes never wait | A pulled cable or full buffer drops a status line instead of stalling the host task; only the requested `stats` report waits, for a bounded time |

## Current state (16 Dec)

| Part | State |
| --- | --- |
| Host protocol, host app, stats, timing, evidence logging | Working on one board (`host-protocol` branch) |
| Audio (mic, ADPCM, jitter buffer, speaker) | In the walkie's capture and playback tasks; not yet tested between two boards |
| Bluetooth link | Audio and control both go over BLE (`ble_link.c`); builds, not yet tested on two boards. Test with `ble_ping` first |
| Control / floor arbitration | In; passes the laptop tests (`arbiter_sim`, `control_sim`), not yet tested on two boards |
