"""Laptop app for the walkie-talkie.

Shows the live status line, sends commands typed at the keyboard, and
reconnects by itself after a board reset or a pulled cable.

    python walkie_host.py /dev/cu.usbserial-XXXX
"""

import argparse
import sys
import threading
import time

import serial

from protocol import COMMAND_HELP, format_status, parse_status

BAUD = 115200
RECONNECT_DELAY_S = 1.0


class Link:
    """Serial port that reopens itself when the device goes away."""

    def __init__(self, port: str):
        self.port = port
        self.ser: serial.Serial | None = None
        self.lock = threading.Lock()

    def open(self) -> None:
        while self.ser is None:
            try:
                self.ser = serial.Serial(self.port, BAUD, timeout=0.5)
                print(f"\n[connected to {self.port}]")
            except serial.SerialException:
                time.sleep(RECONNECT_DELAY_S)

    def drop(self) -> None:
        if self.ser is not None:
            try:
                self.ser.close()
            except serial.SerialException:
                pass
        self.ser = None
        print("\n[disconnected, retrying...]")

    def readline(self) -> str | None:
        self.open()
        try:
            raw = self.ser.readline()
        except (serial.SerialException, OSError):
            self.drop()
            return None
        return raw.decode(errors="replace").strip() if raw else None

    def send(self, line: str) -> bool:
        with self.lock:
            if self.ser is None:
                return False
            try:
                self.ser.write((line + "\n").encode())
                return True
            except (serial.SerialException, OSError):
                return False


def reader(link: Link) -> None:
    """Print status in place; print replies and other lines on their own line."""
    while True:
        line = link.readline()
        if not line:
            continue
        status = parse_status(line)
        if status is not None:
            sys.stdout.write("\r" + format_status(status) + "   ")
            sys.stdout.flush()
        else:
            print(f"\n< {line}")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port", help="serial port, e.g. /dev/cu.usbserial-0001")
    args = ap.parse_args()

    link = Link(args.port)
    threading.Thread(target=reader, args=(link,), daemon=True).start()

    print(COMMAND_HELP)
    for line in sys.stdin:
        cmd = line.strip()
        if cmd == "quit":
            break
        if cmd and not link.send(cmd):
            print("[not connected, command not sent]")


if __name__ == "__main__":
    main()
