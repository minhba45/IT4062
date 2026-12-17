#!/usr/bin/env python3
"""Deterministic protocol fixture for developing C's client without A/B.

Not the application server: canned event 3, request 12, invitation 21.
Any valid account can REGISTER/LOGIN. Passwords and data are not persisted.
--fragment sends replies in tiny chunks; --notify emits NOTI while idle.
"""
import argparse
import socketserver
import threading
import time

ARITY = dict(REGISTER=2, LOGIN=2, LOGOUT=0, CREATE_EVENT=4, LIST_EVENTS=0,
             LIST_MY_EVENTS=0, EVENT_DETAIL=1, REQUEST_JOIN=1, LIST_REQUESTS=0,
             ACCEPT_REQUEST=1, INVITE=2, LIST_INVITES=0, ACCEPT_INVITE=1,
             DECLINE_INVITE=1, PING=0)
EVENT = "3|Họp lớp|2026-12-20 18:00|Hà Nội"


class MockHandler(socketserver.StreamRequestHandler):
    def setup(self):
        super().setup()
        self.write_lock = threading.Lock()
        self.stopped = threading.Event()
        self.username = None
        self.invite_pending = True

    def send(self, text):
        data = text.encode("utf-8")
        with self.write_lock:
            size = 3 if self.server.fragment else len(data)
            for off in range(0, len(data), size):
                self.request.sendall(data[off:off + size])
                if self.server.fragment:
                    time.sleep(0.001)

    def notifications(self):
        while not self.stopped.wait(0.5):
            try:
                self.send("NOTI|NEW_INVITE|21|3|Họp lớp|alice\n")
            except OSError:
                return

    def handle(self):
        if self.server.notify:
            threading.Thread(target=self.notifications, daemon=True).start()
        try:
            while True:
                raw = self.rfile.readline(2049)
                if not raw:
                    return
                if len(raw) > 2048 or not raw.endswith(b"\n"):
                    while raw and not raw.endswith(b"\n"):
                        raw = self.rfile.readline(2049)
                    self.send("400|Dòng quá dài\n")
                    continue
                try:
                    fields = raw.decode("utf-8").rstrip("\n").removesuffix("\r").split("|")
                except UnicodeDecodeError:
                    self.send("400|UTF-8 không hợp lệ\n")
                    continue
                command, args = fields[0], fields[1:]
                if command not in ARITY or not 0 <= len(args) - ARITY[command] <= command.startswith("LIST_"):
                    reply = "400|Lệnh không hợp lệ\n"
                elif command not in ("REGISTER", "LOGIN", "PING") and self.username is None:
                    reply = "401|Chưa đăng nhập\n"
                else:
                    reply = self.reply(command, args)
                self.send(reply)
        except (OSError, ConnectionError):
            pass
        finally:
            self.stopped.set()

    def reply(self, command, args):
        if command == "REGISTER":
            return "201|Đăng ký thành công (mock)\n"
        if command == "LOGIN":
            if self.username:
                return "411|Đã đăng nhập\n"
            self.username = args[0]
            return f"200|2|{self.username}\n"
        if command == "LOGOUT":
            self.username = None
            return "200|Đã đăng xuất\n"
        if command == "PING":
            return "200|PONG\n"
        if command.startswith("LIST_") and args:
            return "200|0\n"  # fixture chỉ có một trang
        if command == "LIST_EVENTS":
            return f"200|1\nITEM|{EVENT}|alice|2\n"
        if command == "LIST_MY_EVENTS":
            return f"200|1\nITEM|{EVENT}|MEMBER\n"
        if command == "EVENT_DETAIL":
            return f"200|{EVENT}|alice|Họp lớp K66|2\nMEMBER|alice|OWNER\nMEMBER|{self.username}|MEMBER\n"
        if command == "LIST_REQUESTS":
            return "200|1\nITEM|12|3|Họp lớp|charlie|2026-12-01 09:15\n"
        if command == "LIST_INVITES":
            return ("200|1\nITEM|21|3|Họp lớp|alice|2026-12-01 08:40\n"
                    if self.invite_pending else "200|0\n")
        if command in ("ACCEPT_INVITE", "DECLINE_INVITE"):
            if not self.invite_pending:
                return "410|Lời mời đã được xử lý\n"
            self.invite_pending = False
            return "200|3\n"
        return {"CREATE_EVENT": "201|3\n", "REQUEST_JOIN": "201|12\n",
                "ACCEPT_REQUEST": "200|3\n", "INVITE": "201|21\n"}[command]


class MockServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5500)
    parser.add_argument("--fragment", action="store_true")
    parser.add_argument("--notify", action="store_true")
    args = parser.parse_args()
    with MockServer((args.host, args.port), MockHandler) as server:
        server.fragment, server.notify = args.fragment, args.notify
        print(f"Mock server: {server.server_address} (Ctrl+C để dừng)", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
