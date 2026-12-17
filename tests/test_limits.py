#!/usr/bin/env python3
"""Giữ kết nối, phân trang, từ chối lời mời và giới hạn số kết nối.

Mỗi test tự mở server thật với CSDL tạm. Chạy: make test-limits
"""
import os
from pathlib import Path
import resource
import socket
import sqlite3
import subprocess
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
PAGE = 100  # PROTO_PAGE_SIZE trong include/protocol.h


class Peer:
    def __init__(self, port):
        self.socket = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.file = self.socket.makefile("rb")

    def line(self):
        return self.file.readline().decode().rstrip("\n")

    def ask(self, command):
        self.socket.sendall((command + "\n").encode())
        while True:
            line = self.line()
            if not line.startswith("NOTI|"):
                return line

    def listing(self, command):
        head = self.ask(command)
        assert head.startswith("200|"), head
        return [self.line() for _ in range(int(head.split("|")[1]))]

    def pages(self, command):
        """Đọc mọi trang: con trỏ là ID ở dòng ITEM cuối của trang trước."""
        result = [self.listing(command)]
        while len(result[-1]) == PAGE:
            result.append(self.listing(f"{command}|{result[-1][-1].split('|')[1]}"))
        return result

    def close(self):
        self.file.close()
        self.socket.close()


class LimitTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="it4062-limits-")
        self.addCleanup(directory.cleanup)
        self.database = str(Path(directory.name) / "events.db")
        self.log_path = Path(directory.name) / "server.log"

    def start(self, fd_limit=None, **env):
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        limit = (lambda: resource.setrlimit(resource.RLIMIT_NOFILE, (fd_limit, fd_limit))) if fd_limit else None
        with open(self.log_path, "w") as log:
            self.server = subprocess.Popen([str(ROOT / "bin/server"), str(self.port), self.database],
                                           stdout=log, stderr=log, preexec_fn=limit,
                                           env={**os.environ, **env})
        self.addCleanup(self.stop)
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", self.port), timeout=0.1).close()
                return
            except OSError:
                time.sleep(0.02)
        self.fail("Server startup timeout")

    def stop(self):
        self.server.terminate()
        self.server.wait(timeout=5)

    def peer(self, name=None):
        peer = Peer(self.port)
        self.addCleanup(peer.close)
        if name:
            self.assertTrue(peer.ask(f"REGISTER|{name}|123456").startswith("201|"))
            self.assertTrue(peer.ask(f"LOGIN|{name}|123456").startswith("200|"))
        return peer

    def cli(self, **env):
        child = subprocess.Popen([str(ROOT / "bin/client"), "127.0.0.1", str(self.port)],
                                 stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 env={**os.environ, **env})

        def cleanup():
            if child.poll() is None:
                child.kill()
                child.wait()
            for stream in (child.stdin, child.stdout, child.stderr):
                stream.close()
        self.addCleanup(cleanup)
        return child

    def seed(self, count, time_of=lambda i: "2035-01-01 10:00"):
        """alice có `count` sự kiện tên dài tối đa; trả về danh sách event_id."""
        with sqlite3.connect(self.database) as db:
            owner = db.execute("SELECT user_id FROM users WHERE username='alice'").fetchone()[0]
            ids = []
            for i in range(count):
                ids.append(db.execute("INSERT INTO events(owner_id,name,start_time,location) VALUES(?,?,?,?)",
                                      (owner, "x" * 100, time_of(i), "y" * 200)).lastrowid)
                db.execute("INSERT INTO event_members(event_id,user_id,role) VALUES(?,?,'OWNER')", (ids[-1], owner))
        return ids

    # --- 1. Giữ kết nối --------------------------------------------------

    def test_ping_needs_no_login(self):
        self.start()
        self.assertEqual(self.peer().ask("PING"), "200|PONG")

    def test_idle_client_gets_notification_then_eof(self):
        self.start(IDLE_TIMEOUT_SEC="1")
        peer = self.peer()
        self.assertTrue(peer.line().startswith("NOTI|IDLE_TIMEOUT|"))
        self.assertEqual(peer.file.readline(), b"")

    def test_cli_stays_connected_while_user_is_idle(self):
        self.start(IDLE_TIMEOUT_SEC="3")
        child = self.cli(PING_INTERVAL_SEC="1")
        time.sleep(5.5)
        out, err = child.communicate(b"REGISTER|alice|123456\nQUIT\n", timeout=5)
        self.assertEqual((child.returncode, err), (0, b""))
        self.assertTrue(out.startswith(b"201|"), out)  # không in PONG của PING ngầm

    def test_cli_explains_idle_disconnect(self):
        self.start(IDLE_TIMEOUT_SEC="1")
        child = self.cli(PING_INTERVAL_SEC="0")
        self.assertEqual(child.wait(timeout=6), 1)
        self.assertIn("IDLE_TIMEOUT", child.stdout.read().decode())
        self.assertNotIn("không đúng giao thức", child.stderr.read().decode())

    # --- 2. Phân trang ---------------------------------------------------

    def test_list_events_pages_reach_every_event_in_time_order(self):
        self.start()
        alice = self.peer("alice")
        # ID tăng nhưng thời điểm giảm: con trỏ phải theo (start_time, event_id).
        ids = self.seed(250, lambda i: f"2035-01-{28 - i // 10:02d} 10:00")
        pages = alice.pages("LIST_EVENTS")
        self.assertEqual([len(p) for p in pages], [100, 100, 50])
        rows = [row.split("|") for page in pages for row in page]
        self.assertEqual(sorted(int(r[1]) for r in rows), ids)
        order = [(r[3], int(r[1])) for r in rows]
        self.assertEqual(order, sorted(order))

    def test_list_my_events_pages_reach_every_event(self):
        self.start()
        alice = self.peer("alice")
        ids = self.seed(250)
        pages = alice.pages("LIST_MY_EVENTS")
        self.assertEqual([int(r.split("|")[1]) for p in pages for r in p], ids)

    def test_past_events_only_in_my_events(self):
        self.start()
        alice = self.peer("alice")
        today = time.strftime("%Y-%m-%d") + " 00:00"
        past, current = self.seed(2, lambda i: ["2000-01-01 08:00", today][i])
        ids = lambda command: [int(row.split("|")[1]) for row in alice.listing(command)]
        self.assertEqual(ids("LIST_EVENTS"), [current])
        self.assertEqual(ids("LIST_MY_EVENTS"), [past, current])

    def test_event_may_start_this_minute_but_not_earlier(self):
        self.start()
        alice = self.peer("alice")
        at = lambda offset: time.strftime("%Y-%m-%d %H:%M", time.localtime(time.time() + offset))
        self.assertTrue(alice.ask(f"CREATE_EVENT|A|{at(-120)}|HN|").startswith("400|"))
        self.assertTrue(alice.ask(f"CREATE_EVENT|A|{at(60)}|HN|").startswith("201|"))

    def test_list_requests_pages_reach_every_request(self):
        self.start()
        alice = self.peer("alice")
        self.peer("bob")
        ids = self.seed(600)
        with sqlite3.connect(self.database) as db:
            bob = db.execute("SELECT user_id FROM users WHERE username='bob'").fetchone()[0]
            db.executemany("INSERT INTO join_requests(event_id,user_id) VALUES(?,?)", [(i, bob) for i in ids])
        pages = alice.pages("LIST_REQUESTS")
        self.assertEqual([int(r.split("|")[2]) for p in pages for r in p], ids)

    def test_inbox_works_with_1200_invitations(self):
        self.start()
        self.peer("alice")
        bob = self.peer("bob")
        ids = self.seed(1200)
        with sqlite3.connect(self.database) as db:
            a, b = (db.execute("SELECT user_id FROM users WHERE username=?", (n,)).fetchone()[0]
                    for n in ("alice", "bob"))
            db.executemany("INSERT INTO invitations(event_id,inviter_id,invitee_id) VALUES(?,?,?)",
                           [(i, a, b) for i in ids])
        pages = bob.pages("LIST_INVITES")
        self.assertEqual([int(r.split("|")[2]) for p in pages for r in p], ids)

    def test_bad_cursor_is_rejected(self):
        self.start()
        alice = self.peer("alice")
        for command in ("LIST_EVENTS", "LIST_MY_EVENTS", "LIST_REQUESTS", "LIST_INVITES"):
            for cursor in ("|abc", "|0", "|", "|1|2"):
                self.assertTrue(alice.ask(command + cursor).startswith("400|"), command + cursor)

    def test_cli_tells_how_to_get_next_page(self):
        self.start()
        self.peer("alice").ask("LOGOUT")
        ids = self.seed(150)
        child = self.cli()
        out, err = child.communicate(f"LOGIN|alice|123456\nLIST_EVENTS\nLIST_EVENTS|{ids[99]}\nQUIT\n".encode(),
                                     timeout=5)
        self.assertEqual(child.returncode, 0, err)
        text = out.decode()
        self.assertEqual(text.count("ITEM|"), 150)
        self.assertEqual(text.count("[Còn tiếp]"), 1)
        self.assertIn(f"[Còn tiếp] LIST_EVENTS|{ids[99]}\n", text)

    # --- 3. Từ chối lời mời ----------------------------------------------

    def test_decline_invite(self):
        self.start()
        alice, bob, charlie = self.peer("alice"), self.peer("bob"), self.peer("charlie")
        event = alice.ask("CREATE_EVENT|Hop lop|2035-01-01 10:00|HN|").split("|")[1]
        invite = alice.ask(f"INVITE|{event}|bob").split("|")[1]
        self.assertTrue(self.peer().ask("DECLINE_INVITE|abc").startswith("400|"))
        self.assertTrue(self.peer().ask(f"DECLINE_INVITE|{invite}").startswith("401|"))
        self.assertTrue(bob.ask("DECLINE_INVITE|999").startswith("404|"))
        self.assertTrue(charlie.ask(f"DECLINE_INVITE|{invite}").startswith("403|"))
        self.assertEqual(bob.ask(f"DECLINE_INVITE|{invite}"), f"200|{event}")
        self.assertEqual(bob.listing("LIST_INVITES"), [])
        self.assertTrue(bob.ask(f"DECLINE_INVITE|{invite}").startswith("410|"))
        self.assertTrue(bob.ask(f"ACCEPT_INVITE|{invite}").startswith("410|"))
        self.assertEqual(len(alice.listing("LIST_MY_EVENTS")), 1)
        self.assertEqual(bob.listing("LIST_MY_EVENTS"), [])
        with sqlite3.connect(self.database) as db:
            self.assertEqual(db.execute("SELECT status,responded_at IS NOT NULL FROM invitations").fetchall(),
                             [("DECLINED", 1)])
        self.assertTrue(alice.ask(f"INVITE|{event}|bob").startswith("201|"))  # mời lại được

    # --- 4. Giới hạn số kết nối ------------------------------------------

    def cpu_seconds(self):
        fields = Path(f"/proc/{self.server.pid}/stat").read_text().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")

    def test_too_many_connections_are_refused_without_spinning(self):
        self.start(fd_limit=64)
        alice = self.peer("alice")
        extra = [self.peer() for _ in range(100)]
        before = self.cpu_seconds()
        time.sleep(1)
        self.assertLess(self.cpu_seconds() - before, 0.3)
        self.assertLess(self.log_path.stat().st_size, 100_000)
        self.assertTrue(extra[-1].line().startswith("500|"))
        # Vẫn còn fd dự trữ để SQLite mở file journal.
        self.assertTrue(alice.ask("CREATE_EVENT|Hop lop|2035-01-01 10:00|HN|").startswith("201|"))
        # Có chỗ trống thì nhận kết nối mới trở lại.
        extra[0].close()
        time.sleep(0.2)
        self.assertEqual(self.peer().ask("PING"), "200|PONG")


if __name__ == "__main__":
    unittest.main(verbosity=2)
