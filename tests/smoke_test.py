#!/usr/bin/env python3
"""
smoke_test.py - Kiem tra phan cua A qua socket that.

Chay:
    make
    ./bin/server 5500 &
    python3 tests/smoke_test.py            # mac dinh cong 5500
    python3 tests/smoke_test.py 5600

Kiem tra: tach truong, dinh goi, tach goi, dong qua dai, 400, 401, 411,
nhieu client dong thoi va duong day thong bao NOTI.
"""
import socket
import sys
import threading
import time

HOST = "127.0.0.1"
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 5500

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
    """Mot ket noi toi server, doc theo dong."""

    def __init__(self, timeout=3.0):
        self.sock = socket.create_connection((HOST, PORT), timeout=timeout)
        self.sock.settimeout(timeout)
        self.buf = b""

    def send_raw(self, data: bytes):
        self.sock.sendall(data)

    def send(self, line: str):
        self.sock.sendall((line + "\n").encode())

    def recv_line(self, timeout=3.0):
        self.sock.settimeout(timeout)
        while b"\n" not in self.buf:
            try:
                chunk = self.sock.recv(4096)
            except socket.timeout:
                return None
            if not chunk:
                return None
            self.buf += chunk
        line, self.buf = self.buf.split(b"\n", 1)
        return line.decode(errors="replace")

    def ask(self, line: str):
        self.send(line)
        return self.recv_line()

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


def test_errors():
    print("Loi cu phap va quyen")
    c = Client()
    check(c.ask("KHONG_CO_LENH_NAY").startswith("400"), "lenh la -> 400")
    check(c.ask("LOGIN|chi_mot_tham_so").startswith("400"), "thieu tham so -> 400")
    check(c.ask("LOGIN|a|b|c").startswith("400"), "thua tham so -> 400")
    check(c.ask("LIST_EVENTS").startswith("401"), "chua dang nhap -> 401")
    check(c.ask("LOGOUT").startswith("401"), "LOGOUT khi chua dang nhap -> 401")
    check(c.ask("REGISTER|ab|123456").startswith("400"), "username ngan -> 400")
    check(c.ask("REGISTER|hople|123").startswith("400"), "password ngan -> 400")
    c.close()


def test_framing():
    print("Dinh goi va tach goi")

    # Dinh goi: hai lenh trong mot lan gui
    c = Client()
    c.send_raw(b"REGISTER|dinhgoi|123456\nLIST_EVENTS\n")
    r1 = c.recv_line()
    r2 = c.recv_line()
    check(r1 is not None and r1.startswith("201"), "dinh goi: phan hoi 1")
    check(r2 is not None and r2.startswith("401"), "dinh goi: phan hoi 2")
    c.close()

    # Tach goi: mot lenh gui lam ba manh
    c = Client()
    c.send_raw(b"REGIS")
    time.sleep(0.05)
    c.send_raw(b"TER|tachgoi|12")
    time.sleep(0.05)
    check(c.recv_line(timeout=0.3) is None, "tach goi: chua tra loi khi chua du")
    c.send_raw(b"3456\n")
    check(c.recv_line().startswith("201"), "tach goi: ghep lai va xu ly dung")
    c.close()

    # Dong qua dai bi bo, lenh ngay sau do van chay
    c = Client()
    c.send_raw(b"X" * 5000 + b"\nREGISTER|quadai|123456\n")
    r1 = c.recv_line()
    r2 = c.recv_line()
    check(r1 is not None and r1.startswith("400"), "dong qua dai -> 400")
    check(r2 is not None and r2.startswith("201"), "lenh sau dong qua dai van chay")
    c.close()

    # Chap nhan CRLF de test tay bang nc hoac telnet
    c = Client()
    c.send_raw(b"REGISTER|dungcrlf|123456\r\n")
    check(c.recv_line().startswith("201"), "chap nhan CRLF")
    c.close()


def test_session():
    print("Phien dang nhap")
    c = Client()
    c.ask("REGISTER|phien|123456")
    r = c.ask("LOGIN|phien|123456")
    check(r.startswith("200|"), "dang nhap thanh cong")
    check(len(r.split("|")) == 3 and r.split("|")[2] == "phien",
          "LOGIN tra user_id va username")
    user_id = r.split("|")[1]

    check(c.ask("LOGIN|phien|123456").startswith("411"), "dang nhap lai -> 411")
    check(c.ask("LOGIN|phien|sai_mat_khau").startswith("411"), "da dang nhap -> 411")

    # Tai khoan dang online o ket noi khac
    c2 = Client()
    check(c2.ask("LOGIN|phien|123456").startswith("411"),
          "dang nhap o ket noi thu hai -> 411")

    check(c.ask("LOGOUT").startswith("200"), "dang xuat")
    check(c.ask("LIST_EVENTS").startswith("401"), "sau dang xuat -> 401")
    check(c2.ask("LOGIN|phien|123456").startswith("200"),
          "dang nhap duoc sau khi ket noi kia dang xuat")
    c.close()
    c2.close()

    # Ngat ket noi dot ngot cung phai giai phong phien
    c3 = Client()
    c3.ask("REGISTER|dotngot|123456")
    check(c3.ask("LOGIN|dotngot|123456").startswith("200"), "dang nhap dotngot")
    c3.sock.close()
    time.sleep(0.2)
    c4 = Client()
    check(c4.ask("LOGIN|dotngot|123456").startswith("200"),
          "ngat ket noi dot ngot giai phong phien")
    c4.close()
    return user_id


def test_notification():
    print("Thong bao real-time")

    an = Client()
    an.ask("REGISTER|nguyenan|123456")
    an.ask("LOGIN|nguyenan|123456")

    binh = Client()
    binh.ask("REGISTER|binh|123456")
    binh.ask("LOGIN|binh|123456")

    # An moi Binh, Binh dang online nen phai nhan NOTI ngay
    created = an.ask("CREATE_EVENT|Hop lop|2026-12-20 18:00|Ha Noi|")
    check(created.startswith("201|"), "tao su kien cho test loi moi")
    event_id = created.split("|")[1]
    r = an.ask(f"INVITE|{event_id}|binh")
    check(r.startswith("201"), "INVITE tra 201")

    noti = binh.recv_line(timeout=2.0)
    check(noti is not None and noti.startswith("NOTI|NEW_INVITE|"),
          f"Binh nhan NOTI (nhan duoc: {noti})")

    # Nguoi offline thi khong day, va khong lam server loi
    check(an.ask(f"INVITE|{event_id}|dotngot").startswith("201"),
          "moi nguoi offline van tra 201")
    check(an.ask(f"INVITE|{event_id}|khong_ton_tai").startswith("404"),
          "moi nguoi khong ton tai -> 404")

    an.close()
    binh.close()


def test_concurrent(n=60):
    print(f"{n} client dong thoi")
    results = []
    lock = threading.Lock()

    def worker(i):
        try:
            c = Client(timeout=10.0)
            ok = c.ask(f"REGISTER|user{i:03d}|123456") is not None
            for _ in range(5):
                if not c.ask("LIST_EVENTS").startswith("401"):
                    ok = False
            c.close()
        except Exception as e:  # noqa: BLE001
            ok = False
            with lock:
                results.append(f"loi: {e}")
                return
        with lock:
            results.append(ok)

    threads = [threading.Thread(target=worker, args=(i,)) for i in range(n)]
    t0 = time.time()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    dt = time.time() - t0

    ok_count = sum(1 for r in results if r is True)
    check(ok_count == n, f"{ok_count}/{n} client chay tron ven")
    print(f"  {n} client x 6 lenh trong {dt:.2f}s")


def main():
    try:
        Client(timeout=1.0).close()
    except OSError:
        print(f"Khong ket noi duoc {HOST}:{PORT}. Chay ./bin/server {PORT} truoc.")
        return 1

    test_errors()
    test_framing()
    test_session()
    test_notification()
    test_concurrent()

    print(f"\nDat {passed}, that bai {failed}")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
