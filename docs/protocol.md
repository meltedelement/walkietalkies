# Protocols

## Audio packet (166 bytes, every 20 ms, over BLE)

Defined as `audio_packet_t` in `embedded/walkie/include/common.h`.

| Offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `seq` | u16 | Packet counter; a gap = lost packets, filled with silence |
| 2 | `predictor` | i16 | ADPCM decoder start value, so each packet decodes on its own |
| 4 | `index` | u8 | ADPCM step index |
| 5 | `channel` | u8 | Unused since channels were dropped: send 0. Kept so the packet stays 166 bytes |
| 6 | `data` | 160 × u8 | 320 samples at 16 kHz, 4 bits each, low nibble first |

8.3 kB/s, about 66 kbit/s of payload. One packet per BLE write or notification needs an ATT MTU of at least 169 bytes (166 + 3 bytes of ATT header).

### How audio goes over BLE

`src/radio/ble_link.c`. One service with two characteristics:

| Characteristic | A to B | B to A |
| --- | --- | --- |
| Control | Write with response | Notification |
| Audio | Write without response | Notification |

- After connecting, A raises the MTU (256 asked for) and both boards ask for
  251-byte link-layer packets, so an audio packet travels in one piece.
- The connection interval is 15-20 ms, so about one packet goes out per interval.
- BLE retransmits until a packet arrives, so a bad link shows up as late audio
  first, not lost audio. The sender drops new packets once 8 (160 ms) are
  waiting in NimBLE (the Bluetooth controller holds a few more); the receiver sees those as a gap in `seq` and counts them in `lost`.
- After a stall the late packets arrive together. The jitter buffer skips one every
  0.5 s until the playback delay is back to normal (`jitter_buffer.c`).

### How lost packets are counted

Done by the receiver from `seq` (`seq_track.c`, tested in `embedded/tests/seq_sim`):

| What arrives | Counted as |
| --- | --- |
| The next `seq` | Nothing |
| A forward gap of 1 to 50 (up to 1 s of audio) | That many lost packets |
| First packet after 500 ms of quiet | New baseline: not loss. Covers a new push-to-talk burst and a board that was switched off and on |
| A forward jump of more than 50 | Sender restarted: `resync`, not loss |
| A `seq` just behind the expected one | `late` (duplicate or out of order), not loss |

Limit: an outage longer than 500 ms is not counted as loss, because it looks the
same as a new burst. `lost` is for radio drops during a call.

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
| `stats a` | Task timing and stack report of the board the laptop is on | `ok stats a`, the report, then `end` |
| `stats b` | Not relayed (1–2 kB is not worth sending over BLE): plug the laptop into board B and type `stats b` there | on A: `err stats b: plug the laptop into board B` |
| anything else | Nothing changes | `err <reason>` |

Commands for board B need the BLE link: while the status line shows
`link=down`, A answers them with `err link down` straight away instead of
holding them (a held command would change B seconds later, at a surprising
moment). With the link up, `ok` means A accepted the command; B's section of
the status line shows the change within about 200 ms.

Error replies: `err unknown command`, `err board must be a or b`,
`err wrong number of arguments`, `err vol must be 0-10`,
`err mute must be on or off`, `err stress must be on or off`,
`err link down`, `err stats b: plug the laptop into board B`, `err busy`
(command queue full), `err empty`. With the laptop on board B (a `-DBOARD_IS_B`
build), commands for A get `err only board A relays: plug the laptop into board A`.

Status, device to host, 5 times a second, one line for both boards:

```
st link=up floor=A | A state=TX vol=6 mute=off level=412 rx=1250 lost=3 under=0 over=0 busy=0 | B state=RX vol=4 mute=on level=0 rx=1300 lost=2 under=1 over=0 busy=1 age=180
```

Before B's counters have reached A, B's section is just `B none`. `under`,
`over` and `busy` for B stop at 65535 instead of wrapping (they travel in 16 bits).
With the laptop plugged into board B (for testing), A's section is always
`A none`: only B sends its counters over BLE, so B never has A's. B's own
section then has no `age`.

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
| `age` | How old B's numbers are, in ms. B sends them to A over BLE every 200 ms, so a healthy value is 0-250. It keeps growing if the link drops, and B's last values stay on screen until it returns |

The struct behind it is `status_t` in `common.h`: `link`, `floor`, a
`board_status_t` for each board, `b_valid` and `b_age_ms`. A's control task
writes it with `xQueueOverwrite()`; the host task only peeks.
