# Phần của B — tài khoản, sự kiện, yêu cầu tham gia

B làm tầng CSDL SQLite và cài đặt 9 lệnh:
`REGISTER, LOGIN, CREATE_EVENT, LIST_EVENTS, LIST_MY_EVENTS, EVENT_DETAIL,
REQUEST_JOIN, LIST_REQUESTS, ACCEPT_REQUEST`.

## Build và chạy

Cần thư viện SQLite:

```bash
sudo apt install libsqlite3-dev sqlite3
make && make test                  # server + unit test (protocol, SHA-256)
./bin/server 5500 events.db        # CSDL tự tạo bảng ở lần chạy đầu
```

Kiểm thử qua socket, mỗi lần nên dùng file CSDL mới vì `smoke_test.py` dùng
tên tài khoản cố định:

```bash
rm -f test.db && ./bin/server 5500 test.db &
python3 tests/smoke_test.py 5500           # test của A
python3 tests/test_b.py 5500 test.db       # test của B (98 kiểm tra)
sqlite3 test.db '.schema'                  # soi CSDL
```

`test_b.py` dùng hậu tố ngẫu nhiên cho tên tài khoản nên chạy lại trên cùng
CSDL vẫn được.

## File của B

| File | Nội dung |
| --- | --- |
| `sql/schema.sql` | Schema 5 bảng để cả nhóm duyệt (giống hệt `SCHEMA_SQL` trong `db.c`) |
| `include/db.h` | Chữ ký tầng CSDL dùng chung với C, thêm transaction và hàm của B |
| `src/db/db.c` | Toàn bộ truy vấn SQLite của B |
| `include/sha256.h`, `src/common/sha256.c` | SHA-256 tự cài đặt, không cần OpenSSL |
| `src/handlers/auth.c` | REGISTER, LOGIN |
| `src/handlers/events.c` | CREATE_EVENT, LIST_EVENTS, LIST_MY_EVENTS, EVENT_DETAIL |
| `src/handlers/joins.c` | REQUEST_JOIN, LIST_REQUESTS, ACCEPT_REQUEST |
| `src/handlers/list_out.[ch]` | Dựng phản hồi danh sách `200\|n` + đúng n dòng |
| `tests/test_b.py` | Kiểm thử qua socket |
| `tests/test_sha256.c` | Vector chuẩn NIST cho SHA-256 |

## Thiết kế CSDL

5 bảng trong một file SQLite: `users`, `events`, `event_members`,
`join_requests` (của B) và `invitations` (của C, B đặt sẵn để thống nhất).

- `event_members` có khoá chính `(event_id, user_id)` nên một người không thể
  vào một sự kiện hai lần.
- "Mỗi người chỉ có một yêu cầu/lời mời đang chờ cho một sự kiện" dùng
  **partial unique index**:
  `CREATE UNIQUE INDEX ... ON join_requests(event_id, user_id) WHERE status = 'PENDING'`.
  Lịch sử các yêu cầu đã xử lý vẫn giữ được, còn CSDL tự chặn trùng kể cả khi
  code kiểm tra sót.
- Mốc thời gian lưu dạng `YYYY-MM-DD HH:MM` giờ địa phương, in thẳng ra
  protocol, và so sánh chuỗi chính là so sánh thời gian nên `ORDER BY
  start_time` đúng.
- `PRAGMA foreign_keys = ON` để SQLite kiểm tra khoá ngoại.
- Mọi truy vấn dùng prepared statement và bind tham số, không ghép chuỗi SQL
  từ dữ liệu người dùng (chống SQL injection).

## Mật khẩu

Server tạo salt ngẫu nhiên 16 byte từ `/dev/urandom`, lưu
`password_hash = hex(SHA-256(salt || password))` và `salt = hex(salt)`.
Không lưu mật khẩu rõ. So sánh hash bằng vòng lặp không dừng sớm để không lộ
thông tin qua thời gian phản hồi. LOGIN sai tên hay sai mật khẩu đều trả cùng
`402`.

## Transaction

| Thao tác | Trong một transaction |
| --- | --- |
| CREATE_EVENT | thêm `events` + thêm người tạo vào `event_members` với vai trò OWNER |
| ACCEPT_REQUEST | yêu cầu → ACCEPTED, thêm thành viên, `db_close_pending_invitation()` của C |
| ACCEPT_INVITE (C) | lời mời → ACCEPTED, `db_add_member()`, `db_close_pending_request()` của B |

`db.h` có `db_begin / db_commit / db_rollback` dùng chung. Không lồng
transaction: bên nào mở thì bên đó COMMIT, các hàm `db_*` được gọi bên trong
không tự BEGIN. Thông báo real-time chỉ đẩy **sau** khi COMMIT thành công.

## Thứ tự kiểm tra lỗi

Mỗi handler kiểm tra theo cùng thứ tự để cùng tình huống luôn ra cùng mã:
`400 → 401 (dispatcher) → 404 → 403 → 410 → 409`. Ví dụ người ngoài duyệt một
yêu cầu đã xử lý nhận `403`, không phải `410`.

| Lệnh | Mã lỗi |
| --- | --- |
| REGISTER | 400 sai quy định, 409 trùng username |
| LOGIN | 400 sai định dạng, 402 sai tên/mật khẩu, 411 đã đăng nhập |
| CREATE_EVENT | 400 tên 1–100, địa điểm 1–200, mô tả 0–1000 byte, thời điểm có thật và chưa qua |
| EVENT_DETAIL | 400 id, 404 |
| REQUEST_JOIN | 400, 404, 409 đã là thành viên / đã có yêu cầu chờ / đã có lời mời chờ |
| ACCEPT_REQUEST | 400, 404, 403 không phải chủ, 410 đã xử lý |

## Phân trang danh sách

Bốn lệnh `LIST_EVENTS`, `LIST_MY_EVENTS`, `LIST_REQUESTS`, `LIST_INVITES` trả
tối đa 100 dòng mỗi lần (`PROTO_PAGE_SIZE`). Nhận đủ 100 dòng thì còn có thể có
trang sau, lấy bằng cách gửi kèm ID ở dòng `ITEM` cuối cùng:

```text
LIST_EVENTS          -> 200|100 + 100 dòng, dòng cuối là ITEM|137|...
LIST_EVENTS|137      -> 200|42  + 42 dòng, ít hơn 100 nên đã hết
```

- Dùng ID làm con trỏ thay cho `OFFSET`: có sự kiện mới chen vào giữa hai lần
  gọi thì cũng không trùng hay sót dòng.
- Sự kiện xếp theo `(start_time, event_id)`; yêu cầu và lời mời xếp theo ID.
- Một trang dài nhất khoảng 40 KB nên luôn nằm gọn trong bộ đệm 64 KB.
- `LIST_EVENTS` chỉ trả sự kiện từ 00:00 hôm nay. Sự kiện đã qua vẫn còn trong
  `LIST_MY_EVENTS` và `EVENT_DETAIL`.

`list_out.c` ghi các dòng phần tử trước rồi mới ghi dòng đầu với số dòng
**thực tế**, nên dòng đầu luôn khớp. `EVENT_DETAIL` chưa phân trang: danh sách
thành viên vượt 64 KB (hơn 1000 người) sẽ bị cắt bớt.

## Hàm dùng chung với C

| Hàm | Trả về |
| --- | --- |
| `db_get_user_id(username)` | user_id; -1 không có; -2 lỗi CSDL |
| `db_get_event(id, &ev)` | 0 có; -1 không có; -2 lỗi CSDL |
| `db_is_member(event, user)` | 1 / 0; -1 lỗi |
| `db_add_member(event, user, role)` | 0 ok; 1 đã là thành viên; -1 lỗi |
| `db_close_pending_request(event, user)` | số yêu cầu đã đóng; -1 lỗi |
| `db_handle()` | kết nối `sqlite3 *` để C truy vấn bảng `invitations` |

Ngược lại, B gọi `db_has_pending_invite` và `db_close_pending_invitation` của C
trong `src/db/invitations.c`.

## Kết quả kiểm thử

- `make test`: protocol 51/51, SHA-256 4/4.
- `smoke_test.py` của A: 30/30 trên CSDL thật.
- `test_b.py`: 98/98, gồm mọi mã lỗi ở trên, thông báo lỗi có dấu, NOTI `NEW_REQUEST` và
  `REQUEST_ACCEPTED`, danh sách vượt 64 KB.
- Khởi động lại server vẫn đăng nhập được và thấy dữ liệu cũ.
- Build với `-fsanitize=address,undefined` chạy cả hai bộ test: 0 lỗi, 0 rò rỉ.
