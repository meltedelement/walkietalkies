"""Laptop app for the walkie-talkie.

Split screen in the terminal:

    top     live status of both boards (5 updates a second); the laptop is
            plugged into board A, which relays board B's numbers
    middle  commands you sent and the board's replies
    bottom  the command line you type into; status updates never touch it

Reconnects by itself after a board reset or a pulled cable. When the board
restarts, its ~30 start-up messages are shown as one "[board reset: ...]"
line; the --log file still gets every one of them.

    python walkie_host.py /dev/cu.usbserial-XXXX
    python walkie_host.py /dev/cu.usbserial-XXXX --log             # evidence/logs/session-<time>.csv
    python walkie_host.py /dev/cu.usbserial-XXXX --log run1.csv    # or name the file

With --log, every line from the board (status lines included), every command
sent and every connect/disconnect is written to a CSV file as it happens,
timestamped when it arrived: columns time, t_s (seconds since start), dir
(rx = from the board, tx = sent, info = link events), text.

Keys: Enter sends, Up/Down recall earlier commands, Ctrl+U clears the line,
"quit" or Ctrl+C exits, "help" lists the commands.
"""

import argparse
import csv
import curses
import queue
import re
import threading
import time
from collections import deque
from datetime import datetime
from pathlib import Path

import serial

from protocol import COMMAND_HELP, format_board, format_header, parse_status

BAUD = 115200
RECONNECT_DELAY_S = 1.0
STALE_AFTER_S = 1.0    # the board sends status every 0.2 s; older than this is flagged
LOG_LINES = 500        # history of commands and replies kept in memory
UI_TICK_MS = 50        # screen refresh / keyboard poll interval
PROMPT = "command: "
MIN_ROWS, MIN_COLS = 10, 40
STATUS_ROWS = 3       # link/floor, board A, board B

# Start-up messages from the ESP32 ROM, e.g. "ets Jun  8 2016", "rst:0x1 (...)",
# "load:0x3fff0040,len:6272", and the bootloader's/app's "I (27) boot: ..." lines.
ROM_LINE = re.compile(r"^(ets |rst:0x|configsip:|clk_drv:|mode:|load:0x|entry 0x|ho \d|csum )")
INFO_LINE = re.compile(r"^I \(\d+\) ")
RESET_REASON = re.compile(r"^rst:0x[0-9a-f]+ \((\w+)\)")
NORMAL_RESETS = ("POWERON_RESET",)  # power-up, reset button, or the flasher

DEFAULT_LOG_DIR = Path(__file__).resolve().parent.parent / "evidence" / "logs"

# Colour pairs
GREEN, RED, YELLOW, CYAN = 1, 2, 3, 4


class Link:
    """Serial port that reopens itself when the board goes away.

    A background thread reads lines and puts events on a queue:
      ("conn", True/False, t)  connected / disconnected
      ("line", text, t)        one line received from the board
    t is time.time() when it happened, so the log is not off by a UI tick.
    """

    def __init__(self, port: str, events: queue.Queue):
        self.port = port
        self.events = events
        self.ser: serial.Serial | None = None
        self.lock = threading.Lock()  # guards self.ser between the reader and send()

    def _open(self) -> serial.Serial:
        ser = serial.Serial()
        ser.port = self.port
        ser.baudrate = BAUD
        ser.timeout = 0.5
        # Keep DTR and RTS low: on ESP32 boards these lines drive the
        # auto-reset circuit, and toggling them on open restarts the board.
        ser.dtr = False
        ser.rts = False
        ser.open()
        return ser

    def _drop(self) -> None:
        with self.lock:
            if self.ser is not None:
                try:
                    self.ser.close()
                except (serial.SerialException, OSError):
                    pass
            self.ser = None
        self.events.put(("conn", False, time.time()))

    def run(self) -> None:
        """Reader thread: connect, read lines, reconnect on any error."""
        while True:
            if self.ser is None:
                try:
                    ser = self._open()
                except (serial.SerialException, OSError):
                    time.sleep(RECONNECT_DELAY_S)
                    continue
                with self.lock:
                    self.ser = ser
                self.events.put(("conn", True, time.time()))
            try:
                raw = self.ser.readline()
            except (serial.SerialException, OSError, TypeError, AttributeError):
                self._drop()
                time.sleep(RECONNECT_DELAY_S)  # don't spin on a port that opens but can't be read
                continue
            if raw:
                self.events.put(("line", raw.decode(errors="replace").strip(), time.time()))

    def send(self, line: str) -> bool:
        with self.lock:
            if self.ser is None:
                return False
            try:
                self.ser.write((line + "\n").encode())
                return True
            except (serial.SerialException, OSError):
                return False


class SessionLog:
    """CSV record of a session for evidence/: time, t_s, dir, text."""

    def __init__(self, path: Path):
        path.parent.mkdir(parents=True, exist_ok=True)
        self.path = path
        self.file = open(path, "w", newline="", encoding="utf-8")
        self.writer = csv.writer(self.file)
        self.start = time.time()
        self.writer.writerow(["time", "t_s", "dir", "text"])
        self.file.flush()

    def write(self, t: float, direction: str, text: str) -> None:
        stamp = datetime.fromtimestamp(t).isoformat(timespec="milliseconds")
        self.writer.writerow([stamp, f"{t - self.start:.3f}", direction, text])
        self.file.flush()  # a crash or Ctrl+C keeps everything up to here

    def close(self) -> None:
        self.file.close()


class App:
    """Draws the three panes and handles the keyboard."""

    def __init__(self, scr, link: Link, events: queue.Queue, log: SessionLog | None = None):
        self.scr = scr
        self.link = link
        self.events = events
        self.session_log = log
        self.connected = False        # port is open
        self.announced = False        # data has arrived since the port opened
        self.booting = False          # inside the board's start-up messages
        self.status: dict | None = None
        self.status_time = 0.0
        self.log: deque[tuple[str, int]] = deque(maxlen=LOG_LINES)
        self.text = ""                # what is being typed
        self.history: list[str] = []  # commands sent, for Up/Down
        self.hist_pos = 0

        curses.curs_set(1)
        scr.keypad(True)
        scr.timeout(UI_TICK_MS)
        if curses.has_colors():
            curses.start_color()
            curses.use_default_colors()
            curses.init_pair(GREEN, curses.COLOR_GREEN, -1)
            curses.init_pair(RED, curses.COLOR_RED, -1)
            curses.init_pair(YELLOW, curses.COLOR_YELLOW, -1)
            curses.init_pair(CYAN, curses.COLOR_CYAN, -1)

        self.show_help()

    # ---------- helpers ----------

    def color(self, pair: int) -> int:
        return curses.color_pair(pair) if curses.has_colors() else 0

    def add_log(self, text: str, attr: int = 0) -> None:
        self.log.append((text, attr))

    def show_help(self) -> None:
        for line in COMMAND_HELP.splitlines():
            self.add_log(line, curses.A_DIM)
        self.add_log("help                   show this list again", curses.A_DIM)

    def put(self, row: int, col: int, text: str, attr: int = 0) -> None:
        """Write text clipped to the window (curses errors at the last cell).

        Control characters are shown as "?": line noise (a cable being
        plugged in, a wrong baud rate) can contain NUL bytes, and curses
        raises ValueError on those, which would close the app.
        """
        _, cols = self.scr.getmaxyx()
        if col >= cols - 1:
            return
        text = "".join(c if c.isprintable() else "?" for c in text)
        try:
            self.scr.addnstr(row, col, text, cols - 1 - col, attr)
        except (curses.error, ValueError):
            pass

    # ---------- incoming data ----------

    def drain_events(self) -> None:
        while True:
            try:
                kind, value, t = self.events.get_nowait()
            except queue.Empty:
                return
            if self.session_log:
                if kind == "conn":
                    self.session_log.write(t, "info", "connected" if value else "disconnected")
                elif value:
                    self.session_log.write(t, "rx", value)
            if kind == "conn":
                self.connected = value
                if not value:
                    # Only report a drop after a connection that actually carried data,
                    # so a port that keeps failing doesn't flood the log.
                    if self.announced:
                        self.add_log("[disconnected, retrying...]", self.color(YELLOW))
                    self.announced = False
                    self.status = None
                continue
            if kind == "line" and value and not self.announced:
                self.announced = True
                self.add_log(f"[connected to {self.link.port}]", self.color(GREEN))
            if kind == "line" and value and self.boot_line(value):
                continue
            if kind == "line" and value:
                status = parse_status(value)
                if status is not None:
                    self.status = status
                    self.status_time = time.monotonic()
                elif value.startswith("err"):
                    self.add_log(f"< {value}", self.color(RED))
                else:
                    self.add_log(f"< {value}")

    def boot_line(self, line: str) -> bool:
        """True if line is a start-up message, to be hidden.

        Shows one "[board reset: <reason>]" line per restart instead. The
        "I (n) ..." info lines are hidden only during start-up; warnings and
        errors (W/E) always show, so a start-up problem is not hidden.
        """
        if ROM_LINE.match(line):
            self.booting = True
            reason = RESET_REASON.match(line)
            if reason:
                why = reason.group(1)
                if why in NORMAL_RESETS:
                    self.add_log(f"[board reset: {why}, power or reset button]", self.color(YELLOW))
                else:
                    self.add_log(f"[board reset: {why}, crash or watchdog?]", self.color(RED) | curses.A_BOLD)
                self.status = None
            return True
        if self.booting and INFO_LINE.match(line):
            return True
        self.booting = False
        return False

    # ---------- keyboard ----------

    def submit(self) -> bool:
        """Handle Enter. Returns False to quit."""
        cmd = self.text.strip()
        self.text = ""
        if not cmd:
            return True
        if not self.history or self.history[-1] != cmd:
            self.history.append(cmd)
        self.hist_pos = len(self.history)

        if cmd == "quit":
            return False
        if cmd == "help":
            self.show_help()
            return True

        self.add_log(f"> {cmd}", self.color(CYAN))
        sent = self.link.send(cmd)
        if self.session_log:
            self.session_log.write(time.time(), "tx" if sent else "info",
                                   cmd if sent else f"not sent (not connected): {cmd}")
        if not sent:
            self.add_log("[not connected, command not sent]", self.color(YELLOW))
        return True

    def recall(self, step: int) -> None:
        if not self.history:
            return
        self.hist_pos = max(0, min(len(self.history), self.hist_pos + step))
        self.text = self.history[self.hist_pos] if self.hist_pos < len(self.history) else ""

    def handle_key(self, key) -> bool:
        """Returns False to quit."""
        if key in ("\n", "\r", curses.KEY_ENTER):
            return self.submit()
        if key == "\x1b":
            # Esc is ignored rather than used to quit: arrow keys a terminal
            # sends in a form curses doesn't recognise also start with Esc,
            # and must not close the app in the middle of a demo.
            return True
        if key in (curses.KEY_BACKSPACE, "\x7f", "\b"):
            self.text = self.text[:-1]
        elif key == curses.KEY_UP:
            self.recall(-1)
        elif key == curses.KEY_DOWN:
            self.recall(+1)
        elif key == "\x15":  # Ctrl+U clears the line
            self.text = ""
        elif isinstance(key, str) and key.isprintable():
            self.text += key
        return True

    # ---------- drawing ----------

    def board_attr(self, board: dict | None) -> int:
        state = board.get("state") if board else None
        if state == "TX":
            return self.color(RED) | curses.A_BOLD
        if state == "RX":
            return self.color(GREEN) | curses.A_BOLD
        return curses.A_BOLD if board else curses.A_DIM

    def status_rows(self) -> list[tuple[str, int]]:
        """The STATUS_ROWS lines at the top: link and floor, then one per board."""
        if not self.connected:
            return [(f"waiting for {self.link.port} ...", self.color(YELLOW))]
        if self.status is None:
            return [("connected, waiting for status ...", self.color(YELLOW))]
        header, header_attr = format_header(self.status), curses.A_BOLD
        age = time.monotonic() - self.status_time
        if age > STALE_AFTER_S:
            header, header_attr = f"{header}   (no update for {age:.0f} s)", self.color(YELLOW)
        elif self.status.get("link") != "up":
            header_attr = self.color(YELLOW)
        a, b = self.status.get("a"), self.status.get("b")
        return [
            (header, header_attr),
            (format_board("A", a), self.board_attr(a)),
            (format_board("B", b), self.board_attr(b)),
        ]

    def draw(self) -> None:
        self.scr.erase()
        rows, cols = self.scr.getmaxyx()
        if rows < MIN_ROWS or cols < MIN_COLS:
            self.put(0, 0, f"Window too small: make it at least {MIN_COLS}x{MIN_ROWS}")
            self.scr.refresh()
            return

        # Top: title bar and live status
        link_state = "connected" if self.connected else "not connected"
        logging = f"  logging to {self.session_log.path.name}" if self.session_log else ""
        self.put(0, 0, f" walkie host  {self.link.port}  {link_state}{logging} ".ljust(cols), curses.A_REVERSE)
        for i, (text, attr) in enumerate(self.status_rows()):
            self.put(1 + i, 1, text, attr)
        self.scr.hline(1 + STATUS_ROWS, 0, curses.ACS_HLINE, cols)

        # Middle: newest log lines at the bottom of the pane
        top, bottom = 2 + STATUS_ROWS, rows - 3
        height = bottom - top + 1
        for i, (line, attr) in enumerate(list(self.log)[-height:]):
            self.put(top + i, 1, line, attr)

        # Bottom: command line, scrolled so the end of the text is visible
        self.scr.hline(rows - 2, 0, curses.ACS_HLINE, cols)
        room = cols - len(PROMPT) - 2
        shown = self.text[-room:] if room > 0 else ""
        self.put(rows - 1, 0, PROMPT, curses.A_BOLD)
        self.put(rows - 1, len(PROMPT), shown)
        try:
            self.scr.move(rows - 1, min(len(PROMPT) + len(shown), cols - 1))
        except curses.error:
            pass
        self.scr.refresh()

    # ---------- main loop ----------

    def run(self) -> None:
        while True:
            self.drain_events()
            self.draw()
            try:
                key = self.scr.get_wch()  # waits up to UI_TICK_MS
            except curses.error:
                continue  # no key this tick
            if key == curses.KEY_RESIZE:
                continue
            if not self.handle_key(key):
                return


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port", help="serial port, e.g. /dev/cu.usbserial-0001")
    ap.add_argument("--log", nargs="?", const="", metavar="FILE",
                    help="save the session as CSV; no FILE = evidence/logs/session-<time>.csv")
    args = ap.parse_args()

    log = None
    if args.log is not None:
        path = Path(args.log) if args.log else \
            DEFAULT_LOG_DIR / f"session-{datetime.now():%Y%m%d-%H%M%S}.csv"
        log = SessionLog(path)

    events: queue.Queue = queue.Queue()
    link = Link(args.port, events)
    threading.Thread(target=link.run, daemon=True).start()

    try:
        curses.wrapper(lambda scr: App(scr, link, events, log).run())
    except KeyboardInterrupt:
        pass  # Ctrl+C quits too
    finally:
        if log:
            log.close()
            print(f"session log saved to {log.path}")


if __name__ == "__main__":
    main()
