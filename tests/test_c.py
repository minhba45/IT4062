#!/usr/bin/env python3
"""C integration tests. Starts the REAL server with a temporary SQLite DB."""
import concurrent.futures
import os
from pathlib import Path
import select
import socket
import sqlite3
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]


class Peer:
    def __init__(self, port):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=3)
        self.file = self.socket.makefile("rb")
        self.notifications = []

    def line(self):
        line = self.file.readline()
        if not line:
            raise AssertionError("Server disconnected unexpectedly")
        return line.decode().rstrip("\n")

    def ask(self, command):
        self.socket.sendall((command + "\n").encode())
        while True:
            line = self.line()
            if line.startswith("NOTI|"):
                self.notifications.append(line)
            else:
                return line

    def listing(self, command):
        head = self.ask(command)
        assert head.startswith("200|"), head
        return [self.line() for _ in range(int(head.split("|")[-1]))]

    def notification(self):
        return self.notifications.pop(0) if self.notifications else self.line()

    def close(self):
        self.file.close()
        self.socket.close()


class InvitationTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="it4062-c-")
        self.addCleanup(self.directory.cleanup)
        self.database = str(Path(self.directory.name) / "events.db")
        self.peers = []
        self.addCleanup(lambda: [c.close() for c in self.peers])
        self.start_server()
        self.alice = self.account("alice")
        self.bob = self.account("bob")
        self.charlie = self.account("charlie")
        self.event = self.created(self.alice.ask("CREATE_EVENT|Họp lớp|2026-12-20 18:00|Hà Nội|"))

    def start_server(self):
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        self.server = subprocess.Popen([str(ROOT / "bin/server"), str(self.port), self.database],
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop_server)
        for _ in range(100):
            try:
                with socket.create_connection(("127.0.0.1", self.port), timeout=0.1):
                    return
            except OSError:
                if self.server.poll() is not None:
                    self.fail("Server failed to start")
                time.sleep(0.02)
        self.fail("Server startup timeout")

    def stop_server(self):
        if self.server.poll() is None:
            self.server.terminate()
            self.server.wait(timeout=5)

    def account(self, name, register=True):
        peer = Peer(self.port)
        self.peers.append(peer)
        if register:
            self.assertTrue(peer.ask(f"REGISTER|{name}|123456").startswith("201|"))
        self.assertTrue(peer.ask(f"LOGIN|{name}|123456").startswith("200|"))
        return peer

    def created(self, line):
        self.assertTrue(line.startswith("201|"), line)
        return int(line.split("|")[1])

    def sql(self, sql, parameters=()):
        with sqlite3.connect(self.database) as db:
            return db.execute(sql, parameters).fetchall()

    def invite(self, name="bob", sender=None):
        return self.created((sender or self.alice).ask(f"INVITE|{self.event}|{name}"))

    def test_permissions_status_and_notifications(self):
        guest = Peer(self.port)
        self.peers.append(guest)
        for command in ("INVITE|0|bob", "INVITE|1|a", "ACCEPT_INVITE|-1"):
            self.assertTrue(guest.ask(command).startswith("400|"))
        self.assertTrue(guest.ask("INVITE|1|bob").startswith("401|"))
        self.assertTrue(guest.ask("LIST_INVITES").startswith("401|"))
        self.assertTrue(guest.ask("ACCEPT_INVITE|1").startswith("401|"))
        self.assertTrue(self.charlie.ask("INVITE|999999|bob").startswith("404|"))
        self.assertTrue(self.charlie.ask(f"INVITE|{self.event}|absent").startswith("404|"))
        self.assertTrue(self.charlie.ask(f"INVITE|{self.event}|bob").startswith("403|"))
        self.assertTrue(self.alice.ask(f"INVITE|{self.event}|alice").startswith("409|"))
        invite = self.invite()
        self.assertEqual(self.bob.notification(), f"NOTI|NEW_INVITE|{invite}|{self.event}|Họp lớp|alice")
        self.assertTrue(self.alice.ask(f"INVITE|{self.event}|bob").startswith("409|"))
        self.assertEqual(self.charlie.listing("LIST_INVITES"), [])
        row = self.bob.listing("LIST_INVITES")[0].split("|")
        self.assertEqual(row[:5], ["ITEM", str(invite), str(self.event), "Họp lớp", "alice"])
        self.assertRegex(row[5], r"^\d{4}-\d{2}-\d{2} \d{2}:\d{2}$")
        self.assertTrue(self.charlie.ask(f"ACCEPT_INVITE|{invite}").startswith("403|"))
        self.assertTrue(self.bob.ask("ACCEPT_INVITE|999999").startswith("404|"))
        self.assertEqual(self.bob.ask(f"ACCEPT_INVITE|{invite}"), f"200|{self.event}")
        self.assertEqual(self.alice.notification(), f"NOTI|INVITE_ACCEPTED|{invite}|{self.event}|Họp lớp|bob")
        self.assertTrue(self.bob.ask(f"ACCEPT_INVITE|{invite}").startswith("410|"))
        self.assertTrue(self.charlie.ask(f"ACCEPT_INVITE|{invite}").startswith("403|"))
        self.assertEqual(self.bob.listing("LIST_INVITES"), [])
        self.invite("charlie", self.bob)  # A MEMBER can invite too.
        self.assertEqual(self.sql("SELECT status,responded_at IS NOT NULL FROM invitations WHERE invite_id=?", (invite,)),
                         [("ACCEPTED", 1)])

    def test_invite_closes_request(self):
        request = self.created(self.bob.ask(f"REQUEST_JOIN|{self.event}"))
        self.assertTrue(self.alice.notification().startswith("NOTI|NEW_REQUEST|"))
        invite = self.invite()
        self.bob.notification()
        self.assertTrue(self.bob.ask(f"REQUEST_JOIN|{self.event}").startswith("409|"))
        self.assertEqual(self.bob.ask(f"ACCEPT_INVITE|{invite}"), f"200|{self.event}")
        self.assertTrue(self.alice.ask(f"ACCEPT_REQUEST|{request}").startswith("410|"))
        self.assertEqual(self.sql("SELECT status FROM join_requests WHERE request_id=?", (request,)), [("CANCELLED",)])

    def test_request_closes_invite(self):
        request = self.created(self.bob.ask(f"REQUEST_JOIN|{self.event}"))
        self.alice.notification()
        invite = self.invite()
        self.bob.notification()
        self.assertEqual(self.alice.ask(f"ACCEPT_REQUEST|{request}"), f"200|{self.event}")
        self.assertTrue(self.bob.notification().startswith("NOTI|REQUEST_ACCEPTED|"))
        self.assertTrue(self.bob.ask(f"ACCEPT_INVITE|{invite}").startswith("410|"))
        self.assertEqual(self.sql("SELECT status,responded_at IS NOT NULL FROM invitations WHERE invite_id=?", (invite,)),
                         [("CANCELLED", 1)])

    def test_offline_and_restart_persistence(self):
        self.bob.ask("LOGOUT")
        invite = self.invite()
        self.bob = self.account("bob", register=False)
        self.assertIn(f"ITEM|{invite}|", self.bob.listing("LIST_INVITES")[0])
        self.stop_server()
        for peer in self.peers:
            peer.close()
        self.peers.clear()
        self.start_server()
        self.bob = self.account("bob", register=False)
        self.assertIn(f"ITEM|{invite}|", self.bob.listing("LIST_INVITES")[0])

    def test_atomic_rollback_and_no_push_on_failure(self):
        request = self.created(self.bob.ask(f"REQUEST_JOIN|{self.event}"))
        self.alice.notification()
        invite = self.invite()
        self.bob.notification()
        self.sql("CREATE TRIGGER fail_cancel BEFORE UPDATE ON join_requests BEGIN SELECT RAISE(ABORT,'test failure'); END")
        self.assertTrue(self.bob.ask(f"ACCEPT_INVITE|{invite}").startswith("500|"))
        self.assertEqual(self.sql("SELECT status FROM invitations WHERE invite_id=?", (invite,)), [("PENDING",)])
        self.assertEqual(self.sql("SELECT status FROM join_requests WHERE request_id=?", (request,)), [("PENDING",)])
        self.assertEqual(self.sql("SELECT COUNT(*) FROM event_members WHERE event_id=?", (self.event,)), [(1,)])
        self.assertEqual(self.alice.ask("LIST_INVITES"), "200|0")
        self.assertEqual(self.alice.notifications, [])
        self.sql("DROP TRIGGER fail_cancel")
        self.assertEqual(self.bob.ask(f"ACCEPT_INVITE|{invite}"), f"200|{self.event}")

    def test_duplicate_simultaneous_inviters(self):
        invite = self.invite("charlie")
        self.charlie.notification()
        self.charlie.ask(f"ACCEPT_INVITE|{invite}")
        self.alice.notification()
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            replies = list(pool.map(lambda peer: peer.ask(f"INVITE|{self.event}|bob"), [self.alice, self.charlie]))
        self.assertEqual(sorted(reply[:3] for reply in replies), ["201", "409"])
        self.assertEqual(len(self.bob.listing("LIST_INVITES")), 1)

    def test_commit_failure_does_not_push_or_persist(self):
        self.sql("CREATE TABLE commit_guard(user_id INTEGER REFERENCES users(user_id) DEFERRABLE INITIALLY DEFERRED)")
        self.sql("CREATE TRIGGER fail_commit AFTER INSERT ON invitations BEGIN INSERT INTO commit_guard VALUES(999999); END")
        self.assertTrue(self.alice.ask(f"INVITE|{self.event}|bob").startswith("500|"))
        self.assertEqual(self.sql("SELECT COUNT(*) FROM invitations"), [(0,)])
        self.assertEqual(self.sql("SELECT COUNT(*) FROM commit_guard"), [(0,)])
        self.assertEqual(self.bob.ask("LIST_INVITES"), "200|0")
        self.assertEqual(self.bob.notifications, [])
        self.sql("DROP TRIGGER fail_commit")
        self.invite()  # COMMIT failure must release the transaction too.

    def test_concurrent_accept_request_and_invite(self):
        request = self.created(self.bob.ask(f"REQUEST_JOIN|{self.event}"))
        self.alice.notification()
        invite = self.invite()
        self.bob.notification()
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            first = pool.submit(self.alice.ask, f"ACCEPT_REQUEST|{request}")
            second = pool.submit(self.bob.ask, f"ACCEPT_INVITE|{invite}")
            replies = [first.result(), second.result()]
        self.assertEqual(sorted(reply[:3] for reply in replies), ["200", "410"])
        self.assertEqual(self.sql("SELECT COUNT(*) FROM event_members WHERE event_id=?", (self.event,)), [(2,)])
        states = [self.sql("SELECT status FROM invitations WHERE invite_id=?", (invite,))[0][0],
                  self.sql("SELECT status FROM join_requests WHERE request_id=?", (request,))[0][0]]
        self.assertEqual(sorted(states), ["ACCEPTED", "CANCELLED"])

    def test_list_overflow_returns_one_complete_error(self):
        # More than the server's 64 KiB response buffer; never emit a partial list.
        with sqlite3.connect(self.database) as db:
            bob = db.execute("SELECT user_id FROM users WHERE username='bob'").fetchone()[0]
            alice = db.execute("SELECT user_id FROM users WHERE username='alice'").fetchone()[0]
            for i in range(900):
                event = db.execute("INSERT INTO events(owner_id,name,start_time,location) VALUES(?,?,?,?)",
                                   (alice, "x" * 100, "2026-12-20 18:00", "Hà Nội")).lastrowid
                db.execute("INSERT INTO invitations(event_id,inviter_id,invitee_id) VALUES(?,?,?)", (event, alice, bob))
        self.assertTrue(self.bob.ask("LIST_INVITES").startswith("500|"))
        self.assertTrue(self.bob.ask("LOGOUT").startswith("200|"))

    def test_three_real_cli_clients_demo(self):
        clients = []
        for _ in range(3):
            child = subprocess.Popen([str(ROOT / "bin/client"), "127.0.0.1", str(self.port)],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                     bufsize=0)
            clients.append(child)
            def cleanup(process=child):
                if process.poll() is None:
                    process.kill()
                    process.wait()
                for stream in (process.stdin, process.stdout, process.stderr):
                    stream.close()
            self.addCleanup(cleanup)

        def line(child):
            result = bytearray()
            deadline = time.monotonic() + 3
            while not result.endswith(b"\n"):
                self.assertTrue(select.select([child.stdout], [], [], max(0, deadline-time.monotonic()))[0],
                                "CLI output timed out")
                byte = os.read(child.stdout.fileno(), 1)
                self.assertTrue(byte, "CLI exited unexpectedly")
                result.extend(byte)
            return result.decode().rstrip("\n")

        def ask(child, command):
            child.stdin.write((command+"\n").encode())
            return line(child)

        an, binh, chi = clients
        for child, name in zip(clients, ("demo_an", "demo_binh", "demo_chi")):
            self.assertTrue(ask(child, f"REGISTER|{name}|123456").startswith("201|"))
            self.assertTrue(ask(child, f"LOGIN|{name}|123456").startswith("200|"))
        event = self.created(ask(an, "CREATE_EVENT|Demo|2026-12-20 18:00|Hà Nội|"))
        invite = self.created(ask(an, f"INVITE|{event}|demo_binh"))
        self.assertIn(f"NOTI|NEW_INVITE|{invite}|{event}|Demo|demo_an", line(binh))
        self.assertEqual(ask(binh, f"ACCEPT_INVITE|{invite}"), f"200|{event}")
        self.assertIn(f"NOTI|INVITE_ACCEPTED|{invite}|{event}|Demo|demo_binh", line(an))
        request = self.created(ask(chi, f"REQUEST_JOIN|{event}"))
        self.assertIn(f"NOTI|NEW_REQUEST|{request}|{event}|Demo|demo_chi", line(an))
        self.assertEqual(ask(an, f"ACCEPT_REQUEST|{request}"), f"200|{event}")
        self.assertIn(f"NOTI|REQUEST_ACCEPTED|{request}|{event}|Demo", line(chi))
        self.assertEqual(self.sql("SELECT COUNT(*) FROM event_members WHERE event_id=?", (event,)), [(3,)])
        for child in clients:
            _, stderr = child.communicate(b"QUIT\n", timeout=3)
            self.assertEqual(child.returncode, 0, stderr.decode())


if __name__ == "__main__":
    unittest.main(verbosity=2)
