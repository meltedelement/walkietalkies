# MQTT telemetry (optional cloud reporting)

Board A joins a Wi-Fi hotspot and publishes link stats for both boards to the
course MQTT broker every 5 s. It keeps them while offline and sends them when
the broker is back.

```
control ──status queue(1)──▶ [mqtt task] ──Wi-Fi──▶ broker ──▶ subscribers
                    (peek)    ring buffer, 60 samples (5 min)
```

## What the brief asks, and where we are

| Brief says | How | State |
| --- | --- | --- |
| Publish telemetry to our own topic | `cs4447/computahbroken/walkie/stats` | Seen arriving on the course broker |
| Own task at a suitable priority, never disturbing real-time control | `mqtt` task, priority 1, core 0; audio is on core 1 | Built. **Timing with Wi-Fi on not yet measured** |
| Buffer data while the connection is down | Ring buffer, oldest dropped first | Tested on a laptop with the broker stopped for 30 s. **Not yet on a board** |
| Grafana dashboards on the ISE cloud server | Needs a login we have not used | **Not done.** A local Grafana stands in |
| Subscribe to a command topic (optional) | Not built: telemetry only | Not done |

## Files

| File | Holds |
| --- | --- |
| `embedded/walkie/src/stats/mqtt_task.c` | Wi-Fi, clock, MQTT client, send loop |
| `embedded/walkie/src/stats/telemetry.c` | Ring buffer and JSON. No I/O, so it is tested on a laptop |
| `embedded/walkie/include/telemetry_enable.h` | Decides whether MQTT is built in |
| `embedded/walkie/include/mqtt_secrets.example.h` | Template for the settings |
| `embedded/walkie/src/idf_component.yml` | ESP-IDF 6 ships the MQTT client separately |
| `embedded/walkie/include/config.h` | Period, buffer length, timeouts, priority, stack |
| `embedded/tests/telemetry_sim/` | Unit test, and a fake board running the real task |
| `host/telemetry/` | Local broker, database and Grafana |

## Setting it up

1. Copy `include/mqtt_secrets.example.h` to `include/mqtt_secrets.h` (git-ignored)
   and fill in the hotspot name and password.
   - 2.4 GHz only. iPhone: turn on "Maximise Compatibility". eduroam will not work.
   - The name must match exactly, apostrophes included.
2. Clean, then flash board A. The clean matters: a new settings file is not noticed.

```bash
cd embedded/walkie
pio run -e firebeetle32 -t clean
pio run -e firebeetle32 -t upload --upload-port <port of board A>
```

3. Watch the messages:

```bash
mosquitto_sub -h alderaan.software-engineering.ie -t 'cs4447/computahbroken/walkie/#' -v
```

Without `mqtt_secrets.h`, and always on board B, MQTT and Wi-Fi are not built
in. Board A is about 1.18 MB of the 1.5 MB program slot with it, 0.5 MB without.

Board A needs no laptop once flashed: any power supply and the hotspot will do.

## Message

One JSON object every 5 s, at QoS 1.

```json
{"uptime":35,"link":1,"floor":0,"dropped":0,"ts":1797460315,
 "a":{"state":0,"vol":6,"mute":0,"level":256,"rx":0,"lost":0,"under":0,"over":0,"busy":0},
 "b":{"state":0,"vol":6,"mute":0,"level":304,"rx":1737,"lost":0,"under":3,"over":0,"busy":0},
 "b_age_ms":180}
```

| Field | Meaning |
| --- | --- |
| `uptime` | Seconds since board A started, when the sample was taken |
| `ts` | Unix time of the sample. Missing until the clock is set over the internet |
| `dropped` | Samples lost because the buffer filled up |
| `floor` | 0 idle, 1 board A, 2 board B |
| `state` | 0 idle, 1 transmitting, 2 receiving |
| `a`, `b` | The same counters as the host status line (`protocol.md`). `b` is left out until board B has reported |
| `b_age_ms` | How old B's numbers are |

## Testing without boards

```bash
cd host/telemetry && docker compose up -d     # Grafana: http://localhost:3000/d/walkie
cd ../../embedded/tests/telemetry_sim
make test                                     # buffer and JSON
make fake_board && ./fake_board 60            # invented numbers, real firmware code
```

To see the buffering, run `docker compose stop mosquitto` in `host/telemetry`,
wait, then `start` it. `docker compose down` removes everything.

To send a real board to this stack instead of the course broker, start it with
`MQTT_BIND=0.0.0.0 docker compose up -d` and set `MQTT_BROKER_URI` to
`mqtt://<laptop IP on the hotspot>`. Use your own hotspot only.

## Limits

- **Wi-Fi and Bluetooth share one radio.** Task priorities cannot control that.
- **The course broker is open.** No login and no encryption: anyone can read our
  topic or publish to it. The firmware subscribes to nothing.
- **Start-up samples have no `ts`** (about the first 30 s seen), so a subscriber
  stamps them on arrival.
- **A sample can arrive twice** if an acknowledgement is late.
- **Offline delivery ends at the broker.** If whatever feeds the database is
  away at that moment, we cannot know.

## Still to check on the boards

1. Hold a call each way with and without MQTT. Compare `lost`, `under` and the
   capture and playback timing from `stats a`.
2. Turn the hotspot off for two minutes during a call, then on. Audio should
   carry on, and the backlog should arrive.
3. Save the output as evidence in `evidence/logs/`.

## Questions you might be asked

**Why can't this disturb the audio tasks?** It runs on core 0 at priority 1 and
only peeks the status queue, so nothing ever waits for it. The shared radio is
the one thing this does not cover.

**Why QoS 1, and when is a sample removed?** It leaves the buffer only when the
broker acknowledges it. A Wi-Fi link that dies silently then loses nothing, at
the price of a possible duplicate.

**What if it is offline for more than 5 minutes?** The oldest samples go and
`dropped` counts them. The counters are running totals, so the totals stay right
and only the detail in between is lost.

**Why is the password not in git?** It lives in `mqtt_secrets.h`, which is
ignored. Only the example file is committed.
