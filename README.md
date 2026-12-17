# IT4062

Ứng dụng quản lý sự kiện TCP trên Linux, server C + SQLite và client CLI C.

```bash
sudo apt install build-essential libsqlite3-dev python3
make
./bin/server 5500 events.db
# Terminal khác:
./bin/client 127.0.0.1 5500
```

Client giao diện Qt (socket POSIX tự viết, Qt chỉ dùng cho giao diện):

```bash
sudo apt install qt6-base-dev cmake
make gui
./bin/client_gui [host=127.0.0.1] [port=5500]
```

Nhập `HELP` trong client để xem đủ 15 lệnh, `QUIT` để thoát. Trên Windows,
chạy các lệnh build và chương trình trong Ubuntu/WSL (server dùng epoll).

```bash
make test                 # protocol + SHA-256
make test-c               # lời mời + client + demo 3 client thật
make test-limits          # giữ kết nối, phân trang, từ chối lời mời, giới hạn kết nối
make test-integration     # kiểm thử socket A/B, tự mở server với CSDL tạm
python3 tests/mock_server.py --port 5600 --fragment --notify
./bin/client localhost 5600
```

- [Phần A: mạng và hạ tầng](docs/PHAN_A.md)
- [Phần B: tài khoản, sự kiện và yêu cầu](docs/PHAN_B.md)
- [Phần C: cách dùng, tích hợp, kiểm thử và demo](docs/PHAN_C.md)
- [Nội dung báo cáo và thuyết trình phần C](docs/BAO_CAO_PHAN_C.md)
