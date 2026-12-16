"""Host side of the walkie-talkie serial protocol (see docs/protocol.md).

The laptop is plugged into board A. Every command names a board, a or b;
board A relays commands for b over the BLE link. The device answers
``ok ...`` or ``err <reason>`` and sends one status line for both boards
5 times a second:

    st link=up floor=A | A state=TX vol=6 mute=off level=412 rx=1250 lost=3 under=0 over=0 busy=0 | B state=RX ... age=180

B's section is ``B none`` until B's counters have reached board A.
"""

STATUS_PREFIX = "st "
INT_FIELDS = ("vol", "level", "rx", "lost", "under", "over", "busy", "age")

COMMAND_HELP = """\
board is a or b, e.g. "vol b 4" (b needs link up)
vol <board> 0-10       playback volume
mute <board> on|off    silence the speaker
stress <board> on|off  CPU hog for the overload test
stats a                task timing and stack report (of the board
                       the laptop is plugged into)
quit                   leave the host app"""


def _fields(text: str) -> dict:
    fields = {}
    for part in text.split():
        key, sep, value = part.partition("=")
        if not sep:
            continue
        fields[key] = int(value) if key in INT_FIELDS and value.lstrip("-").isdigit() else value
    return fields


def parse_status(line: str) -> dict | None:
    """Turn a status line into a dict, or None if the line is not one.

    Result: {"link": .., "floor": .., "a": {...}, "b": {...} or None}
    """
    if not line.startswith(STATUS_PREFIX):
        return None
    sections = [s.strip() for s in line[len(STATUS_PREFIX):].split("|")]
    status = {**_fields(sections[0]), "a": None, "b": None}
    for section in sections[1:]:
        name, _, rest = section.partition(" ")
        if name in ("A", "B"):
            status[name.lower()] = None if rest.strip() == "none" else _fields(rest)
    return status


def format_header(status: dict) -> str:
    """Link and floor, the first status row."""
    return f"link {status.get('link', '?')}   floor {status.get('floor', '?')}"


def format_board(name: str, board: dict | None) -> str:
    """One status row for one board."""
    if board is None:
        return f"{name}  no data yet"
    text = (
        f"{name}  {board.get('state', '?'):>4}  vol {board.get('vol', '?'):>2}  "
        f"mute {board.get('mute', '?'):>3}  level {board.get('level', 0):>5}  "
        f"rx {board.get('rx', 0):>6}  lost {board.get('lost', 0):>4}  "
        f"under {board.get('under', 0):>3}  over {board.get('over', 0):>3}  "
        f"busy {board.get('busy', 0):>3}"
    )
    if "age" in board:
        text += f"  ({board['age']} ms old)"
    return text
