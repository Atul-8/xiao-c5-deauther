#!/usr/bin/env python3
"""Interactive serial console for the XIAO ESP32-C5 deauther (Windows).

Windows port of ``serial_console.py`` (which uses termios/fcntl and only
runs on Linux). This version uses pyserial only and speaks the same
plain-text, newline-terminated CLI protocol implemented in
``main/cli.c``.

The XIAO ESP32-C5's USB-Serial-JTAG controller reacts badly to the CDC
modem control lines: pyserial opens a port with DTR=True by default,
which can strap the chip into download mode. Therefore DTR and RTS are
deasserted immediately after ``Serial(...)`` returns, and this tool
never uses DTR/RTS pulses to reset the chip. Do not run esptool or an
auto-reset monitor against the same port.

Usage::

    python serial_console_win.py                      # COM4, 115200
    python serial_console_win.py --port COM4
    python serial_console_win.py --send "help;status" --send-wait 2

Exit codes: 0 normal / Ctrl-C / EOF, 1 serial write failure,
2 could not open the port or empty --send.
"""

from __future__ import annotations

import argparse
import sys
import threading
import time

try:
    import serial
except ImportError:  # pragma: no cover - environment problem, not logic
    sys.stderr.write(
        "serial_console_win: pyserial is required. "
        "Install it with: python -m pip install pyserial\n"
    )
    raise SystemExit(2)

DEFAULT_PORT = "COM4"
DEFAULT_BAUD = 115200

READ_TIMEOUT = 0.05       # small polling timeout for the reader thread
WRITE_TIMEOUT = 1.0
READ_CHUNK = 4096
SEND_GAP = 0.1            # let the firmware consume one line before the next
SEND_WAIT = 1.0           # default drain time after --send commands


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="serial_console_win.py",
        description=(
            "Interactive serial console for the ESP32-C5 deauther over the "
            "USB-Serial-JTAG CDC port (Windows / pyserial)."
        ),
        epilog=(
            "DTR/RTS are held LOW immediately after opening because pyserial "
            "defaults to DTR=True, which can trap the XIAO ESP32-C5 in "
            "download mode. This tool never resets the chip via DTR/RTS.\n"
            "\n"
            "Examples:\n"
            "  python serial_console_win.py --port COM4\n"
            "  python serial_console_win.py --send \"help;status\" --send-wait 2\n"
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
        "--dtr-low", action=argparse.BooleanOptionalAction, default=True,
        help=(
            "hold DTR and RTS LOW after opening (default: enabled; keep it "
            "enabled on the XIAO ESP32-C5)"
        ),
    )
    parser.add_argument(
        "--send", action="append", metavar='"CMD1;CMD2"',
        help=(
            "non-interactive mode: send these ';'-separated commands, read for "
            "--send-wait seconds, then exit (may be repeated)"
        ),
    )
    parser.add_argument(
        "--send-wait", type=float, default=SEND_WAIT, metavar="SEC",
        help="seconds to keep reading after --send commands (default: %(default)s)",
    )
    return parser


def parse_args(argv=None) -> argparse.Namespace:
    return build_parser().parse_args(argv)


# ---------------------------------------------------------------------------
# Serial helpers
# ---------------------------------------------------------------------------

def open_serial(
    port: str,
    baud: int = DEFAULT_BAUD,
    dtr_low: bool = True,
    read_timeout: float = READ_TIMEOUT,
) -> "serial.Serial":
    """Open ``port`` as 8N1, no flow control, and deassert DTR/RTS at once.

    pyserial's ``Serial`` constructor opens the port with DTR asserted. The
    ``ser.dtr = False`` / ``ser.rts = False`` assignments are deliberately
    the first statements after the constructor returns: that is the only
    moment the host controls the modem lines, and any delay leaves a window
    in which the C5 can latch BOOT low.

    Raises whatever pyserial raises on failure. If DTR/RTS cannot be
    deasserted, the port is closed again and the exception is re-raised,
    because keeping the port open with DTR high is unsafe on this board.
    """
    ser = serial.Serial(
        port=port,
        baudrate=baud,
        bytesize=serial.EIGHTBITS,
        parity=serial.PARITY_NONE,
        stopbits=serial.STOPBITS_ONE,
        timeout=read_timeout,
        write_timeout=WRITE_TIMEOUT,
        xonxoff=False,
        rtscts=False,
        dsrdtr=False,
    )
    if dtr_low:
        try:
            ser.dtr = False
            ser.rts = False
        except Exception:
            try:
                ser.close()
            except Exception:
                pass
            raise
    return ser


def close_serial(ser) -> None:
    """Deassert DTR first, then RTS, then close.

    Deasserting DTR before closing matches the open-time safety rule and
    avoids a modem-line pulse when the handle disappears. No serial flush
    is attempted: a stuck CDC device must never block shutdown. Errors here
    are swallowed because this runs from cleanup paths.
    """
    if ser is None:
        return
    try:
        ser.dtr = False
    except Exception:
        pass
    try:
        ser.rts = False
    except Exception:
        pass
    try:
        ser.close()
    except Exception:
        pass


def encode_line(line) -> bytes:
    """Normalise one CLI line to UTF-8 + a single trailing ``\\n``."""
    if isinstance(line, (bytes, bytearray)):
        text = bytes(line).decode("utf-8", errors="replace")
    else:
        text = str(line)
    return text.rstrip("\r\n").encode("utf-8", errors="replace") + b"\n"


def send_line(ser, line) -> int:
    """Write one command line (UTF-8 + ``\\n``) to the device."""
    payload = encode_line(line)
    written = ser.write(payload)
    return int(written) if written is not None else len(payload)


def split_commands(specs) -> list[str]:
    """Flatten repeated ``--send`` arguments, splitting each on ';'."""
    commands: list[str] = []
    for spec in specs or []:
        for part in str(spec).split(";"):
            part = part.strip()
            if part:
                commands.append(part)
    return commands


def _safe_write_err(err, text: str) -> None:
    try:
        err.write(text)
        err.flush()
    except (BrokenPipeError, ValueError, AttributeError):
        pass


# ---------------------------------------------------------------------------
# I/O threads
# ---------------------------------------------------------------------------

def reader_loop(ser, stop: threading.Event, out, err=None) -> None:
    """Stream raw device bytes to ``out`` (a binary stream) until stopped."""
    err = sys.stderr if err is None else err
    while not stop.is_set():
        try:
            data = ser.read(READ_CHUNK)
        except Exception as exc:  # closed port, USB unplug, mock error, ...
            if not stop.is_set():
                _safe_write_err(err, f"\n[serial read stopped: {exc}]\n")
            return
        if not data:
            # read() already waited READ_TIMEOUT; this keeps Ctrl-C / close
            # responsive without busy-spinning.
            stop.wait(0.02)
            continue
        try:
            out.write(data)
            out.flush()
        except (BrokenPipeError, ValueError):
            stop.set()
            return


def start_reader(ser, stop: threading.Event, out, err=None) -> threading.Thread:
    thread = threading.Thread(
        target=reader_loop,
        args=(ser, stop, out, err),
        name="serial-reader",
        daemon=True,
    )
    thread.start()
    return thread


def _binary_stdout(stdout):
    """Accept a binary stream, a text stream (use .buffer), or sys.stdout."""
    stream = sys.stdout if stdout is None else stdout
    return getattr(stream, "buffer", stream)


def run_console(ser, stdin=None, stdout=None, err=None) -> int:
    """Forward stdin lines to the device while streaming device output.

    Works for a real terminal (``for line in sys.stdin``) and for a pipe
    (automation): each non-blank line is sent with ``\\n`` appended. EOF or
    Ctrl-C stops the reader and returns 0; a serial write error returns 1.
    The caller owns closing the port.
    """
    stdin = sys.stdin if stdin is None else stdin
    err = sys.stderr if err is None else err
    out = _binary_stdout(stdout)
    stop = threading.Event()
    reader = start_reader(ser, stop, out, err)
    rc = 0
    try:
        for raw in stdin:
            line = (
                raw.decode("utf-8", errors="replace")
                if isinstance(raw, (bytes, bytearray))
                else raw
            )
            line = line.rstrip("\r\n")
            if not line.strip():
                continue
            try:
                send_line(ser, line)
            except Exception as exc:
                _safe_write_err(err, f"\n[write failed: {exc}]\n")
                rc = 1
                break
    except KeyboardInterrupt:
        _safe_write_err(err, "\n[interrupted]\n")
    except (OSError, UnicodeDecodeError) as exc:  # stdin read failure
        _safe_write_err(err, f"\n[stdin read failed: {exc}]\n")
        rc = 1
    finally:
        stop.set()
        reader.join(timeout=1.0)
    return rc


def run_send_mode(
    ser,
    commands,
    send_wait: float = SEND_WAIT,
    stdout=None,
    err=None,
    gap: float = SEND_GAP,
) -> int:
    """Send a fixed command list, keep reading for ``send_wait`` seconds."""
    err = sys.stderr if err is None else err
    out = _binary_stdout(stdout)
    stop = threading.Event()
    reader = start_reader(ser, stop, out, err)
    rc = 0
    try:
        for index, command in enumerate(commands):
            if index and gap > 0:
                time.sleep(gap)
            try:
                send_line(ser, command)
            except Exception as exc:
                _safe_write_err(err, f"\n[write failed: {exc}]\n")
                rc = 1
                break
            _safe_write_err(err, f"[TX] {command}\n")
        if rc == 0 and send_wait > 0:
            time.sleep(send_wait)
    except KeyboardInterrupt:
        _safe_write_err(err, "\n[interrupted while sending]\n")
    finally:
        stop.set()
        reader.join(timeout=1.0)
    return rc


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main(argv=None) -> int:
    args = parse_args(argv)
    commands = split_commands(args.send)

    try:
        ser = open_serial(args.port, args.baud, dtr_low=args.dtr_low)
    except Exception as exc:
        _safe_write_err(
            sys.stderr,
            f"serial_console_win: cannot open {args.port}: {exc}\n"
            f"  close any monitor / terminal / esptool using the port; "
            f"do not use DTR/RTS reset tools on the XIAO C5.\n",
        )
        return 2

    lines = "LOW" if args.dtr_low else "untouched"
    _safe_write_err(
        sys.stderr,
        f"[connected {args.port} @ {args.baud} 8N1 | DTR/RTS {lines} | "
        f"Ctrl-C to quit]\n",
    )

    rc = 0
    try:
        if args.send is not None:
            if not commands:
                _safe_write_err(
                    sys.stderr,
                    "serial_console_win: --send contained no commands\n",
                )
                rc = 2
            else:
                _safe_write_err(
                    sys.stderr,
                    f"[sending {len(commands)} command(s), then reading "
                    f"{args.send_wait:g}s]\n",
                )
                rc = run_send_mode(
                    ser, commands, send_wait=args.send_wait, err=sys.stderr
                )
        else:
            rc = run_console(ser, err=sys.stderr)
    except KeyboardInterrupt:
        rc = 0
    except Exception as exc:
        _safe_write_err(sys.stderr, f"\n[unexpected serial error: {exc}]\n")
        rc = 1
    finally:
        close_serial(ser)
        _safe_write_err(sys.stderr, "\n[bye]\n")
    return rc


if __name__ == "__main__":
    sys.exit(main())
