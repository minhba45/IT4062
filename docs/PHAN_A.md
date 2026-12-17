# Phần của A — mạng và hạ tầng

Phần này là nền cho handler của B và C: nhận kết nối, tách dòng, định tuyến lệnh,
quản lý phiên và đẩy thông báo.

## Build và chạy

```bash
make            # biên dịch ra bin/server và bin/client
make test       # unit test protocol (51) và SHA-256 (4)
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

Lưu ý: script dùng tên tài khoản cố định nên chạy lần hai trên cùng file CSDL
sẽ báo lỗi trùng username. Dùng file CSDL mới cho mỗi lần chạy, hoặc chạy
`make test-integration` để script tự mở server với CSDL tạm.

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
| `src/server/dispatch.c` | Bảng lệnh, định tuyến, `LOGOUT`, `PING` |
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
- **Giữ kết nối (keep-alive).** Server đóng kết nối im lặng quá 600 giây.
  Client tự gửi `PING` mỗi 60 giây khi rảnh, server trả `200|PONG`, nên người
  chỉ ngồi chờ thông báo không bị ngắt. Trước khi đóng, server gửi
  `NOTI|IDLE_TIMEOUT|<lý do>`. Đổi hai mốc này bằng biến môi trường
  `IDLE_TIMEOUT_SEC` (server) và `PING_INTERVAL_SEC` (client, 0 là tắt).
- **Giới hạn file descriptor.** Lúc khởi động server nâng `RLIMIT_NOFILE` và
  luôn chừa lại 32 fd. Kết nối vượt mức nhận `500|Server qua tai` rồi bị đóng.
  Nếu để client dùng hết fd thì `accept()` trả `EMFILE`, epoll báo liên tục và
  CPU lên 100%.
- **Dọn tài nguyên.** `SIGPIPE` bị bỏ qua, `SIGINT` và `SIGTERM` làm server
  tắt gọn. Ngắt kết nối đột ngột tự giải phóng phiên.

Kết quả đo trên máy test: 400 client đồng thời, 8000 lệnh, 0,10 giây.
Valgrind báo 0 lỗi và 0 byte rò rỉ.

## Cách viết handler

Makefile dùng wildcard nên thêm hay bớt file `.c` không phải sửa Makefile.

### 1. Đúng chữ ký

```c
int handle_create_event(Session *s, const Request *req, char *out, size_t cap);
```

Dispatcher đã kiểm tra giúp trước khi gọi:

- tên lệnh tồn tại
- `req->argc` đúng bằng số tham số khai báo trong bảng lệnh (cộng tối đa
  `optional` tham số tùy chọn)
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

Một dòng lỗi thì gọn hơn: `return proto_error(out, cap, RES_NOT_FOUND, "Không có sự kiện này");`

### 2. Dùng sẵn các hàm kiểm tra dữ liệu

`proto_valid_username`, `proto_valid_password`, `proto_valid_datetime`,
`proto_parse_id`, `proto_field_ok`. Không cần viết lại.

### 3. Gọi `session_login` trong `handle_login`

```c
/* đã kiểm tra mật khẩu và có user_id, xem src/handlers/auth.c */
if (session_login(s, user_id, username) < 0)
    return proto_error(out, cap, RES_ALREADY_LOGIN, "Tài khoản đang đăng nhập ở nơi khác");
return proto_appendf(out, cap, 0, "%d|%d|%s\n", RES_OK, user_id, username);
```

### 4. Đẩy thông báo sau khi COMMIT

```c
/* COMMIT xong rồi mới gọi, không gọi trong transaction */
push_to_userf(invitee_id, "NOTI|NEW_INVITE|%d|%d|%s|%s",
              invite_id, event_id, event_name, s->username);
```

`push_to_user` tự thêm `\n`. Trả 1 nếu đã đẩy, 0 nếu người nhận offline
(không phải lỗi), -1 nếu hàng đợi hỏng.

### 5. Hàm dùng chung giữa B và C

| Hàm | Bên cài đặt | Bên gọi |
| --- | --- | --- |
| `db_get_user_id` | B | C |
| `db_get_event` | B | C |
| `db_is_member` | B | C |
| `db_add_member` | B | C |
| `db_close_pending_request` | B | C |
| `db_has_pending_invite` | C | B |
| `db_close_pending_invitation` | C | B |

Quy ước: số âm là lỗi CSDL, handler trả 500.

### 6. Client

Cả client CLI và client Qt dùng lại `src/common/protocol.c` (cùng `LineBuffer`
và `proto_parse`). Dòng bắt đầu bằng `NOTI` được xử lý ngay rồi đọc tiếp, vì
thông báo có thể đến cả khi đang chờ phản hồi của một lệnh.

## Thêm lệnh mới

Khai báo handler trong `include/handlers.h`, thêm một dòng vào `g_commands`
trong `src/server/dispatch.c`, và một dòng vào bảng `commands` trong
`src/client/commands.c` để client chấp nhận lệnh.

```c
{ "DECLINE_INVITE", handle_decline_invite, 1, 1, 0 },
```
