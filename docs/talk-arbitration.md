# Push-to-talk and talk arbitration

Spec for the PTT buttons, their ISR, and how the two boards decide who may
talk. For whoever owns the PTT ISR and the control task (Bluetooth and control).

## Context

- The two boards talk over **BLE**: Board A is the central (plugged into the
  laptop by USB), Board B the peripheral.
- Audio is **half duplex**: one board talks, the other listens.
- **Each board has a PTT button.** The laptop no longer controls who talks:
  `ptt` and `ch` are removed from the host commands, and the remaining
  commands take a target board (`vol a 5`, `stats b`).
- Firmware is **ESP-IDF**, as the brief requires.

## Rule: first to press holds the channel until they release

Board A is the referee. It holds the only copy of the **floor**, which says who
may talk:

| Floor | Meaning |
| --- | --- |
| `IDLE` | Nobody is talking |
| `A` | Board A talks, B listens |
| `B` | Board B talks, A listens |

This is the same three-value mode the Arduino version already sent from A to
B (`IDLE` / `A_TALKS` / `B_TALKS`). The difference: A's control task now sets
it from the buttons, instead of the laptop setting it with `T` / `L` / `S`.

### Board A presses PTT

- Floor `IDLE`: A sets floor = `A`, starts talking, sends `FLOOR A` to B.
- Floor `B`: refused. A's LED blinks, `busy` count goes up.

### Board B presses PTT

1. B sends `REQ` to A and waits. B does **not** start talking yet.
2. A answers with `FLOOR`:
   - floor was `IDLE`: A sets floor = `B` and sends `FLOOR B`. B starts talking
     when it receives it.
   - floor was `A`: A sends `FLOOR A`. B treats this as refused: LED blinks,
     `busy` count goes up.

### Either board releases PTT

- A releases: A sets floor = `IDLE`, sends `FLOOR IDLE`.
- B releases: B stops talking at once and sends `REL`. A sets floor = `IDLE`
  and sends `FLOOR IDLE`.

### Pressing while the other board talks

Ignored, apart from the LED blink. The user must release and press again once
the channel is free. Requests are **not** queued: a queued request could start
transmitting long after the person stopped pressing.

### Why A decides

If each board decided for itself, both could press at the same moment and both
think they won. With one referee there is never a disagreement: A handles
events one at a time, so whichever press it processes first wins. A only has
an advantage when both buttons go down within about one BLE connection
interval (~30 ms), which people can't notice.

Cost: B starts talking 30-60 ms after pressing (one round trip). B starts
capturing audio when the grant arrives, so no speech is lost.

## BLE control messages

Sent on one GATT characteristic (`embedded/walkie/src/radio/ble_link.c`). A is
the central, B the peripheral, and a peripheral cannot write to the central, so
the two directions use different mechanisms:

- **A → B:** GATT write with response. A waits for the acknowledgement before
  sending the next message, so order is kept.
- **B → A:** GATT notification (A subscribes after connecting).

Both are delivered by the link layer, which retransmits until acknowledged, so a
message is only lost if the link itself drops. The link counts as **up** once A
has subscribed; any disconnect takes it **down** on both boards, which then
reset to `IDLE`. Board B advertises and A scans again after every disconnect.

| Direction | Message | Meaning |
| --- | --- | --- |
| B → A | `REQ` | B's button pressed: may I talk? |
| B → A | `REL` | B's button released |
| B → A | `STATUS` | B's counters for the laptop's status line, every 200 ms while the link is up. 19 bytes, not part of the arbitration: A just stores them and shows how old they are (`age`) |
| A → B | `FLOOR <IDLE\|A\|B>` | Floor changed, or the answer to a `REQ` |

These share the control channel with the relay messages (A → B host commands,
B → A stats and replies). Agree one small message format for all of them,
e.g. a 1-byte message type followed by a payload, and put it in `common.h`.

## Safety rules: the channel must never get stuck

| Situation | Rule |
| --- | --- |
| BLE link drops | Both boards set floor = `IDLE` and stop talking. PTT with no link only blinks the LED |
| B's `REL` is lost | A sets floor = `IDLE` if no audio packet has arrived from B for **500 ms** while floor = `B` |
| PTT held forever | Optional: free the floor after a maximum talk time, e.g. **60 s** |
| Button bounce | 20 ms debounce in the control task (below) |

## ISR and task design

### The ISR: notify and leave

Requirement 2 of the brief: ISRs must be short and defer work to a task with
a `FromISR` call. The ISR body must do **nothing else**: no GPIO reads, no
logging, no BLE, no floor logic.

```c
static void IRAM_ATTR ptt_isr(void *arg)
{
    BaseType_t woken = pdFALSE;
    xTaskNotifyFromISR(g_control_task, 0, eIncrement, &woken);
    portYIELD_FROM_ISR(woken);
}
```

Setup: button between `PIN_PTT` and GND, internal pull-up on, interrupt on
**any edge** (press and release). This already exists in
`embedded/walkie/src/control/ptt_isr.c`.

Pin: any free GPIO with an internal pull-up. **Not GPIO 34-39**: they have no
pull-ups. Put the pin in `include/pins.h`.

### The control task does the work

Priority 5, core 1 (see `include/config.h`). Each pass:

1. **Debounce.** On a notification from the ISR, start a 20 ms window; when it
   ends, read the pin once. Pressed = low (pulled to GND). Act only if the
   result differs from the last stable state.
2. **Press / release events** go into the floor logic:
   - on A: apply the rules above directly, send `FLOOR` to B when it changes
   - on B: send `REQ` / `REL` to A
3. **`FLOOR` messages from A** (B only): update B's own copy of the floor.
4. **Timeouts** (A only): the 500 ms no-audio rule and the optional 60 s limit.
5. **Tell the other tasks the result:**
   - audio: talking, listening or idle (capture runs only when talking,
     playback only when listening)
   - LED: on while talking, blinking briefly on a refused press
   - status queue: floor and counters, written with `xQueueOverwrite()`

BLE messages arriving from the other board come to the control task through a
queue (the BLE callback only copies the message into the queue and returns),
never by calling into the control task directly.

### What the audio tasks see

Only one value: talking, listening or idle. They never run arbitration logic
and never wait on it.

## Status fields for the laptop

Add to the status line (see `docs/protocol.md`):

| Field | Values | Meaning |
| --- | --- | --- |
| `floor` | `IDLE`, `A`, `B` | Who has the channel |
| `busy` | count | Refused presses on this board |
| `link` | `up`, `down` | BLE link between the boards |

## Definition of done

Each row must be shown on the hardware, not just compile.

| Test | Expected |
| --- | --- |
| Press and release A | A talks while held, B hears it; floor `A` then `IDLE` |
| Press and release B | B talks while held, A hears it; floor `B` then `IDLE` |
| Hold A, press B | B refused: B's LED blinks, B's `busy` goes up; A keeps talking |
| Hold B, press A | A refused the same way |
| Press both together, repeatedly | Always exactly one talker, never both, never stuck |
| Switch B off while B holds PTT | A's floor returns to `IDLE` within 500 ms; A can talk again |
| Switch B off and on | Link comes back; both boards `IDLE`; both can talk |
| Bouncy or rapid presses | One clean press/release each; no flicker in floor or LED |
| Code review | ISR body is only `xTaskNotifyFromISR` + `portYIELD_FROM_ISR` |

## Interview questions to be ready for

- **Why does the ISR do no work itself?** It runs with other interrupts held
  off and can delay everything, including audio. Notifying a task keeps it to
  a few microseconds; debouncing and BLE then happen at a normal task priority.
- **Why is Board A the referee?** One source of truth: two boards deciding
  separately could both think they won the same instant.
- **What if a message is lost?** Control writes are acknowledged, so loss only
  happens if the link drops; both boards then reset to `IDLE`, and the 500 ms
  timeout frees a channel left held by a silent board.
- **Why not let both talk at once?** Twice the BLE audio traffic, and each
  board's mic would pick up its own speaker (echo and feedback).
