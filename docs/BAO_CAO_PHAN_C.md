# Nội dung báo cáo — phần C

## Phạm vi thực hiện

Thành viên C phụ trách hệ thống lời mời và chương trình client. Phía server cung cấp bốn lệnh INVITE, LIST_INVITES, ACCEPT_INVITE và DECLINE_INVITE. Phía client cung cấp giao diện dòng lệnh cho toàn bộ 15 lệnh của hệ thống, dùng chung giao thức văn bản UTF-8 với server. Ngoài mã nguồn, phần C có mock server độc lập, các bộ kiểm thử lời mời và client, cùng kịch bản tích hợp nhiều người dùng.

## Thiết kế dữ liệu và nghiệp vụ lời mời

Bảng invitations lưu sự kiện, người mời, người nhận, trạng thái và thời điểm xử lý. Khóa ngoại bảo đảm các đối tượng tham chiếu tồn tại. Chỉ mục unique có điều kiện ngăn hai lời mời đang chờ cho cùng người dùng và sự kiện, đồng thời cho phép giữ lịch sử các lời mời đã hoàn tất. Chỉ mục inbox phục vụ truy vấn lời mời đang chờ của một người dùng.

Khi gửi lời mời, server xác nhận sự kiện và người nhận tồn tại, người gửi là thành viên, người nhận chưa tham gia và chưa có lời mời chờ. Việc kiểm tra quyền dựa trên bảng event_members nên cả OWNER và MEMBER đều có thể mời. Người nhận có yêu cầu tham gia chờ vẫn được nhận lời mời theo đặc tả.

Khi chấp nhận, chỉ đúng người nhận được thao tác. Lời mời phải ở trạng thái PENDING. Server dùng một transaction BEGIN IMMEDIATE để cập nhật ACCEPTED, thêm thành viên và đóng các bản ghi chờ liên quan. Nếu một bước hoặc COMMIT thất bại, toàn bộ thay đổi được rollback. Hàm đóng lời mời của C được B gọi trong luồng duyệt yêu cầu tham gia; hàm đóng yêu cầu của B được C gọi trong luồng chấp nhận lời mời. Nhờ dùng chung kết nối và transaction, người dùng chỉ trở thành thành viên một lần, đường chờ còn lại chuyển CANCELLED.

Thông báo NEW_INVITE và INVITE_ACCEPTED được chuyển tới cơ chế push của A sau COMMIT. Người offline không nhận push, nhưng lời mời đã lưu vẫn xuất hiện khi đăng nhập lại và gọi LIST_INVITES. Lỗi push sau khi commit không làm mất thao tác đã lưu.

## Thiết kế client

Client sử dụng socket TCP nonblocking và poll để theo dõi mạng cùng stdin. Vòng lặp đọc stdin từng byte thay vì gọi getline rồi chờ người dùng hoàn thành cả dòng; vì vậy một dòng đang gõ dở không ngăn thông báo từ server xuất hiện.

Client có trạng thái cho một lệnh đang xử lý, số byte chưa gửi và số dòng phản hồi còn thiếu. Sau khi nhận header danh sách, client đọc đúng số ITEM hoặc MEMBER đã công bố. NOTI được nhận diện và hiển thị độc lập, không tiêu thụ một phần phản hồi. Bộ đệm dòng giữ dữ liệu chưa hoàn chỉnh giữa các lần recv và tách nhiều dòng dính trong cùng một gói TCP.

Trước khi gửi, client kiểm tra số lượng trường, ID nguyên dương, quy tắc username/password, ngày giờ thực và giới hạn kích thước theo byte. Client giữ trường rỗng cuối dòng để mô tả sự kiện có thể bỏ trống. HELP cung cấp cú pháp sử dụng; QUIT đóng kết nối. Mã lỗi tiếng Việt do server gửi được giữ nguyên để người dùng biết nguyên nhân nghiệp vụ.

## Kiểm thử và kết quả

Mock server hỗ trợ fixture của đủ 15 lệnh, tuỳ chọn gửi dữ liệu thành các đoạn nhỏ và thông báo định kỳ. Mock giúp kiểm tra client khi chưa có đầy đủ chức năng server; kiểm thử tích hợp sau đó sử dụng server C và SQLite thật.

Chín test lời mời kiểm tra phân quyền, dữ liệu sai, lời mời trùng, trạng thái đã xử lý, dữ liệu tồn tại qua khởi động lại, đóng chéo lời mời/yêu cầu, thao tác đồng thời, rollback và demo bằng ba client thật. Năm test client kiểm tra đủ lệnh, thông báo khi chờ stdin/phản hồi, thứ tự gửi lệnh, trường mô tả rỗng, dữ liệu chia nhỏ theo byte và phản hồi lỗi. Mười bốn test giới hạn kiểm tra giữ kết nối, phân trang, từ chối lời mời và quá nhiều kết nối. Các bộ kiểm thử này đều đạt trên Ubuntu/WSL ngày 17/12/2026. Bộ kiểm thử hồi quy A/B cũng đạt: 30 kiểm tra smoke và 98 kiểm tra chức năng B; protocol đạt 51 kiểm tra và SHA-256 đạt 4 kiểm tra.

Demo tích hợp thể hiện An tạo sự kiện và mời Bình, Bình chấp nhận, Chi gửi yêu cầu tham gia và An duyệt. Bốn loại NOTI xuất hiện ở đúng người nhận, và CSDL cuối cùng có ba thành viên. Đây cũng là luồng kiểm thử tự động dùng ba tiến trình client thật.

## Giới hạn

Hệ thống có client CLI nhập lệnh theo protocol và client giao diện Qt. Đường truyền chưa mã hóa nên mật khẩu đi qua mạng ở dạng rõ. Các lệnh danh sách đã phân trang 100 dòng; riêng danh sách thành viên trong EVENT_DETAIL chưa phân trang. Các phép đo và kiểm thử trên xác nhận môi trường đã chạy, chưa thay thế kiểm thử thực tế trên nhiều máy trong mạng LAN.

## Nội dung thuyết trình phần C

### Trang 1 — Phạm vi và kết quả

- Bốn lệnh lời mời, bảng invitations và tích hợp với A/B.
- Client CLI cho đủ 15 lệnh.
- Mock server, kiểm thử riêng và demo ba client thật.

Lời trình bày: “Phần C nối luồng lời mời ở server với trải nghiệm sử dụng toàn hệ thống. Client nhận được thông báo ngay cả khi người dùng đang gõ hoặc chờ kết quả.”

### Trang 2 — Dữ liệu lời mời

- Liên kết sự kiện, người mời và người nhận.
- PENDING → ACCEPTED hoặc CANCELLED; lưu thời điểm phản hồi.
- Unique index cho cặp sự kiện/người nhận ở trạng thái PENDING.

Lời trình bày: “Ràng buộc trùng lặp được bảo vệ ngay trong CSDL. Lịch sử các lời mời đã xử lý vẫn được giữ để giải thích trạng thái và ngăn chấp nhận lại.”

### Trang 3 — Transaction và phối hợp với B

- Chấp nhận lời mời: cập nhật trạng thái, thêm MEMBER, đóng yêu cầu chờ.
- B duyệt yêu cầu: đóng lời mời chờ bằng helper của C.
- COMMIT thành công rồi mới push; lỗi bất kỳ bước nào thì rollback.

Lời trình bày: “Hai đường tham gia cạnh tranh cùng một kết quả. Transaction bảo đảm chỉ một đường thắng và dữ liệu luôn nhất quán.”

### Trang 4 — Client nhận thông báo tức thời

- poll trên socket và stdin; đọc stdin không chờ cả dòng.
- Một lệnh đang chờ; xử lý send/recv từng phần.
- NOTI độc lập với header và số ITEM/MEMBER đang đọc.

Lời trình bày: “TCP không bảo toàn ranh giới message. Client ghép dòng bằng buffer và có trạng thái phản hồi riêng, nên thông báo không bị nhầm thành kết quả lệnh.”

### Trang 5 — Kiểm thử

- 9 test tích hợp lời mời, 5 test client, 14 test giới hạn đạt.
- Mock chia nhỏ UTF-8, NOTI khi chưa Enter và khi đang chờ phản hồi.
- Gây lỗi helper/COMMIT để kiểm tra rollback và không phát NOTI sớm.
- Hồi quy A/B đạt, bao gồm 60 client đồng thời trong smoke test.

Lời trình bày: “Ngoài đường chạy thành công, kiểm thử tập trung vào tình huống dễ làm dữ liệu sai hoặc client bị treo: cạnh tranh, thiếu dòng và transaction thất bại.”

### Trang 6 — Demo và hướng phát triển

- An mời Bình; Bình nhận NOTI và chấp nhận.
- Chi xin tham gia; An nhận NOTI và duyệt.
- Xem sự kiện có đủ ba thành viên; thử chấp nhận lại để thấy 410.
- Hướng phát triển: mã hóa đường truyền, từ chối yêu cầu tham gia, sửa và xoá sự kiện.

Lời trình bày: “Demo kết hợp phần mạng của A, nghiệp vụ của B và lời mời/client của C. Kết quả cuối được xác nhận từ giao diện lẫn bảng thành viên trong SQLite.”
