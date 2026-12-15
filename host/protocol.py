"""Host side of the walkie-talkie serial protocol (see docs/protocol.md).

Commands go to the device as one text line each; the device answers
``ok ...`` or ``err <reason>`` and sends a status line 5 times a second:

    st state=RX ch=2 vol=6 level=412 rx=1250 lost=3 under=0 over=0
"""

STATUS_PREFIX = "st "
INT_FIELDS = ("ch", "vol", "level", "rx", "lost", "under", "over")

COMMAND_HELP = """\
ptt on|off     transmit from the laptop
vol 0-10       playback volume
ch 0-9         talk channel
mute on|off    silence the speaker
stress on|off  CPU hog for the overload test
stats          task timing and stack report
quit           leave the host app"""


def parse_status(line: str) -> dict | None:
    """Turn a status line into a dict, or None if the line is not one."""
    if not line.startswith(STATUS_PREFIX):
        return None
    fields = {}
    for part in line[len(STATUS_PREFIX):].split():
        key, sep, value = part.partition("=")
        if not sep:
            continue
        fields[key] = int(value) if key in INT_FIELDS and value.lstrip("-").isdigit() else value
    return fields


def format_status(fields: dict) -> str:
    """One-line display of a parsed status."""
    return (
        f"{fields.get('state', '?'):>4}  ch {fields.get('ch', '?')}  vol {fields.get('vol', '?'):>2}  "
        f"level {fields.get('level', 0):>5}  rx {fields.get('rx', 0):>6}  lost {fields.get('lost', 0):>4}  "
        f"under {fields.get('under', 0):>3}  over {fields.get('over', 0):>3}"
    )
