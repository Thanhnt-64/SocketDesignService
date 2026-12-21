# Driver V1

Driver là process gateway/router bắt buộc, dùng TcpListener/TcpConnection và
Protocol V1 chung với service. Không gọi implementation nghiệp vụ và không parse
payload API/event. State registry/session/routes được tuần tự hóa trên một strand;
CLI chạy hai I/O threads, không tạo một thread cho mỗi client.

Driver giữ owner khi trùng tên. Xem [chính sách retry và xử lý xung đột](recovery.md) phía client.

## Session và registry

Mỗi accepted socket được cấp ID uint64 tăng đơn điệu; ID không tái sử dụng trong
vòng đời process Driver. Client phải Register trước handshake deadline. Source
trên mọi packet được ghi lại từ socket/session, không tin ID client tự khai.

Driver xử lý service=0,destination=0: Register, Resolve, Unregister. Name duy nhất
trong registry; mỗi `(endpoint,serviceId)` có một name. Trùng name hoặc service
trong cùng session trả AlreadyExists, không ghi đè owner cũ. Unregister chỉ được
xóa service do chính session sở hữu; xóa xong vẫn giữ session identity để Resolve
hoặc Register lại. Register đầu thất bại sẽ được RPC client đóng session.

Registry kiểm soát ownership theo connection, không phải cơ chế phân quyền theo
user/OS principal. Endpoint bindings cục bộ là trách nhiệm của RPC/service.

## Routing

Request phải trỏ tới service đã đăng ký trên destination. Driver lưu route theo
`(callerEndpoint,requestId)` với service, operation, provider và deadline. Payload
không được giữ trong bảng route. Mỗi caller và toàn Driver có quota route.
Duplicate active request ID đóng session vi phạm để không giao response nhầm.

Response/Error chỉ được forward khi đúng provider, caller, service và operation
của route đang chờ. Route đã hết hạn/response muộn bị bỏ. Sender giả response cho
route của provider khác bị disconnect. Destination không tồn tại trả NotFound;
provider unregister/disconnect hoặc route hết hạn trả Unavailable cho caller.

Event chỉ forward khi source sở hữu service/interface ID của event và destination
còn sống. Destination không bắt buộc cung cấp interface của publisher. RPC/service
receiver kiểm tra provider và subscription token. Driver không giữ subscribers.

## Disconnect

Xóa registry entries của session, hủy handshake timer, xóa route do caller đó
khởi tạo và fail các route đang gọi tới provider đó. Sau đó phát Event hệ thống
`source=0, service=0, operation=PeerDisconnected(4)` tới các session đã đăng ký;
payload là endpoint ID uint64 big endian. RPC fail pending calls tới peer rồi
đưa notification tới handler ứng dụng; Service B dùng nó để dọn subscriber.

Khi Driver shutdown, dừng listener, hủy timer, đóng sessions và drain cancellation.
Không broadcast disconnect trong lúc shutdown toàn Driver; client nhận transport
closure và kết thúc pending calls. Main process tự thoát sau SIGINT/SIGTERM.

## Giới hạn mặc định

- 256 sessions, 64 services/session; handshake deadline 5 giây.
- Deadline cấu hình phải lớn hơn 0 và không quá 24 giờ để tránh overflow clock.
- 4096 routes toàn Driver, 256 routes/caller; route deadline 30 giây.
- 512 inbound frames/8 MiB chờ Driver strand; transport write queue có quota riêng.
- Route expiry được sweep định kỳ 100 ms; client RPC deadline có thể ngắn hơn.

Write failure/slow consumer làm đóng session liên quan và cleanup như disconnect.
No-route event không có delivery acknowledgment/replay. Client deadline không
được serialize thành server cancellation; Driver deadline là giới hạn độc lập.
