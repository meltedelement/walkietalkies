# Logs

Sessions recorded with `host/walkie_host.py --log`. CSV columns: `time`,
`t_s` (seconds since the log started), `dir` (`rx` from the board, `tx`
command sent, `info` connect/disconnect), `text`.

## stress-test.csv (2026-12-16, one board)

Stress test of the scheduling: `stress a on` starts a busy task on the audio
core (core 1, priority 2) that runs 95 ms out of every 100 ms.

Sequence: idle report, `stress a on`, report after 11 s, `stress a off`,
report after 11 s. Recorded 50 s after boot.

| | Idle | Stress on | Stress off |
| --- | --- | --- | --- |
| stress task, % of core 1 (last 5 s) | 0.0 | 94.3 | 0.0 |
| core 1 idle task (last 5 s) | 99.2 | 4.8 | 99.2 |
| capture period, last 5 s (n=250) | 20000–20000 µs | 20000–20000 µs | 20000–20000 µs |
| playback period, last 5 s (n=250) | 20000–20000 µs | 20000–20000 µs | 20000–20000 µs |

Status lines kept arriving at 5.03 a second throughout.

The audio tasks (priority 10) keep their 20 ms period exactly while a lower
priority task tries to use all of the same core.

The "since boot" timing (18387–21613 µs) is a single disturbance about
20–25 s after every boot, seen with the board idle and nothing sent; it is
not caused by stress. Likely Wi-Fi start-up in the old ESP-NOW radio code.

Caveat: capture and playback are still stubs (they keep the timing and
the timing pins, but do no ADC/DAC work yet).

## disconnect-reset.csv (2026-12-16, one board)

Requirement 6: the host link survives disconnects. The host app was left
running throughout; nothing was restarted by hand.

| t (s) | What happened | What the log shows |
| --- | --- | --- |
| 0.0 | App started | `connected`, status at 5 lines/s |
| 11.5 | USB cable pulled | last status 11.47, `disconnected` at 11.76 (0.3 s later) |
| 19.8 | Cable plugged back in | `connected` at 19.80, first status at 20.09 (0.3 s later) |
| 29.1 | Reset button pressed | boot messages (`rst:0x1 (POWERON_RESET)`) at 29.08, status again at 29.81 |
| 36.0 | `quit` | |

The only gaps in the status lines are the unplugged time (8.6 s) and the
reset (0.9 s including the reboot). Pulling the cable also powers the board
off, so it rebooted while unplugged; its boot messages were sent before
the port reopened, so only the reset-button reboot shows them.
