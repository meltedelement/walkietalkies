# Logs

Sessions recorded with `host/walkie_host.py --log`. CSV columns: `time`,
`t_s` (seconds since the log started), `dir` (`rx` from the board, `tx`
command sent, `info` connect/disconnect), `text`.

## stress-test.csv (2026-12-16, two boards, real audio)

Requirements 4 and 7: audio deadlines hold while a low-priority task tries
to use the whole audio core. Firmware a331ee0 (real mic and speaker, audio
and control over BLE). Logged on board A, the board the laptop is on.

Board B's PTT button was held from 4.6 s to the end (45 s), so A was
receiving and playing B's audio the whole time. Commands to A: `stats a`
at 8 s, `stress a on` at 11 s, `stats a` at 23 s, `stress a off` at 25 s,
`stats a` at 37 s. `stress a on` starts a busy task on core 1 (priority 2)
that runs 95 ms out of every 100 ms.

| A's `stats a` (last 5 s) | Before (8 s) | Stress on (23 s) | After (37 s) |
| --- | --- | --- | --- |
| stress task, % of core 1 | 0.0 | 90.9 | 0.0 |
| core 1 idle task | 96.9 | 4.9 | 95.9 |
| capture period (n=250) | 19956–20041 µs | 19995–20004 µs | 19999–20001 µs |
| playback period (n=250) | 19999–21316 µs | 19999–21284 µs | 19990–21448 µs |

Over the whole call A received 2020 packets (about 50 a second) with
`lost=0 under=0 over=0` throughout, and status lines kept arriving at 5.02
a second.

The audio tasks (priority 10) keep their 20 ms period while the stress task
takes over 90% of the same core. Playback shows one block of about 21.2 ms
in every 5 s window, with or without stress: the speaker plays from two
20 ms buffers driven by a hardware timer, so a refill 1.3 ms late does not
reach the speaker (`under` stays 0).

## call-host-closed.csv (2026-12-16, two boards, real audio)

Requirement 6: real-time control carries on whether or not the host is
connected. Board B talked throughout; the laptop closed A's serial port
at 6.2 s and reopened it at 13.3 s (no cable touched, the board stays
powered).

| | |
| --- | --- |
| A's `rx` in the last status before closing | 3543 |
| A's `rx` in the first status after reopening | 3903 (+360 in 7.1 s, about 50 a second) |
| `lost`, `under`, `over` | 0 throughout |
| Board reset messages after reopening | none |

The call never noticed the host leaving: packets kept arriving and playing
at the full rate, and status lines resumed as soon as the port reopened.

## disconnect-reset.csv (2026-12-16, two boards, real audio firmware)

Requirement 6: the host link survives disconnects. Firmware a331ee0, logged
on board A with board B running. The recorder was left running throughout
and reconnected by itself; nothing was restarted by hand.

| t (s) | What happened | What the log shows |
| --- | --- | --- |
| 0.0 | Recorder started | `connected`, status at 5 lines/s, `link=up` to B |
| 11.3 | A's USB cable pulled | last status 11.32, `disconnected` at 11.53 (0.2 s later) |
| 22.9 | Cable plugged back in | `connected` at 22.91, first status at 23.44 (0.5 s later) with `link=down`; BLE link to B back up at 23.86 |
| 27.7 | A's reset button pressed | boot message `rst:0x1 (POWERON_RESET)` at 27.74, status again at 28.64 (0.9 s), `link=up` again at 30.01 |
| 35.0 | Recorder stopped | |

The only gaps in the status lines are the unplugged time and the 0.9 s
reboot. Pulling the cable also powers board A off, so it rebooted while
unplugged; its boot messages were sent before the port reopened, so only
the reset-button reboot shows them. Each time A restarts, B is found again
and the BLE link is back within about 1.4 s of the first status line.
For the call carrying on while the host is away, see `call-host-closed.csv`.
