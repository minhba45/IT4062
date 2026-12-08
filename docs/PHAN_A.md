# Phần của A — mạng và hạ tầng

Phần này đã xong và chạy được. B và C cắm handler vào là có ứng dụng hoàn chỉnh.

## Build và chạy

```bash
make            # biên dịch ra bin/server
make test       # unit test thư viện protocol (48 test)
make run        # chạy server cổng 5500
make debug      # chạy với log mức DEBUG
./bin/server 5600 duongdan.db      # đổi cổng và file CSDL
```

Kiểm thử qua socket thật, cần server đang chạy:

```bash
./bin/server 5500 &
python3 tests/smoke_test.py 5500
```

Script kiểm tra dính gói, tách gói, dòng quá dài, 400, 401, 411, ngắt kết
nối đột ngột, thông báo NOTI và 60 client đồng thời.

Lưu ý: stub lưu tài khoản trong RAM nên chạy smoke test lần hai trên cùng
tiến trình server sẽ báo lỗi trùng username. Khởi động lại server trước mỗi
lần chạy.

## File của A

| File | Nội dung |
| --- | --- |
| `include/protocol.h` | Giới hạn, mã phản hồi, `Session`, `Request`, `Handler`, `Command`, `LineBuffer` |
| `include/session.h` | `session_login`, `session_logout`, `push_to_user` |
| `include/server.h` | `Client`, `OutBuf`, `client_queue`, `client_close` |
| `include/handlers.h` | Chữ ký handler của B và C, `dispatch` |
| `include/db.h` | Chữ ký tầng CSDL (B và C cài đặt) |
| `include/log.h` | `log_info`, `log_warn`, `log_error`, `log_debug` |
| `src/common/protocol.c` | Bộ đệm dòng, tách trường, dựng phản hồi, kiểm tra dữ liệu |
| `src/common/log.c` | Ghi log kèm mốc thời gian |
| `src/server/server.c` | epoll, accept, đọc ghi không chặn, hàng đợi gửi, timeout |
| `src/server/session.c` | Bảng phiên, `push_to_user` |
| `src/server/dispatch.c` | Bảng lệnh, định tuyến, `LOGOUT` |
| `src/server/main.c` | Tham số dòng lệnh, mở CSDL, chạy server |
| `tests/test_protocol.c` | Unit test |
| `tests/smoke_test.py` | Kiểm thử qua socket |

## Kỹ thuật lập trình mạng dùng ở đây

Đây là phần nên nhấn mạnh khi demo và viết báo cáo.

- **Multiplexing bằng epoll.** Một luồng phục vụ mọi client. `epoll_wait`
  có timeout 1 giây để quét kết nối im lặng quá lâu.
- **Socket không chặn.** Cả socket lắng nghe lẫn socket client đều đặt
  `O_NONBLOCK`. Một client chậm không làm nghẽn server.
- **Xử lý dính gói và tách gói TCP.** Mỗi kết nối có `LineBuffer` riêng.
  Một lần `recv()` có thể chứa nhiều lệnh, nửa lệnh, hoặc cả hai. Code nạp
  và lấy xen kẽ nhau (`lb_feed` rồi `drain_lines`) nên luôn tiến triển kể
  cả khi bộ đệm đầy.
- **Hàng đợi gửi riêng cho mỗi client.** Khi `send()` trả `EAGAIN`, phần
  còn lại nằm trong `OutBuf` và server bật `EPOLLOUT` để gửi tiếp. Hàng đợi
  vượt 1 MB thì đóng kết nối, tránh một client không chịu đọc làm cạn bộ nhớ.
- **Dọn tài nguyên.** `SIGPIPE` bị bỏ qua, `SIGINT` và `SIGTERM` làm server
  tắt gọn. Ngắt kết nối đột ngột tự giải phóng phiên.

Kết quả đo trên máy test: 400 client đồng thời, 8000 lệnh, 0,10 giây.
Valgrind báo 0 lỗi và 0 byte rò rỉ.

## B và C cần làm gì

### 1. Xóa các file stub

```
src/db/db_stub.c                     B xóa, thay bằng src/db/db.c
src/handlers/handlers_b_stub.c       B xóa, tách thành auth.c, events.c, joins.c
src/handlers/handlers_c_stub.c       C xóa, thay bằng invites.c
```

Makefile dùng wildcard nên thêm hay bớt file `.c` không phải sửa Makefile.
Khi B thêm SQLite thì bỏ dấu `#` ở dòng `LDLIBS += -lsqlite3`.

### 2. Viết handler theo đúng chữ ký

```c
int handle_create_event(Session *s, const Request *req, char *out, size_t cap);
```

Dispatcher đã kiểm tra giúp trước khi gọi:

- tên lệnh tồn tại
- `req->argc` đúng bằng số tham số khai báo trong bảng lệnh
- đã đăng nhập, nếu lệnh yêu cầu (`s->user_id >= 0`)

Handler lo phần còn lại: 400 (dữ liệu), 404, 403, 410, 409, 500.

Dựng phản hồi bằng `proto_appendf`, nó tự cắt khi vượt bộ đệm:

```c
int n = 0;
n = proto_appendf(out, cap, n, "%d|%d\n", RES_OK, count);
for (int i = 0; i < count; i++)
    n = proto_appendf(out, cap, n, "ITEM|%d|%s\n", ev[i].id, ev[i].name);
return n;
```

Một dòng lỗi thì gọn hơn: `return proto_error(out, cap, RES_NOT_FOUND, "Khong co su kien");`

### 3. Dùng sẵn các hàm kiểm tra dữ liệu

`proto_valid_username`, `proto_valid_password`, `proto_valid_datetime`,
`proto_parse_id`, `proto_field_ok`. Không cần viết lại.

### 4. Gọi `session_login` trong `handle_login`

```c
int user_id = db_check_password(username, password);   /* B viết */
if (user_id < 0)
    return proto_error(out, cap, RES_BAD_CREDS, "Sai ten dang nhap hoac mat khau");
if (session_login(s, user_id, username) < 0)
    return proto_error(out, cap, RES_ALREADY_LOGIN, "Tai khoan dang dang nhap o noi khac");
return proto_appendf(out, cap, 0, "%d|%d|%s\n", RES_OK, user_id, username);
```

### 5. Đẩy thông báo sau khi COMMIT

```c
/* COMMIT xong rồi mới gọi, không gọi trong transaction */
push_to_userf(invitee_id, "NOTI|NEW_INVITE|%d|%d|%s|%s",
              invite_id, event_id, event_name, s->username);
```

`push_to_user` tự thêm `\n`. Trả 1 nếu đã đẩy, 0 nếu người nhận offline
(không phải lỗi), -1 nếu hàng đợi hỏng.

### 6. Hàm dùng chung giữa B và C

| Hàm | Ai viết | Ai gọi |
| --- | --- | --- |
| `db_get_user_id` | B | C |
| `db_get_event` | B | C |
| `db_is_member` | B | C |
| `db_add_member` | B | C |
| `db_close_pending_request` | B | C |
| `db_has_pending_invite` | C | B |
| `db_close_pending_invitation` | C | B |

Quy ước: số âm là lỗi CSDL, handler trả 500.

B nên làm `db_is_member` và `db_add_member` trong tuần 1 để C không phải chờ.

### 7. C viết client

Client dùng lại `src/common/protocol.c` (cùng `LineBuffer` và `proto_parse`),
nên không phải viết lại phần tách dòng. Bỏ dấu `#` ở phần `client` trong
Makefile khi bắt đầu.

Điểm quan trọng: dùng `select` hoặc `poll` trên cả `stdin` và socket. Dòng
nào bắt đầu bằng `NOTI` thì in ngay rồi đọc tiếp, vì thông báo có thể đến
cả khi đang chờ phản hồi của một lệnh.

## Thêm lệnh mới

Khai báo handler trong `include/handlers.h`, thêm một dòng vào `g_commands`
trong `src/server/dispatch.c`. Không sửa gì khác.

```c
{ "DECLINE_INVITE", handle_decline_invite, 1, 1 },
```
