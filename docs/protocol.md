# Protocols

## ESP-NOW audio packet (166 bytes, every 20 ms)

Defined as `audio_packet_t` in `embedded/walkie/include/common.h`.

| Offset | Field | Type | Meaning |
| --- | --- | --- | --- |
| 0 | `seq` | u16 | Packet counter; a gap = lost packets, filled with silence |
| 2 | `predictor` | i16 | ADPCM decoder start value, so each packet decodes on its own |
| 4 | `index` | u8 | ADPCM step index |
| 5 | `channel` | u8 | Talk channel 0–9; receivers ignore other channels |
| 6 | `data` | 160 × u8 | 320 samples at 16 kHz, 4 bits each, low nibble first |

8.3 kB/s, about 66 kbit/s on air.

## Host protocol (USB serial, 115200 baud, one line per message)

Device side: `src/host/protocol.c`. Host side: `host/protocol.py`.

| Command | Effect | Reply |
| --- | --- | --- |
| `ptt on` / `ptt off` | Transmit from the laptop | `ok` |
| `vol <0-10>` | Playback volume | `ok vol=<n>` |
| `ch <0-9>` | Talk channel | `ok ch=<n>` |
| `mute on` / `mute off` | Silence the speaker | `ok` |
| `stress on` / `stress off` | CPU hog in a low-priority task | `ok` |
| `stats` | Task timing and stack report | multi-line, ends with `end` |
| anything else | Nothing changes | `err <reason>` |

Status, device to host, 5 times a second:

```
st state=RX ch=2 vol=6 level=412 rx=1250 lost=3 under=0 over=0
```
