# Protocols

## Audio packet (166 bytes, every 20 ms, over BLE)

Defined as `audio_packet_t` in `embedded/walkie/include/common.h`.

| Offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `seq` | u16 | Packet counter; a gap = lost packets, filled with silence |
| 2 | `predictor` | i16 | ADPCM decoder start value, so each packet decodes on its own |
| 4 | `index` | u8 | ADPCM step index |
| 5 | `channel` | u8 | Unused since channels were dropped: send 0. Kept so the packet stays 166 bytes (`common.h` still calls it the talk channel) |
| 6 | `data` | 160 × u8 | 320 samples at 16 kHz, 4 bits each, low nibble first |

8.3 kB/s, about 66 kbit/s of payload. One packet per BLE write or notification needs an ATT MTU of at least 169 bytes (166 + 3 bytes of ATT header).

## Host protocol (USB serial, 115200 baud, one line per message)

Device side: `src/host/protocol.c`, `src/host/host_task.c`. Host side:
`host/protocol.py`, `host/walkie_host.py`.

The laptop is plugged into **board A** only. Every command names the board it
is for, `a` or `b`. Board A applies its own commands; commands for `b` go on
the command queue and A's control task relays them to B over the BLE link.
PTT is the physical buttons only, so there is no `ptt` command, and there are
no channels any more.

| Command | Effect | Reply |
| --- | --- | --- |
| `vol <a\|b> <0-10>` | Playback volume | `ok vol a=<n>` |
| `mute <a\|b> on\|off` | Silence the speaker | `ok mute a=on` |
| `stress <a\|b> on\|off` | CPU hog in a low-priority task | `ok stress a=on` |
| `stats a` | Task timing and stack report | `ok stats a`, the report, then `end` |
| `stats b` | Same, from board B, relayed by A | `ok stats b` now; report later (format TBD with the relay) |
| anything else | Nothing changes | `err <reason>` |

Error replies: `err unknown command`, `err board must be a or b`,
`err wrong number of arguments`, `err vol must be 0-10`,
`err mute must be on or off`, `err stress must be on or off`, `err busy`
(command queue full), `err empty`.

Status, device to host, 5 times a second, one line for both boards:

```
st link=up floor=A | A state=TX vol=6 mute=off level=412 rx=1250 lost=3 under=0 over=0 busy=0 | B state=RX vol=4 mute=on level=0 rx=1300 lost=2 under=1 over=0 busy=1 age=180
```

Before B's counters have reached A, B's section is just `B none`.

| Field | Meaning |
| --- | --- |
| `link` | `up` / `down`: the BLE link between the boards |
| `floor` | `IDLE`, `A` or `B`: who has the channel (docs/talk-arbitration.md) |
| `state` | `IDLE`, `TX` (talking), `RX` (playing the other board's audio) |
| `vol`, `mute` | Playback settings |
| `level` | Mic level, peak of the last 20 ms block |
| `rx`, `lost` | Audio packets received from the other board / missing from the sequence |
| `under` | Playback underruns (silence played because no packet was ready) |
| `over` | Capture overruns (TX queue was full, block dropped) |
| `busy` | PTT presses refused because the other board had the floor |
| `age` | How old B's numbers are, in ms (B sends them to A over BLE) |

The struct behind it is `status_t` in `common.h`: `link`, `floor`, a
`board_status_t` for each board, `b_valid` and `b_age_ms`. A's control task
writes it with `xQueueOverwrite()`; the host task only peeks.
