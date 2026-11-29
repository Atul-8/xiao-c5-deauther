#!/usr/bin/env python3
"""Unit tests for the Windows serial tools. No real serial port is touched.

Run from the repository root::

    python esp32-c5/tools/test_tool_selftest.py

The tests replace ``pyserial.Serial`` with :class:`FakeSerial` (via
``unittest.mock``) and drive the console/probe logic with in-memory
streams, so they never open COM4 and never reset the device.
"""

from __future__ import annotations

import io
import os
import sys
import threading
import time
import unittest
from collections import deque
from contextlib import ExitStack
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import serial  # noqa: E402

import serial_console_win as console  # noqa: E402
import serial_probe as probe  # noqa: E402


# ---------------------------------------------------------------------------
# Test doubles
# ---------------------------------------------------------------------------

class FakeSerial:
    """Minimal stand-in for ``serial.Serial``.

    Defaults mirror pyserial's freshly-opened port: DTR and RTS are high
    until the tool deasserts them, which is exactly the behaviour we assert.
    """

    instances: list["FakeSerial"] = []

    def __init__(self, **kwargs):
        self.kwargs = kwargs
        self.port = kwargs.get("port")
        self.baudrate = kwargs.get("baudrate")
        self.timeout = kwargs.get("timeout")
        self.writes: list[bytes] = []
        self.rx_chunks: deque[bytes] = deque()
        self.on_read = None
        self.fail_write: Exception | None = None
        self.read_calls = 0
        self.flush_count = 0
        self.closed = False
        self.order: list[tuple[str, object]] = []

        self._dtr = True
        self._rts = True
        self.dtr_history: list[bool] = []
        self.rts_history: list[bool] = []
        self._is_open = True

        FakeSerial.instances.append(self)

    # -- modem control lines ------------------------------------------------
    @property
    def dtr(self) -> bool:
        return self._dtr

    @dtr.setter
    def dtr(self, value) -> None:
        self._dtr = bool(value)
        self.dtr_history.append(self._dtr)
        self.order.append(("dtr", self._dtr))

    @property
    def rts(self) -> bool:
        return self._rts

    @rts.setter
    def rts(self, value) -> None:
        self._rts = bool(value)
        self.rts_history.append(self._rts)
        self.order.append(("rts", self._rts))

    # -- serial API ---------------------------------------------------------
    @property
    def is_open(self) -> bool:
        return self._is_open

    def read(self, size: int = 1) -> bytes:
        self.read_calls += 1
        if not self._is_open:
            raise serial.SerialException("port is closed")
        if self.on_read is not None:
            self.on_read()
        if self.rx_chunks:
            return self.rx_chunks.popleft()
        return b""

    def write(self, data) -> int:
        if not self._is_open:
            raise serial.SerialException("port is closed")
        if self.fail_write is not None:
            raise self.fail_write
        if isinstance(data, str):
            raise TypeError("serial writes must be bytes")
        payload = bytes(data)
        self.writes.append(payload)
        self.order.append(("write", payload))
        return len(payload)

    def flush(self) -> None:
        self.flush_count += 1
        self.order.append(("flush", None))

    def close(self) -> None:
        self.closed = True
        self._is_open = False
        self.order.append(("close", None))


class ByteSink:
    """Thread-safe binary sink used instead of sys.stdout.buffer."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._buf = bytearray()
        self.flush_count = 0

    def write(self, data: bytes) -> int:
        with self._lock:
            self._buf.extend(data)
        return len(data)

    def flush(self) -> None:
        with self._lock:
            self.flush_count += 1

    def value(self) -> bytes:
        with self._lock:
            return bytes(self._buf)


class FakeClock:
    """Deterministic monotonic clock for the probe timeout tests."""

    def __init__(self, start: float = 0.0) -> None:
        self.now = float(start)

    def __call__(self) -> float:
        return self.now

    def sleep(self, seconds: float) -> None:
        self.now += max(0.0, float(seconds))

    def advance(self, seconds: float) -> None:
        self.now += float(seconds)


def make_serial(clock: FakeClock, chunks=(), step: float = 0.01) -> FakeSerial:
    ser = FakeSerial()
    ser.rx_chunks.extend(chunks)
    ser.on_read = lambda: clock.advance(step)
    return ser


# ---------------------------------------------------------------------------
# serial_console_win tests
# ---------------------------------------------------------------------------

class ConsoleToolTests(unittest.TestCase):
    def setUp(self) -> None:
        FakeSerial.instances.clear()

    def test_parser_defaults(self):
        args = console.parse_args([])
        self.assertEqual(args.port, "COM4")
        self.assertEqual(args.baud, 115200)
        self.assertTrue(args.dtr_low)
        self.assertIsNone(args.send)
        self.assertEqual(console.split_commands(["help; status ;", "scan"]),
                         ["help", "status", "scan"])

    def test_open_serial_is_8n1_no_flow_and_lines_low(self):
        with mock.patch("serial.Serial", FakeSerial):
            ser = console.open_serial("COM9", 115200)

        self.assertEqual(ser.port, "COM9")
        self.assertEqual(ser.baudrate, 115200)
        self.assertEqual(ser.kwargs["bytesize"], serial.EIGHTBITS)
        self.assertEqual(ser.kwargs["parity"], serial.PARITY_NONE)
        self.assertEqual(ser.kwargs["stopbits"], serial.STOPBITS_ONE)
        self.assertFalse(ser.kwargs["xonxoff"])
        self.assertFalse(ser.kwargs["rtscts"])
        self.assertFalse(ser.kwargs["dsrdtr"])
        self.assertGreater(ser.timeout, 0)
        self.assertLessEqual(ser.timeout, 0.2)

        # DTR and RTS must be deasserted immediately after open.
        self.assertEqual(ser.dtr_history, [False])
        self.assertEqual(ser.rts_history, [False])
        self.assertFalse(ser.dtr)
        self.assertFalse(ser.rts)

    def test_open_serial_can_leave_lines_untouched(self):
        with mock.patch("serial.Serial", FakeSerial):
            ser = console.open_serial("COM9", 115200, dtr_low=False)
        self.assertEqual(ser.dtr_history, [])
        self.assertEqual(ser.rts_history, [])
        self.assertTrue(ser.dtr)

    def test_close_serial_deasserts_dtr_then_closes(self):
        ser = FakeSerial()
        console.close_serial(ser)

        self.assertEqual(ser.dtr_history[-1], False)
        self.assertEqual(ser.rts_history[-1], False)
        self.assertTrue(ser.closed)

        kinds = [kind for kind, _ in ser.order]
        self.assertIn("dtr", kinds)
        self.assertLess(kinds.index("dtr"), kinds.index("close"))
        self.assertLess(kinds.index("rts"), kinds.index("close"))

    def test_encode_line_normalises_crlf(self):
        self.assertEqual(console.encode_line("help\r\n"), b"help\n")
        self.assertEqual(console.encode_line(b"scan"), b"scan\n")
        self.assertEqual(console.encode_line("  status  "), b"  status  \n")

    def test_stdin_lines_are_sent_with_lf(self):
        ser = FakeSerial()
        stdin = io.StringIO("scan\nstatus\n\n   \n")
        sink = ByteSink()
        err = io.StringIO()

        rc = console.run_console(ser, stdin=stdin, stdout=sink, err=err)

        self.assertEqual(rc, 0)
        self.assertEqual(ser.writes, [b"scan\n", b"status\n"])
        self.assertEqual(err.getvalue(), "")

    def test_reader_thread_streams_raw_bytes_to_stdout(self):
        ser = FakeSerial()
        ser.rx_chunks.extend([b"main: serial up\r\n", b"help>> "])
        sink = ByteSink()
        stop = threading.Event()

        thread = console.start_reader(ser, stop, sink, io.StringIO())
        try:
            deadline = time.monotonic() + 2.0
            while time.monotonic() < deadline:
                if sink.value() == b"main: serial up\r\nhelp>> ":
                    break
                time.sleep(0.01)
        finally:
            stop.set()
            thread.join(timeout=2.0)

        self.assertFalse(thread.is_alive())
        self.assertEqual(sink.value(), b"main: serial up\r\nhelp>> ")
        self.assertGreaterEqual(sink.flush_count, 2)

    def test_main_send_mode_end_to_end(self):
        err = io.StringIO()
        with (
            mock.patch("serial.Serial", FakeSerial),
            mock.patch.object(console, "SEND_GAP", 0),
            mock.patch("sys.stderr", err),
        ):
            rc = console.main([
                "--port", "COM9",
                "--send", "help; status ;",
                "--send-wait", "0",
            ])

        self.assertEqual(rc, 0)
        ser = FakeSerial.instances[-1]
        self.assertEqual(ser.writes, [b"help\n", b"status\n"])
        self.assertFalse(ser.dtr)
        self.assertFalse(ser.rts)
        self.assertTrue(ser.closed)
        self.assertIn("[TX] help", err.getvalue())

    def test_main_open_failure_returns_2(self):
        err = io.StringIO()
        with (
            mock.patch(
                "serial.Serial",
                side_effect=serial.SerialException("access denied"),
            ),
            mock.patch("sys.stderr", err),
        ):
            rc = console.main(["--port", "COM4"])
        self.assertEqual(rc, 2)
        self.assertIn("cannot open COM4", err.getvalue())


# ---------------------------------------------------------------------------
# serial_probe tests
# ---------------------------------------------------------------------------

class ProbeToolTests(unittest.TestCase):
    def setUp(self) -> None:
        FakeSerial.instances.clear()

    def test_parser(self):
        args = probe.parse_args([
            "--port", "COM9", "--baud", "9600",
            "--cmd", "scan", "--cmd", "ls",
            "--wait", "2.5", "--timeout", "30",
            "--hexdump",
        ])
        self.assertEqual(args.port, "COM9")
        self.assertEqual(args.baud, 9600)
        self.assertEqual(args.cmd, ["scan", "ls"])
        self.assertEqual(args.wait, 2.5)
        self.assertEqual(args.timeout, 30.0)
        self.assertTrue(args.hexdump)
        self.assertTrue(args.dtr_low)

        defaults = probe.parse_args([])
        self.assertEqual(defaults.port, "COM4")
        self.assertEqual(defaults.baud, 115200)
        self.assertEqual(defaults.wait, 1.5)
        self.assertEqual(defaults.timeout, 60.0)
        self.assertFalse(defaults.hexdump)

    def test_probe_sends_commands_in_order_and_collects_output(self):
        clock = FakeClock()
        ser = make_serial(
            clock,
            [
                b"scan: start (dual-band)\r\n",
                b"scan: 2 APs\r\n",
                b"idx  ch  band   rssi  bssid              ssid\r\n",
            ],
        )
        out = io.StringIO()
        err = io.StringIO()

        rc = probe.probe(
            ser, ["scan", "ls"],
            wait_s=0.2, timeout_s=10.0, drain_s=0.0,
            out=out, err=err, clock=clock, sleep=clock.sleep,
        )

        self.assertEqual(rc, probe.EXIT_OK)
        self.assertEqual(ser.writes, [b"scan\n", b"ls\n"])
        text = out.getvalue()
        self.assertIn("[TX] scan", text)
        self.assertIn("[TX] ls", text)
        self.assertIn("[RX] scan: start (dual-band)", text)
        self.assertIn("[RX] scan: 2 APs", text)
        self.assertIn("[RX] idx  ch  band", text)
        self.assertIn("result=OK", text)
        self.assertLess(text.index("[TX] scan"), text.index("[TX] ls"))
        self.assertIn("sent=2/2", text)

    def test_probe_no_output_returns_exit_3(self):
        clock = FakeClock()
        ser = make_serial(clock, [])
        out = io.StringIO()
        err = io.StringIO()

        rc = probe.probe(
            ser, ["help"],
            wait_s=0.1, timeout_s=5.0, drain_s=0.0,
            out=out, err=err, clock=clock, sleep=clock.sleep,
        )

        self.assertEqual(rc, probe.EXIT_NO_OUTPUT)
        self.assertEqual(ser.writes, [b"help\n"])
        self.assertIn("no device output", err.getvalue())
        self.assertIn("result=FAIL", out.getvalue())

    def test_probe_timeout_stops_before_next_command(self):
        clock = FakeClock()
        ser = make_serial(clock, [])
        err = io.StringIO()
        out = io.StringIO()

        rc = probe.probe(
            ser, ["one", "two"],
            wait_s=1.0, timeout_s=1.0, drain_s=0.0,
            out=out, err=err, clock=clock, sleep=clock.sleep,
        )

        self.assertEqual(rc, probe.EXIT_TIMEOUT)
        # The second command must not be sent once the budget is exhausted.
        self.assertEqual(ser.writes, [b"one\n"])
        self.assertIn("--timeout", err.getvalue())
        self.assertIn("sent=1/2", out.getvalue())

    def test_probe_hexdump_renders_received_bytes(self):
        clock = FakeClock()
        ser = make_serial(clock, [b"AB\r\n"])
        out = io.StringIO()

        rc = probe.probe(
            ser, ["status"],
            wait_s=0.1, timeout_s=5.0, drain_s=0.0, hexdump=True,
            out=out, err=io.StringIO(), clock=clock, sleep=clock.sleep,
        )

        self.assertEqual(rc, probe.EXIT_OK)
        self.assertIn("41 42 0d 0a", out.getvalue())

    def test_probe_write_failure_returns_exit_2(self):
        clock = FakeClock()
        ser = make_serial(clock, [])
        ser.fail_write = serial.SerialException("write boom")
        err = io.StringIO()

        rc = probe.probe(
            ser, ["scan"],
            wait_s=0.1, timeout_s=5.0, drain_s=0.0,
            out=io.StringIO(), err=err, clock=clock, sleep=clock.sleep,
        )

        self.assertEqual(rc, probe.EXIT_WRITE_FAILED)
        self.assertEqual(ser.writes, [])
        self.assertIn("write failed", err.getvalue())

    def test_probe_main_end_to_end_with_fake_port(self):
        ser = FakeSerial()
        ser.rx_chunks.extend([b"commands:\r\n", b"  scan ...\r\n"])
        stdout = io.StringIO()

        with ExitStack() as stack:
            stack.enter_context(
                mock.patch.object(probe, "open_serial", return_value=ser)
            )
            stack.enter_context(mock.patch("sys.stdout", stdout))
            rc = probe.main([
                "--port", "COM9", "--cmd", "help",
                "--wait", "0.05", "--timeout", "5", "--drain", "0",
            ])

        self.assertEqual(rc, probe.EXIT_OK)
        self.assertEqual(ser.writes, [b"help\n"])
        self.assertTrue(ser.closed)
        text = stdout.getvalue()
        self.assertIn("[TX] help", text)
        self.assertIn("[RX] commands:", text)
        self.assertIn("DTR/RTS LOW", text)


if __name__ == "__main__":
    unittest.main(verbosity=2)
