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

**Service A** cài observer trước Subscribe, buffer tối đa 64 early events tới khi
nhận token, kiểm tra source endpoint/service/operation/token rồi đưa sang Handler.
Adapter giới hạn 64 message đang chờ và lịch sử 64 giá trị. Stop observer cục bộ
trước Unsubscribe để bỏ event đã bay trên mạng nhưng tới muộn.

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

Replacing/clearing handler vô hiệu hóa task chưa bắt đầu, không hủy callback đang
chạy. Executor phải sống lâu hơn handler/Endpoint. Demo shutdown theo thứ tự:
clear sink và close Endpoint; join business executor; quit/drain Looper khi Handler
còn sống; drain I/O và join threads trước khi hủy contexts. Không có reconnect,
replay, durable queue hoặc đảm bảo exactly-once qua process crash.
