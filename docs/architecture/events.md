# Event và subscription ownership

```mermaid
sequenceDiagram
    participant A as Service A
    participant D as Driver
    participant B as Service B
    participant H as Handler/Looper A
    A->>D: Request Subscribe
    D->>B: Forward, source lấy từ session A
    B->>B: Lưu caller endpoint + token
    B->>D: Response token
    D->>A: Forward
    B->>D: Event(token,value), destination A
    D->>A: Forward
    A->>H: Validate provider/token, bounded enqueue
    A->>D: Request Unsubscribe(token)
    D->>B: Forward
    B->>B: Kiểm tra caller sở hữu token rồi xóa
    B->>D: Response
    D->>A: Forward
```

**Service B** quyết định ai subscribe, token, nội dung/thời điểm phát event,
policy khi subscriber chậm và cleanup. Demo giới hạn 128 subscribers, một token
cho mỗi endpoint; subscribe lặp trả cùng token. Unsubscribe từ endpoint khác
không xóa token của chủ sở hữu. Driver PeerDisconnected khiến B xóa subscriber.

**Service A** giữ `ServiceBListener`. Proxy cài tuyến local trước Subscribe.
Framework lọc nguồn, service và operation. Listener giữ tối đa 64 event đến
sớm, kiểm tra token rồi chuyển giá trị sang `ValueHandler`. Handler giới hạn
64 giá trị đang chờ và lưu giá trị gần nhất đã xử lý. A vô hiệu hóa listener
trước khi gọi `unregisterListener(token)`.

**RPC** chỉ cung cấp một event sink generic trên executor riêng, kiểm tra envelope,
source/destination của event hệ thống và fail pending calls khi peer mất kết nối.
`notify` và queue executor mặc định có quota 128 events/4 MiB mỗi chiều. Overflow
inbound/event dispatch đóng endpoint; callback throw cũng đóng endpoint. Không
chạy business callback trên I/O strand. Outbound quota reject notify bằng Result
ResourceLimit; service chọn xử lý kết quả đó, không xem write completion là ACK
subscriber đã xử lý.

**Driver** route event, đóng dấu source, phát peer-disconnect; không giữ subscriber
list hoặc hiểu event payload. Event có requestId=0, không được coi là response theo request ID. Riêng event
hệ thống PeerDisconnected chủ động fail các call đang chờ peer đó. Callback cần kết quả trả về phải là một Request theo chiều ngược lại.

Gỡ tuyến nhận không hủy callback đã bắt đầu. A bảo vệ truy cập tới Handler
bằng mutex của listener, gọi quit và join trước khi hủy Handler.
Xem [vòng đời service](service-lifecycle.md).

Hiện chưa tự phục hồi subscription hoặc replay event sau khi mất kết nối.
[Đặc tả recovery](recovery.md) phân biệt nhu cầu đăng ký local với token
remote theo phiên. Service tự phân phối một signal cho nhiều Manager khi cần.
