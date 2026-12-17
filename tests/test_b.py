#!/usr/bin/env python3
"""
test_b.py - Kiem tra phan cua B qua socket that: tai khoan, su kien,
yeu cau tham gia, ma loi va thong bao real-time.

Chay:
    make
    ./bin/server 5500 test.db &
    python3 tests/test_b.py                 # mac dinh cong 5500
    python3 tests/test_b.py 5600 test.db    # them duong dan CSDL de soi bang users

Ten tai khoan co hau to ngau nhien nen chay lai nhieu lan tren cung mot
CSDL van dung.
"""
import os
import random
import socket
import sqlite3
import string
import sys

HOST = "127.0.0.1"
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 5500
DB_PATH = sys.argv[2] if len(sys.argv) > 2 else None
TAG = "".join(random.choices(string.ascii_lowercase + string.digits, k=6))

passed = 0
failed = 0


def check(ok, what):
    global passed, failed
    if ok:
        passed += 1
    else:
        failed += 1
        print(f"  THAT BAI: {what}")


class Client:
    def __init__(self, timeout=3.0):
        self.sock = socket.create_connection((HOST, PORT), timeout=timeout)
        self.buf = b""
        self.noti = []  # NOTI nhan duoc trong luc cho phan hoi

    def send(self, line: str):
        self.sock.sendall((line + "\n").encode())

    def _read_line(self, timeout):
        self.sock.settimeout(timeout)
        while b"\n" not in self.buf:
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                return None
            if not chunk:
                return None
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.decode()

    def recv_line(self, timeout=3.0):
        """Dong phan hoi tiep theo; NOTI xen giua duoc cat vao self.noti."""
        while True:
            line = self._read_line(timeout)
            if line is not None and line.startswith("NOTI|"):
                self.noti.append(line)
                continue
            return line

    def wait_noti(self, timeout=2.0):
        if self.noti:
            return self.noti.pop(0)
        line = self._read_line(timeout)
        return line

    def ask(self, line: str):
        self.send(line)
        return self.recv_line()

    def ask_list(self, line: str):
        """Gui lenh tra danh sach, doc dong dau 'MA|...' roi dung so dong da hua."""
        head = self.ask(line)
        if head is None or not head.startswith("200|"):
            return head, []
        n = int(head.split("|")[-1])
        return head, [self.recv_line() for _ in range(n)]

    def close(self):
        self.sock.close()


def user(name):
    return f"{name}_{TAG}"


def login(name, password="matkhau123"):
    c = Client()
    c.ask(f"REGISTER|{user(name)}|{password}")
    r = c.ask(f"LOGIN|{user(name)}|{password}")
    assert r.startswith("200|"), r
    c.uid = int(r.split("|")[1])
    c.name = user(name)
    return c


# ---------------------------------------------------------------------------


def test_register_login():
    print("REGISTER, LOGIN")
    c = Client()
    name = user("dk")
    check(c.ask(f"REGISTER|{name}|matkhau123") == "201|Đăng ký thành công", "dang ky -> 201")
    check(c.ask(f"REGISTER|{name}|khac123456").startswith("409|"), "trung username -> 409")
    check(c.ask("REGISTER|ab|matkhau123").startswith("400|"), "username 2 ky tu -> 400")
    check(c.ask("REGISTER|" + "a" * 33 + "|matkhau123").startswith("400|"),
          "username 33 ky tu -> 400")
    check(c.ask("REGISTER|co dau cach|matkhau123").startswith("400|"),
          "username co dau cach -> 400")
    check(c.ask(f"REGISTER|{user('ngan')}|12345").startswith("400|"), "password 5 byte -> 400")
    check(c.ask(f"REGISTER|{user('dai')}|" + "x" * 65).startswith("400|"),
          "password 65 byte -> 400")
    check(c.ask(f"REGISTER|{user('bien')}|" + "x" * 64).startswith("201|"),
          "password 64 byte -> 201")

    check(c.ask(f"LOGIN|{name}|sai_mat_khau").startswith("402|"), "sai mat khau -> 402")
    check(c.ask(f"LOGIN|{user('khongco')}|matkhau123").startswith("402|"),
          "khong co user -> 402")
    r = c.ask(f"LOGIN|{name}|matkhau123")
    parts = r.split("|")
    check(len(parts) == 3 and parts[0] == "200" and parts[1].isdigit() and parts[2] == name,
          f"dang nhap -> 200|user_id|username (nhan {r})")
    check(c.ask(f"LOGIN|{name}|matkhau123").startswith("411|"), "dang nhap lai -> 411")
    c2 = Client()
    check(c2.ask(f"LOGIN|{name}|matkhau123").startswith("411|"),
          "dang nhap o ket noi khac -> 411")
    c.close()
    c2.close()

    if DB_PATH and os.path.exists(DB_PATH):
        db = sqlite3.connect(DB_PATH)
        row = db.execute("SELECT password_hash, salt FROM users WHERE username = ?",
                         (name,)).fetchone()
        db.close()
        check(row is not None and len(row[0]) == 64 and "matkhau123" not in row[0]
              and len(row[1]) == 32, "CSDL chi luu hash 64 hex va salt 32 hex")


def test_events():
    print("CREATE_EVENT, LIST_EVENTS, LIST_MY_EVENTS, EVENT_DETAIL")
    an = login("an")
    binh = login("binh")

    head, items = an.ask_list("LIST_MY_EVENTS")
    check(head == "200|0" and items == [], "chua co su kien -> 200|0")

    r = an.ask("CREATE_EVENT|Hop lop|2030-12-20 18:00|Quan Hai Xom|Hop lop K66")
    check(r.startswith("201|"), f"tao su kien -> 201 (nhan {r})")
    ev1 = int(r.split("|")[1])
    r = an.ask("CREATE_EVENT|Da bong|2030-12-19 07:00|San Bach Khoa|")
    check(r.startswith("201|"), "mo ta rong hop le -> 201")
    ev2 = int(r.split("|")[1])
    r = an.ask("CREATE_EVENT|Hội thảo|2030-12-21 09:00|Hà Nội|Tiếng Việt có dấu")
    check(r.startswith("201|"), "UTF-8 co dau -> 201")
    ev3 = int(r.split("|")[1])

    bad = [
        ("CREATE_EVENT||2030-12-20 18:00|Ha Noi|", "ten rong"),
        ("CREATE_EVENT|" + "x" * 101 + "|2030-12-20 18:00|Ha Noi|", "ten 101 byte"),
        ("CREATE_EVENT|A|2030-02-30 10:00|Ha Noi|", "ngay khong co that"),
        ("CREATE_EVENT|A|2030-12-20 24:00|Ha Noi|", "gio 24"),
        ("CREATE_EVENT|A|2000-01-01 08:00|Ha Noi|", "thoi diem da qua"),
        ("CREATE_EVENT|A|20/12/2030 18:00|Ha Noi|", "sai dinh dang thoi diem"),
        ("CREATE_EVENT|A|2030-12-20 18:00||", "dia diem rong"),
        ("CREATE_EVENT|A|2030-12-20 18:00|" + "x" * 201 + "|", "dia diem 201 byte"),
        ("CREATE_EVENT|A|2030-12-20 18:00|Ha Noi|" + "x" * 1001, "mo ta 1001 byte"),
        ("CREATE_EVENT|A|2030-12-20 18:00|Ha Noi", "thieu tham so"),
    ]
    for line, what in bad:
        check(an.ask(line).startswith("400|"), f"{what} -> 400")
    check(an.ask("CREATE_EVENT|" + "x" * 100 + "|2030-12-20 18:00|" + "y" * 200 + "|"
                 + "z" * 1000).startswith("201|"), "do dai toi da -> 201")

    head, items = an.ask_list("LIST_EVENTS")
    n = int(head.split("|")[1])
    check(head.startswith("200|") and len(items) == n and all(i.startswith("ITEM|") for i in items),
          "LIST_EVENTS: dung n dong ITEM")
    mine = {int(i.split("|")[1]): i for i in items}
    check(mine.get(ev1) == f"ITEM|{ev1}|Hop lop|2030-12-20 18:00|Quan Hai Xom|{an.name}|1",
          f"LIST_EVENTS: dinh dang ITEM (nhan {mine.get(ev1)})")
    times = [i.split("|")[3] for i in items]
    check(times == sorted(times), "LIST_EVENTS sap xep theo thoi diem")
    order = [int(i.split("|")[1]) for i in items]
    check(order.index(ev2) < order.index(ev1) < order.index(ev3),
          "LIST_EVENTS: su kien som hon dung truoc")

    head, items = an.ask_list("LIST_MY_EVENTS")
    check(head == "200|4" and items[0] == f"ITEM|{ev2}|Da bong|2030-12-19 07:00|San Bach Khoa|OWNER",
          f"LIST_MY_EVENTS: 4 su kien, vai tro OWNER (nhan {head} {items[:1]})")
    head, _ = binh.ask_list("LIST_MY_EVENTS")
    check(head == "200|0", "LIST_MY_EVENTS cua nguoi khac khong thay")

    head, members = binh.ask_list(f"EVENT_DETAIL|{ev1}")
    check(head == f"200|{ev1}|Hop lop|2030-12-20 18:00|Quan Hai Xom|{an.name}|Hop lop K66|1",
          f"EVENT_DETAIL: dong dau (nhan {head})")
    check(members == [f"MEMBER|{an.name}|OWNER"], "EVENT_DETAIL: nguoi tao la OWNER")
    head, _ = an.ask_list(f"EVENT_DETAIL|{ev2}")
    check(head.endswith("|San Bach Khoa|" + an.name + "||1"), "EVENT_DETAIL: mo ta rong")
    check(an.ask("EVENT_DETAIL|abc").startswith("400|"), "EVENT_DETAIL abc -> 400")
    check(an.ask("EVENT_DETAIL|0").startswith("400|"), "EVENT_DETAIL 0 -> 400")
    check(an.ask("EVENT_DETAIL|-3").startswith("400|"), "EVENT_DETAIL -3 -> 400")
    check(an.ask("EVENT_DETAIL|999999999").startswith("404|"), "EVENT_DETAIL khong co -> 404")

    an.close()
    binh.close()
    return ev1


def test_join_requests():
    print("REQUEST_JOIN, LIST_REQUESTS, ACCEPT_REQUEST")
    an = login("chu")
    chi = login("chi")
    dung = login("dung")

    ev = int(an.ask("CREATE_EVENT|Hop lop|2030-12-20 18:00|Quan Hai Xom|").split("|")[1])

    head, _ = an.ask_list("LIST_REQUESTS")
    check(head == "200|0", "chua co yeu cau -> 200|0")

    check(chi.ask("REQUEST_JOIN|abc").startswith("400|"), "REQUEST_JOIN abc -> 400")
    check(chi.ask("REQUEST_JOIN|999999999").startswith("404|"), "REQUEST_JOIN khong co -> 404")
    check(an.ask(f"REQUEST_JOIN|{ev}").startswith("409|"), "chu tu xin vao -> 409")

    r = chi.ask(f"REQUEST_JOIN|{ev}")
    check(r.startswith("201|"), f"gui yeu cau -> 201 (nhan {r})")
    rid = int(r.split("|")[1])
    noti = an.wait_noti()
    check(noti == f"NOTI|NEW_REQUEST|{rid}|{ev}|Hop lop|{chi.name}",
          f"chu nhan NOTI NEW_REQUEST (nhan {noti})")
    check(chi.ask(f"REQUEST_JOIN|{ev}").startswith("409|"), "gui lai khi dang cho -> 409")

    r2 = dung.ask(f"REQUEST_JOIN|{ev}")
    rid2 = int(r2.split("|")[1])
    an.wait_noti()

    head, items = an.ask_list("LIST_REQUESTS")
    check(head == "200|2", f"LIST_REQUESTS: 2 yeu cau (nhan {head})")
    check(len(items) == 2 and items[0].startswith(f"ITEM|{rid}|{ev}|Hop lop|{chi.name}|")
          and len(items[0].split("|")[5]) == 16, "LIST_REQUESTS: dinh dang ITEM")
    head, _ = chi.ask_list("LIST_REQUESTS")
    check(head == "200|0", "LIST_REQUESTS chi thay yeu cau toi su kien minh lam chu")

    check(an.ask("ACCEPT_REQUEST|xyz").startswith("400|"), "ACCEPT_REQUEST xyz -> 400")
    check(an.ask("ACCEPT_REQUEST|999999999").startswith("404|"), "ACCEPT_REQUEST khong co -> 404")
    check(dung.ask(f"ACCEPT_REQUEST|{rid}").startswith("403|"), "nguoi ngoai duyet -> 403")
    check(chi.ask(f"ACCEPT_REQUEST|{rid}").startswith("403|"), "nguoi gui tu duyet -> 403")

    check(an.ask(f"ACCEPT_REQUEST|{rid}") == f"200|{ev}", "chu duyet -> 200|event_id")
    noti = chi.wait_noti()
    check(noti == f"NOTI|REQUEST_ACCEPTED|{rid}|{ev}|Hop lop",
          f"nguoi gui nhan NOTI REQUEST_ACCEPTED (nhan {noti})")
    check(an.ask(f"ACCEPT_REQUEST|{rid}").startswith("410|"), "duyet lai -> 410")
    check(dung.ask(f"ACCEPT_REQUEST|{rid}").startswith("403|"),
          "nguoi ngoai duyet yeu cau da xu ly -> 403 (403 truoc 410)")
    check(chi.ask(f"REQUEST_JOIN|{ev}").startswith("409|"), "da la thanh vien -> 409")

    head, members = chi.ask_list(f"EVENT_DETAIL|{ev}")
    check(head.endswith("|2") and members == [f"MEMBER|{an.name}|OWNER", f"MEMBER|{chi.name}|MEMBER"],
          f"EVENT_DETAIL co thanh vien moi (nhan {members})")
    head, items = chi.ask_list("LIST_MY_EVENTS")
    check(any(i.startswith(f"ITEM|{ev}|") and i.endswith("|MEMBER") for i in items),
          "LIST_MY_EVENTS cua nguoi duoc duyet co vai tro MEMBER")
    head, items = an.ask_list("LIST_REQUESTS")
    check(head == "200|1" and items[0].startswith(f"ITEM|{rid2}|"),
          "yeu cau da duyet khong con trong LIST_REQUESTS")

    # Nguoi offline: khong day duoc nhung lenh van thanh cong
    dung.close()
    check(an.ask(f"ACCEPT_REQUEST|{rid2}") == f"200|{ev}", "duyet nguoi dang offline -> 200")

    an.close()
    chi.close()


def test_messages_have_diacritics():
    print("Thong bao loi la tieng Viet co dau")
    c = login("dau")
    ev = c.ask("CREATE_EVENT|A|2030-12-20 18:00|Ha Noi|").split("|")[1]
    for line in ["SAI_LENH", "|", "EVENT_DETAIL", "x" * 3000, "REGISTER|a|123456", "REGISTER|abc|1",
                 f"REGISTER|{c.name}|123456", f"REGISTER|moi_{TAG}|123456", f"LOGIN|{c.name}|123456",
                 "CREATE_EVENT||2030-12-20 18:00|HN|", "CREATE_EVENT|A|x|HN|", "CREATE_EVENT|A|2000-01-01 08:00|HN|",
                 "CREATE_EVENT|A|2030-12-20 18:00||", "CREATE_EVENT|A|2030-12-20 18:00|HN|" + "x" * 1001,
                 "LIST_EVENTS|x", "LIST_MY_EVENTS|x", "LIST_REQUESTS|x", "LIST_INVITES|x",
                 "EVENT_DETAIL|x", "EVENT_DETAIL|999999", "REQUEST_JOIN|x", "REQUEST_JOIN|999999",
                 f"REQUEST_JOIN|{ev}", "ACCEPT_REQUEST|x", "ACCEPT_REQUEST|999999",
                 "LOGOUT", "LOGIN|a|1", f"LOGIN|{c.name}|saimatkhau", "LIST_EVENTS"]:
        r = c.ask(line)
        check(r is not None and not r.isascii(), f"{line[:40]} -> {r}")
    c.close()


def test_big_list():
    print("Danh sach lon (vuot bo dem 64 KB)")
    c = login("nhieu")
    for i in range(250):
        r = c.ask(f"CREATE_EVENT|{'N' * 95}{i:05d}|2031-01-01 10:00|{'L' * 200}|")
        if not r.startswith("201|"):
            check(False, f"tao su kien thu {i}: {r}")
            break
    head, items = c.ask_list("LIST_MY_EVENTS")
    n = int(head.split("|")[1])
    check(n > 0 and len(items) == n and all(i is not None and i.startswith("ITEM|") for i in items),
          f"LIST_MY_EVENTS: dong dau {n} khop so dong ITEM")
    check(c._read_line(0.3) is None, "khong con dong thua sau danh sach")
    check(c.ask("LIST_REQUESTS") == "200|0", "lenh tiep theo van dung thu tu")
    head, items = c.ask_list("LIST_EVENTS")
    check(len(items) == int(head.split("|")[1]) and c._read_line(0.3) is None,
          "LIST_EVENTS: dong dau khop so dong ITEM")
    c.close()


def main():
    try:
        Client(timeout=1.0).close()
    except OSError:
        print(f"Khong ket noi duoc {HOST}:{PORT}. Chay ./bin/server {PORT} truoc.")
        return 1

    test_register_login()
    test_events()
    test_join_requests()
    test_messages_have_diacritics()
    test_big_list()

    print(f"\nDat {passed}, that bai {failed}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
