#!/usr/bin/env python3
"""Non-interactive probe for the XIAO ESP32-C5 deauther serial CLI.

Opens the USB-Serial-JTAG CDC port with DTR/RTS held LOW, discards any
stale bytes for 0.5 s, sends each ``--cmd`` in order, collects the
device output, and prints a timestamped ``[TX]`` / ``[RX]`` timeline.
It never resets the chip and never uses DTR/RTS pulses, and it works on
Windows (pyserial only, no termios/fcntl).

Usage::

    python serial_probe.py --port COM4 --cmd "help" --cmd "status"
    python serial_probe.py --cmd "scan" --cmd "ls" --wait 8
    python serial_probe.py --cmd "status" --hexdump

Exit codes: 0 opened and received device output, 1 cannot open port,
2 serial write failure, 3 no device output, 4 --timeout exceeded,
5 other serial error, 130 interrupted.
"""

from __future__ import annotations

import argparse
import os
import sys
import time

try:
    import serial  # noqa: F401  (probe reuses serial helpers from console)
except ImportError:  # pragma: no cover - environment problem, not logic
    sys.stderr.write(
        "serial_probe: pyserial is required. "
        "Install it with: python -m pip install pyserial\n"
    )
    raise SystemExit(2)

# Allow ``python esp32-c5/tools/serial_probe.py`` from any directory, while
# still reusing the DTR/RTS-safe open/close logic from serial_console_win.
_HERE = os.path.dirname(os.path.abspath(__file__))
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

from serial_console_win import (  # noqa: E402
    DEFAULT_BAUD,
    DEFAULT_PORT,
    READ_CHUNK,
    close_serial,
    open_serial,
    send_line,
)

EXIT_OK = 0
EXIT_OPEN_FAILED = 1
EXIT_WRITE_FAILED = 2
EXIT_NO_OUTPUT = 3
EXIT_TIMEOUT = 4
EXIT_SERIAL_ERROR = 5
EXIT_INTERRUPTED = 130

POLL_INTERVAL = 0.01
DRAIN_SECONDS = 0.5


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="serial_probe.py",
        description=(
            "Send commands to the ESP32-C5 deauther CLI (COM4 @ 115200, "
            "DTR/RTS held LOW) and print a timestamped TX/RX timeline."
        ),
        epilog=(
            "Exit codes:\n"
            "  0  port opened and any device output was received\n"
            "  1  could not open the port (busy / wrong name)\n"
            "  2  serial write failed\n"
            "  3  port opened but no device output arrived\n"
            "  4  --timeout exceeded before/while running the commands\n"
            "  5  other serial read/write error\n"
            " 130  interrupted (Ctrl-C)\n"
            "\n"
            "Notes:\n"
            "  * DTR and RTS are deasserted right after opening; this tool\n"
            "    never resets the chip via modem control lines.\n"
            "  * --timeout is a total budget. It must cover --drain plus\n"
            "    len(--cmd) x --wait, otherwise the probe aborts with code 4.\n"
            "  * `scan` and `dev scan` need a larger --wait (5-13 s).\n"
            "\n"
            "Examples:\n"
            "  python serial_probe.py --cmd \"help\" --cmd \"status\"\n"
            "  python serial_probe.py --cmd \"scan\" --cmd \"ls\" --wait 8\n"
            "  python serial_probe.py --cmd \"status\" --hexdump\n"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--port", default=DEFAULT_PORT,
        help="serial port (default: %(default)s)",
    )
    parser.add_argument(
        "--baud", type=int, default=DEFAULT_BAUD,
        help="baud rate (default: %(default)s)",
    )
    parser.add_argument(
        "--cmd", action="append", metavar="CMD", default=None,
        help="command to send; repeat --cmd for an ordered sequence",
    )
    parser.add_argument(
        "--wait", type=float, default=1.5, metavar="SEC",
        help="seconds to collect output after each command (default: %(default)s)",
    )
    parser.add_argument(
        "--timeout", type=float, default=60.0, metavar="SEC",
        help="total probe budget in seconds (default: %(default)s)",
    )
    parser.add_argument(
        "--drain", type=float, default=DRAIN_SECONDS, metavar="SEC",
        help="seconds of stale data to discard before the first command "
             "(default: %(default)s)",
    )
    parser.add_argument(
        "--hexdump", action="store_true",
        help="render received bytes as a hex dump instead of text lines",
    )
    parser.add_argument(
        "--dtr-low", action=argparse.BooleanOptionalAction, default=True,
        help=(
            "hold DTR and RTS LOW after opening (default: enabled; keep it "
            "enabled on the XIAO ESP32-C5)"
        ),
    )
    return parser


def parse_args(argv=None) -> argparse.Namespace:
    return build_parser().parse_args(argv)


# ---------------------------------------------------------------------------
# Timeline rendering
# ---------------------------------------------------------------------------

def _stamp(t: float, t0: float) -> str:
    return f"[{t - t0:+9.3f}s]"


class Timeline:
    """Print RX data line by line (or as hex), interleaved with TX markers."""

    def __init__(self, out, t0: float, hexdump: bool = False):
        self.out = out
        self.t0 = t0
        self.hexdump = hexdump
        self._pending = bytearray()
        self._pending_t: float | None = None

    def tx(self, t: float, command: str) -> None:
        self.flush()
        self._emit(f"{_stamp(t, self.t0)} [TX] {command}")

    def rx(self, t: float, data: bytes) -> None:
        if not data:
            return
        if self.hexdump:
            self.flush()
            self._hexdump(t, data)
            return
        if not self._pending:
            self._pending_t = t
        self._pending.extend(data)
        # The firmware logs CRLF; assemble complete lines so a read that
        # splits "\r\n" across two chunks still produces one clean line.
        while True:
            index = self._pending.find(b"\n")
            if index < 0:
                break
            raw = bytes(self._pending[: index + 1])
            del self._pending[: index + 1]
            self._emit_rx_line(self._pending_t or t, raw)
            self._pending_t = t
        if len(self._pending) > 8192:  # never let a line-less stream grow forever
            self._emit_rx_line(self._pending_t or t, bytes(self._pending))
            self._pending.clear()
            self._pending_t = None

    def flush(self) -> None:
        if self._pending:
            self._emit_rx_line(self._pending_t or 0.0, bytes(self._pending))
            self._pending.clear()
            self._pending_t = None

    def _emit_rx_line(self, t: float, raw: bytes) -> None:
        text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
        if not text:
            return
        self._emit(f"{_stamp(t, self.t0)} [RX] {text}")

    def _hexdump(self, t: float, data: bytes) -> None:
        stamp = _stamp(t, self.t0)
        for offset in range(0, len(data), 16):
            chunk = data[offset: offset + 16]
            hexpart = " ".join(f"{byte:02x}" for byte in chunk)
            text = "".join(chr(byte) if 32 <= byte < 127 else "." for byte in chunk)
            self._emit(f"{stamp} [RX] {offset:04x}  {hexpart:<47}  {text}")

    def _emit(self, line: str) -> None:
        try:
            print(line, file=self.out)
            flush = getattr(self.out, "flush", None)
            if flush is not None:
                flush()
        except (BrokenPipeError, ValueError):
            pass


# ---------------------------------------------------------------------------
# Probe core
# ---------------------------------------------------------------------------

def read_window(
    ser,
    duration: float,
    *,
    clock=time.monotonic,
    sleep=time.sleep,
    chunk_size: int = READ_CHUNK,
):
    """Read for ``duration`` seconds and return ``[(timestamp, bytes), ...]``.

    ``clock``/``sleep`` are injectable for unit tests. A non-positive
    duration returns immediately without touching the port (used for
    ``--drain 0`` and ``--wait 0``).
    """
    if duration <= 0:
        return []
    deadline = clock() + max(0.0, duration)
    events = []
    while True:
        data = ser.read(chunk_size)
        now = clock()
        if data:
            events.append((now, data))
        remaining = deadline - now
        if remaining <= 0:
            break
        if not data:
            sleep(min(POLL_INTERVAL, remaining))
    return events


def probe(
    ser,
    commands,
    *,
    wait_s: float = 1.5,
    timeout_s: float = 60.0,
    drain_s: float = DRAIN_SECONDS,
    hexdump: bool = False,
    out=None,
    err=None,
    clock=time.monotonic,
    sleep=time.sleep,
) -> int:
    """Run ``commands`` in order and print the timeline; return an exit code.

    The serial port is expected to be already open with DTR/RTS low (see
    ``serial_console_win.open_serial``); this function does not close it.
    """
    out = sys.stdout if out is None else out
    err = sys.stderr if err is None else err
    commands = list(commands or [])

    start = clock()
    deadline = start + max(0.0, timeout_s)
    timeline = Timeline(out, start, hexdump=hexdump)
    total_rx = 0
    sent = 0
    rc = EXIT_OK

    # 1) Throw away bytes from before the probe (boot log, stale output).
    drain_duration = max(0.0, min(drain_s, deadline - clock()))
    try:
        drained = read_window(ser, drain_duration, clock=clock, sleep=sleep)
    except Exception as exc:
        print(f"serial_probe: read failed while draining: {exc}", file=err)
        print("=== summary: result=FAIL (serial error) ===", file=out)
        return EXIT_SERIAL_ERROR
    drain_bytes = sum(len(data) for _, data in drained)
    total_rx += drain_bytes
    print(
        f"[drain] {drain_duration:.2f}s, {drain_bytes} byte(s) discarded",
        file=out,
    )

    # 2) Send each command, then collect output for --wait seconds.
    for index, command in enumerate(commands, 1):
        now = clock()
        if now + max(0.0, wait_s) > deadline:
            print(
                f"serial_probe: --timeout {timeout_s:g}s too short: command "
                f"{index}/{len(commands)} ({command!r}) would need "
                f"{wait_s:g}s more; raise --timeout or lower --wait.",
                file=err,
            )
            rc = EXIT_TIMEOUT
            break

        try:
            send_line(ser, command)
        except Exception as exc:
            print(
                f"serial_probe: write failed for command {index} "
                f"({command!r}): {exc}",
                file=err,
            )
            rc = EXIT_WRITE_FAILED
            break
        sent += 1
        timeline.tx(clock(), command)

        try:
            events = read_window(ser, wait_s, clock=clock, sleep=sleep)
        except Exception as exc:
            print(
                f"serial_probe: read failed after command {index} "
                f"({command!r}): {exc}",
                file=err,
            )
            rc = EXIT_SERIAL_ERROR
            break
        for timestamp, data in events:
            timeline.rx(timestamp, data)
            total_rx += len(data)

    timeline.flush()
    elapsed = clock() - start

    # 3) Success means: port opened and the device said *something*.
    if rc == EXIT_OK and total_rx == 0:
        print(
            "serial_probe: no device output received (port opened, but "
            "nothing came back). Check --port/--baud, confirm the firmware "
            "is running and not stuck in download mode.",
            file=err,
        )
        rc = EXIT_NO_OUTPUT

    result = "OK" if rc == EXIT_OK else "FAIL"
    print(
        f"=== summary: sent={sent}/{len(commands)} cmds, rx={total_rx} bytes, "
        f"elapsed={elapsed:.2f}s, result={result} ===",
        file=out,
    )
    return rc


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv=None) -> int:
    args = parse_args(argv)
    commands = list(args.cmd or [])

    try:
        ser = open_serial(args.port, args.baud, dtr_low=args.dtr_low)
    except Exception as exc:
        print(
            f"serial_probe: cannot open {args.port}: {exc}\n"
            f"  close any monitor / terminal / esptool using the port; "
            f"do not use DTR/RTS reset tools on the XIAO C5.",
            file=sys.stderr,
        )
        return EXIT_OPEN_FAILED

    lines = "LOW" if args.dtr_low else "untouched"
    print(
        f"=== serial_probe: {args.port} @ {args.baud} 8N1 | "
        f"DTR/RTS {lines} | {len(commands)} cmd(s) ===",
        flush=True,
    )
    try:
        return probe(
            ser,
            commands,
            wait_s=args.wait,
            timeout_s=args.timeout,
            drain_s=args.drain,
            hexdump=args.hexdump,
        )
    except KeyboardInterrupt:
        print("\nserial_probe: interrupted", file=sys.stderr)
        return EXIT_INTERRUPTED
    except Exception as exc:
        print(f"serial_probe: unexpected serial failure: {exc}", file=sys.stderr)
        return EXIT_SERIAL_ERROR
    finally:
        close_serial(ser)


if __name__ == "__main__":
    sys.exit(main())
