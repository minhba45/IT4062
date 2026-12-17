# Phần C — lời mời và client

Đã thực hiện theo [đặc tả chung](https://docs.google.com/document/d/1VZgIPV5GcBiVHDhQ1PAnRpa9TpWjUD9ACiubVyO0PMA/edit): lưu lời mời bằng SQLite, gửi/xem/chấp nhận/từ chối lời mời, client CLI cho toàn bộ 15 lệnh, nhận NOTI tức thời, mock server và kiểm thử tích hợp.

## Build và chạy

Yêu cầu Linux (hoặc Ubuntu trong WSL), C compiler, Make, SQLite development headers/library và Python 3.9 trở lên cho script test/mock. Không cần cài package Python ngoài thư viện chuẩn.

```bash
sudo apt install build-essential libsqlite3-dev python3
make
./bin/server 5500 events.db
./bin/client 127.0.0.1 5500       # mở ở terminal khác
```

`make` tạo cả server và client. Client mặc định kết nối `127.0.0.1:5500`, hỗ trợ hostname/IPv4/IPv6 và đổi cổng bằng tham số. Có thể dùng `./bin/client --help` khi chưa chạy server.

Client nhận lệnh trực tiếp theo protocol, ví dụ:

```text
REGISTER|demo_binh|123456
LOGIN|demo_binh|123456
LIST_INVITES
ACCEPT_INVITE|21
LIST_MY_EVENTS
LOGOUT
QUIT
```

Thay `21` bằng ID thật trong `LIST_INVITES`. `HELP` và `QUIT` là lệnh cục bộ, không gửi server. Client in mã phản hồi/dữ liệu nguyên dạng; NOTI có tiền tố `[Thông báo]`. Không có prompt trong chế độ pipe nên có thể chạy:

```bash
printf 'LOGIN|demo_binh|123456\nLIST_INVITES\nQUIT\n' | ./bin/client
```

Mỗi lệnh phải kết thúc bằng LF. Client kiểm tra số tham số, username, password, ID, ngày giờ và độ dài theo byte trước khi gửi. Mô tả rỗng được giữ nguyên (`CREATE_EVENT|Tên|2030-12-20 18:00|Hà Nội|`). Username phải dài 3–32 ký tự; các tên 2 ký tự trong ví dụ minh hoạ của đặc tả không hợp lệ theo chính ràng buộc username.

## Mã nguồn

| File | Trách nhiệm |
| --- | --- |
| `src/db/invitations.c` | Tạo/chấp nhận lời mời trong transaction, truy vấn inbox, hai hàm dùng chung với B |
| `src/handlers/invites.c` | Bốn handler, trả mã lỗi tiếng Việt, push sau COMMIT |
| `include/invitations.h` | Kiểu lời mời và giao diện CSDL nội bộ của C |
| `src/client/main.c` | TCP nonblocking, poll stdin/socket, send từng phần, đọc phản hồi nhiều dòng và NOTI |
| `src/client/commands.c` | Trợ giúp và kiểm tra đủ 15 lệnh |
| `tests/mock_server.py` | Mock độc lập, fixture cho cả 15 lệnh, tuỳ chọn chia gói và NOTI định kỳ |
| `tests/test_c.py` | Test lời mời trên server/SQLite thật và demo ba CLI thật |
| `tests/test_limits.py` | Giữ kết nối, phân trang, từ chối lời mời và giới hạn kết nối trên server thật |
| `tests/test_client.py` | Test CLI với mock và các trường hợp framing bất lợi |
| `tests/test_integration.py` | Chạy lại kiểm thử A/B trên server và CSDL tạm riêng |

Hai stub C (`handlers_c_stub.c`, `db_invites_stub.c`) đã được thay bằng cài đặt thật. Các bảng của B và cơ chế session/push của A được dùng chung.

## CSDL và giao diện với B

Schema `invitations` nằm trong `sql/schema.sql`, được server khởi tạo bằng bản nhúng tương ứng trong `src/db/db.c`. Các cột: `invite_id`, `event_id`, `inviter_id`, `invitee_id`, `status`, `created_at`, `responded_at`.

- Khóa ngoại trỏ tới `events(event_id)` và `users(user_id)`.
- CHECK giới hạn trạng thái `PENDING`, `ACCEPTED`, `DECLINED`, `CANCELLED`.
- Unique index có điều kiện chỉ cho một lời mời PENDING trên mỗi cặp sự kiện/người nhận; vẫn lưu lịch sử các lời mời đã xử lý.
- Index inbox phục vụ tìm lời mời theo người nhận, trạng thái và thứ tự ID.
- Thời điểm dùng giờ địa phương theo cấu hình máy chạy server.

`db_handle()` của B cung cấp cùng kết nối SQLite cho C. C dùng `db_begin`, `db_commit`, `db_rollback` của B; không mở kết nối riêng. Các helper `db_add_member`, `db_close_pending_request`, `db_close_pending_invitation` không tự mở/commit transaction.

| Hàm | Bên cài đặt | Quy ước |
| --- | --- | --- |
| `db_get_user_id`, `db_get_event` | B | `-1` không tồn tại; `-2` lỗi CSDL |
| `db_is_member` | B | `1` có, `0` không, số âm lỗi |
| `db_add_member` | B | `0` thêm thành công; `1` đã có; số âm lỗi |
| `db_close_pending_request` | B | Đóng yêu cầu chờ trong transaction của bên gọi |
| `db_has_pending_invite` | C | `1` có, `0` không, `-1` lỗi |
| `db_close_pending_invitation` | C | Đặt PENDING thành CANCELLED, ghi responded_at; `0` thành công, `-1` lỗi |

INVITE kiểm tra đối tượng tồn tại trước quyền, rồi thành viên/lời mời trùng. Thành viên cũng được mời người khác. Một yêu cầu tham gia đang chờ không cản việc gửi lời mời.

ACCEPT_INVITE kiểm tra người nhận trước trạng thái. Cùng transaction: lời mời → ACCEPTED, thêm MEMBER, đóng yêu cầu tham gia chờ và mọi lời mời khác còn chờ của cùng người/sự kiện. Chỉ sau COMMIT thành công mới gọi `push_to_userf` gửi INVITE_ACCEPTED. B gọi helper C trong ACCEPT_REQUEST để xử lý hướng ngược lại. BEGIN IMMEDIATE và unique index bảo vệ khi các thao tác đến đồng thời.

DECLINE_INVITE|invite_id kiểm tra giống ACCEPT_INVITE (400, 401, 404, 403, 410), chuyển lời mời sang DECLINED và trả `200|event_id`. Người mời không nhận NOTI, và có thể mời lại.

LIST_INVITES chỉ trả PENDING của người đang đăng nhập, mỗi lần tối đa 100 dòng. Trang sau lấy bằng `LIST_INVITES|invite_id cuối trang trước` (xem mục phân trang trong PHAN_B.md). Client CLI in sẵn dòng `[Còn tiếp] …` khi nhận đủ một trang; client Qt tự tải hết các trang.

## Client và mock

Khi người dùng không gõ gì, client tự gửi `PING` mỗi 60 giây và không in phản hồi.

Client chỉ cho một lệnh đang chờ phản hồi. `poll` luôn theo dõi socket, đồng thời đọc stdin khi có thể gửi lệnh tiếp theo. Đọc stdin từng byte tránh mắc kẹt trong `getline` khi người dùng mới gõ nửa dòng. Socket nonblocking có trạng thái offset để hoàn tất send; timeout phản hồi 30 giây, timeout kết nối 5 giây cho mỗi địa chỉ được thử.

Client đọc header danh sách rồi đúng số ITEM; EVENT_DETAIL đọc số MEMBER ở cuối header. NOTI được in ngay và không làm thay đổi số dòng đang chờ, kể cả khi xuất hiện giữa các dòng phản hồi. Bộ đệm dòng dùng chung xử lý TCP dính/tách gói. Dòng quá dài, byte NUL, phản hồi sai cấu trúc hoặc ngắt kết nối khi còn thiếu dữ liệu dẫn tới thông báo lỗi và thoát với mã khác 0.

```bash
python3 tests/mock_server.py --port 5600 --fragment --notify
./bin/client localhost 5600
```

Mock dùng sự kiện 3, yêu cầu 12 và lời mời 21 cố định. `--fragment` gửi mỗi đoạn 3 byte để kiểm tra UTF-8 và TCP framing; `--notify` phát thông báo mỗi 0,5 giây ngay cả khi không có lệnh. Đây là fixture phát triển client, không có persistence hay đầy đủ nghiệp vụ như server thật. Sau mock cần chạy tích hợp với server C.

## Kiểm thử đã chạy

```bash
make test
make test-c
make test-limits
make test-integration
```

Kết quả trên Ubuntu/WSL ngày 17/12/2026:

| Bộ kiểm thử | Kết quả |
| --- | --- |
| Protocol | 51 kiểm tra đạt |
| SHA-256 của B | 4 kiểm tra đạt |
| Lời mời + tích hợp C | 9 test đạt |
| Giữ kết nối, phân trang, từ chối, giới hạn kết nối | 14 test đạt |
| Client + mock/framing | 5 test đạt |
| Smoke A | 30 kiểm tra đạt, gồm 60 client đồng thời |
| Chức năng B | 98 kiểm tra đạt |

Phần C kiểm tra mã 400/401/403/404/409/410/500, phân quyền trước trạng thái, người nhận offline và khởi động lại server, thành viên gửi lời mời, hai người mời đồng thời, hai đường chấp nhận đồng thời, đóng chéo invitation/request, rollback khi helper lỗi và khi COMMIT lỗi, không push trước COMMIT, đủ 15 lệnh client, NOTI lúc stdin chưa có LF và lúc chờ danh sách, UTF-8 bị chia byte, kết nối đứt và phản hồi hỏng.

Một sửa nhỏ trong thư viện chung: dòng dài 2049 byte gồm LF trước đây có thể lọt qua nếu đến nguyên dòng. Nay bị từ chối; đã thêm kiểm tra biên 2048/2049 và đọc tiếp dòng sau. Smoke A được cập nhật tạo sự kiện thật thay vì dùng `event_id=3` giả của stub.

Máy kiểm thử thiếu gói development SQLite; đã tải và giải nén gói vào `/tmp/it4062-sqlite-dev` trong WSL, dùng header ở đó và thư viện runtime có sẵn để build. Không thay cấu hình hệ thống. Sau khi cài `libsqlite3-dev` bình thường, dùng nguyên các lệnh Makefile trên.

## Kịch bản demo thủ công với ba terminal client

Chạy server, rồi mở 3 terminal và chạy `./bin/client` trong mỗi terminal. Đăng ký một lần; khi dùng lại CSDL thì bỏ REGISTER và LOGIN bằng tài khoản đã có.

1. An: `REGISTER|demo_an|123456`, `LOGIN|demo_an|123456`.
2. Bình: `REGISTER|demo_binh|123456`, `LOGIN|demo_binh|123456`.
3. Chi: `REGISTER|demo_chi|123456`, `LOGIN|demo_chi|123456`.
4. An: `CREATE_EVENT|Họp lớp|2030-12-20 18:00|Hà Nội|Họp lớp K66` (thời điểm phải ở tương lai). Ghi lại event_id E.
5. An: `INVITE|E|demo_binh` (thay E bằng số thật). Bình thấy NEW_INVITE ngay dù chưa gõ Enter.
6. Bình: `LIST_INVITES`, lấy invite_id I; `ACCEPT_INVITE|I`. An thấy INVITE_ACCEPTED.
7. Chi: `REQUEST_JOIN|E`. An thấy NEW_REQUEST, lấy request_id R qua `LIST_REQUESTS`.
8. An: `ACCEPT_REQUEST|R`. Chi thấy REQUEST_ACCEPTED.
9. Mỗi client: `EVENT_DETAIL|E`, xem đủ 3 thành viên; Bình và Chi dùng `LIST_MY_EVENTS` thấy MEMBER.
10. Thử Bình chấp nhận I lần nữa để thấy 410. Dùng `LOGOUT` rồi `QUIT` để kết thúc.

Test `test_three_real_cli_clients_demo` tự động chạy luồng tương đương bằng ba tiến trình `bin/client` và server thật, xác nhận đủ bốn loại NOTI và ba thành viên trong SQLite.
