#!/usr/bin/env python3
"""Exercise the compiled CLI over real TCP, including hostile framing."""
import os
from pathlib import Path
import select
import socket
import subprocess
import threading
import unittest
from mock_server import MockHandler, MockServer

ROOT = Path(__file__).resolve().parents[1]
NOTI = "NOTI|NEW_INVITE|21|3|Họp lớp|alice\n"


class ClientTests(unittest.TestCase):
    def launch(self, port):
        process = subprocess.Popen([str(ROOT / "bin/client"), "127.0.0.1", str(port)],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        def cleanup():
            if process.poll() is None:
                process.kill()
                process.wait()
            for stream in (process.stdin, process.stdout, process.stderr):
                stream.close()
        self.addCleanup(cleanup)
        return process

    def fixture(self, handler):
        listener = socket.socket()
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        self.addCleanup(listener.close)
        errors = []

        def run():
            try:
                with listener.accept()[0] as connection:
                    connection.settimeout(4)
                    with connection.makefile("rb") as incoming:
                        handler(connection, incoming)
            except BaseException as error:
                errors.append(error)

        thread = threading.Thread(target=run, daemon=True)
        thread.start()
        return self.launch(listener.getsockname()[1]), thread, errors

    def test_all_15_commands_against_fragmenting_mock(self):
        server = MockServer(("127.0.0.1", 0), MockHandler)
        server.fragment, server.notify = True, False
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        commands = ["REGISTER|bob|123456", "LOGIN|bob|123456",
                    "CREATE_EVENT|Họp lớp|2026-12-20 18:00|Hà Nội|", "LIST_EVENTS",
                    "LIST_MY_EVENTS", "EVENT_DETAIL|3", "REQUEST_JOIN|3", "LIST_REQUESTS",
                    "ACCEPT_REQUEST|12", "INVITE|3|charlie", "LIST_INVITES", "ACCEPT_INVITE|21",
                    "DECLINE_INVITE|21", "PING", "LOGOUT"]
        process = self.launch(server.server_address[1])
        stdout, stderr = process.communicate(("\n".join(commands) + "\nQUIT\n").encode(), timeout=10)
        self.assertEqual(process.returncode, 0, stderr.decode())
        self.assertEqual(stderr, b"")
        lines = stdout.decode().splitlines()
        self.assertEqual(sum(line.startswith(("200|", "201|")) for line in lines), 14)
        self.assertIn("410|Lời mời đã được xử lý", lines)  # DECLINE sau ACCEPT
        self.assertIn("MEMBER|alice|OWNER", lines)
        self.assertIn("ITEM|21|3|Họp lớp|alice|2026-12-01 08:40", lines)

    def test_notifications_and_one_outstanding_command(self):
        def handler(connection, incoming):
            self.assertEqual(incoming.readline(), b"LIST_INVITES\n")
            self.assertFalse(select.select([connection], [], [], 0.1)[0], "Pipelined second command")
            # NOTI while waiting for a header, split UTF-8 bytes, coalesced rows,
            # and NOTI while consuming a multi-line list must not advance it.
            reply = NOTI + "200|2\nITEM|21|3|Họp lớp|alice|2026-12-01 08:40\n" + NOTI + \
                    "ITEM|22|4|Đá bóng|alice|2026-12-01 08:41\n"
            for byte in reply.encode():
                connection.sendall(bytes([byte]))
            self.assertEqual(incoming.readline(), b"LOGOUT\n")
            connection.sendall(b"200|Bye\n")
            self.assertEqual(incoming.readline(), b"")

        process, thread, errors = self.fixture(handler)
        stdout, stderr = process.communicate(b"LIST_INVITES\nLOGOUT\nQUIT\n", timeout=8)
        thread.join(5)
        self.assertFalse(errors, errors)
        self.assertEqual(process.returncode, 0, stderr.decode())
        self.assertEqual(stdout.decode().count("[Thông báo]"), 2)
        self.assertIn("ITEM|22|4|Đá bóng", stdout.decode())

    def test_idle_notification_without_newline_on_stdin(self):
        release = threading.Event()
        self.addCleanup(release.set)

        def handler(connection, incoming):
            connection.sendall(NOTI.encode())
            release.wait(4)

        process, thread, errors = self.fixture(handler)
        # A partial input line must not trap the client in blocking getline().
        process.stdin.write(b"LOG")
        process.stdin.flush()
        self.assertTrue(select.select([process.stdout], [], [], 2)[0])
        self.assertIn("[Thông báo]", os.read(process.stdout.fileno(), 4096).decode())
        # Leave no pending command; complete the partial line as an invalid local command.
        process.stdin.write(b"XXX\nQUIT\n")
        process.stdin.flush()
        process.communicate(timeout=3)
        release.set()
        thread.join(5)
        self.assertFalse(errors, errors)
        self.assertEqual(process.returncode, 0)

    def test_invalid_input_never_sent_and_empty_description_preserved(self):
        def handler(connection, incoming):
            self.assertEqual(incoming.readline(), "CREATE_EVENT|Tên|2026-12-20 18:00|Nơi|\n".encode())
            connection.sendall(b"201|3\n")
            self.assertEqual(incoming.readline(), b"")

        process, thread, errors = self.fixture(handler)
        invalid = ["LOGIN|ab|123456", "LOGIN|bob|123", "INVITE|0|bob", "ACCEPT_INVITE|99999999999999999999",
                   "INVITE|1|bo-b", "CREATE_EVENT|Tên|2026-02-30 12:00|Nơi|", "LIST_INVITES|", "BOGUS",
                   "LOGIN|bob|12\r3456", "X" * 6000, "LIST_EVENTS\0"]
        data = "\n".join(invalid + ["CREATE_EVENT|Tên|2026-12-20 18:00|Nơi|", "QUIT", ""])
        _, stderr = process.communicate(data.encode(), timeout=8)
        thread.join(5)
        self.assertFalse(errors, errors)
        self.assertEqual(process.returncode, 0)
        self.assertIn("Lệnh không hợp lệ", stderr.decode())

    def test_rejects_malformed_or_incomplete_server_responses(self):
        for reply in [b"200|no_count\n", b"200|1\nMEMBER|bob|MEMBER\n",
                      b"200|1\n", b"x" * 2048 + b"\n", b"200|0\x00\n"]:
            with self.subTest(reply=reply[:40]):
                def handler(connection, incoming):
                    self.assertEqual(incoming.readline(), b"LIST_INVITES\n")
                    connection.sendall(reply)
                    connection.shutdown(socket.SHUT_WR)
                process, thread, errors = self.fixture(handler)
                process.communicate(b"LIST_INVITES\nQUIT\n", timeout=5)
                thread.join(5)
                self.assertFalse(errors, errors)
                self.assertNotEqual(process.returncode, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
