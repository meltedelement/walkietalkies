# Architecture

Export the task/queue diagram as `architecture.png` in this folder.

```
            core 1 (hard 20 ms deadlines)                 core 0 (can stall)
 mic ─ADC DMA─▶ [capture p10] ──TX queue(8)──▶ [radio p7] ──ESP-NOW──▶ other board
 speaker ◀DAC─ [playback p10] ◀─RX queue(8)── [radio p7] ◀─ESP-NOW── other board
 PTT ─ISR─▶ [control p5] ◀─command queue── [host p3] ◀── laptop (USB serial)
                         ──status queue(1)─▶ [host p3] ──▶ laptop
                                             [stats p1] ──▶ (MQTT, optional)
```
