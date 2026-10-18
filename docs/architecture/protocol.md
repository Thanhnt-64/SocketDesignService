# Protocol V1

Protocol là envelope nhị phân chung cho mọi service và Driver. Không có kết nối
trực tiếp giữa service. Code trong layer này chỉ dùng thư viện chuẩn C++17,
không phụ thuộc Asio hoặc runtime/Looper.

**Breaking change:** packet 42 byte cũ và protocol text của Driver demo không
tương thích V1. Không tự đoán layout hay fallback sang định dạng cũ. Driver và
service thực tế phải nâng cấp cùng nhau khi tích hợp.

## Wire format

Header cố định **44 byte**, mọi số nguyên nhiều byte dùng big endian. Encode
từng field; không copy bộ nhớ C++ struct ra socket.

| Offset | Byte | Field |
| --- | --- | --- |
| 0 | 2 | Magic FF FE |
| 2 | 1 | Version = 1 |
| 3 | 1 | Type: Request=1, Response=2, Event=3, Error=4 |
| 4 | 4 | Payload length (không bao gồm header) |
| 8 | 8 | Source endpoint ID |
| 16 | 8 | Destination endpoint ID |
| 24 | 4 | Service/interface ID |
| 28 | 4 | Operation ID: method/event |
| 32 | 8 | Request ID |
| 40 | 4 | Status |
| 44 | N | Payload |

Giới hạn V1: toàn bộ frame tối đa 1 MiB, payload tối đa 1 MiB - 44 byte.
Không có setter length: encoder tự tính từ payload, reject trước khi cast.
FrameCodec kiểm tra magic/version/length trước khi transport cấp phát body.
Giới hạn transport có thể nhỏ hơn giới hạn protocol.

`MessageProtocol::decode` nhận đúng một frame đầy đủ. Packet thiếu, byte thừa,
hai frame gộp vào một lần decode, version/type/status không hỗ trợ đều bị reject
bằng `std::invalid_argument`. Nó không tự đồng bộ lại stream sau dữ liệu hỏng.
Transport chịu trách nhiệm tách frame và partial reads; RPC/Driver chịu trách
nhiệm decode frame, bắt exception và quyết định đóng session/trả lỗi thích hợp.

## Message semantics

- `Request`: request ID khác 0, status Ok; caller chờ Response/Error cùng ID.
- `Response`: request ID khác 0, status Ok; kết quả thành công có thể có payload rỗng.
- `Error`: request ID khác 0, status khác Ok; lỗi có correlation với request.
- `Event`: request ID bằng 0, status Ok. Subscription ID nếu cần nằm trong
  event payload do contract subscription định nghĩa, không dùng request ID.

Status V1: Ok=0, NotFound=1, AlreadyExists=2, InvalidRequest=3, Unavailable=4,
InternalError=5, PermissionDenied=6. Lỗi chi tiết nghiệp vụ có thể được mô tả
trong payload theo contract, không tự cast số bất kỳ thành status V1.

Codec không đọc/kiểm tra payload nghiệp vụ. Response giữ service/operation của
request và đảo destination về caller; Error từ Driver có source=0. Quy tắc này
phải được RPC/Driver áp dụng khi xây message, không được suy diễn là xác thực
chỉ vì packet decode thành công.

## Routing identity và correlation

- Endpoint ID định danh **connection/session**, không phải port hoặc tên service.
- Endpoint 0 là Driver; source=0 cũng dùng cho đăng ký lần đầu chưa được gán ID.
- Service ID định danh interface trong endpoint; một endpoint có thể cung cấp
  nhiều service. Service 0 dành cho API điều khiển Driver.
- Driver cấp endpoint khác 0 cho session, không tái sử dụng theo cách có thể
  giao response cũ sang session mới. Reconnect phải nhận identity phiên mới.
- Driver lấy source thật từ session, kiểm tra/ghi lại source envelope trước khi
  route; không tin source do client tự khai. Codec chỉ đọc số, không cấp quyền.
- Request ID chỉ cần duy nhất trong số request đang sống của caller. A và C có
  thể cùng dùng request=1; correlation toàn hệ thống dùng `(caller endpoint, ID)`.
- Response/Event đi tới destination qua Driver, không mở socket ngược tới caller.
- Các rule endpoint tồn tại, quyền register/unregister, unknown destination,
  service thuộc endpoint nào và pending-request ownership nằm ở Driver/RPC.

## API điều khiển Driver

Tất cả dùng envelope bình thường: Request tới destination=0, service=0,
operation lấy từ `DriverOperation`. Response/Error giữ request và operation.

| Operation | Request payload | Successful response payload |
| --- | --- | --- |
| Register=1 | service ID uint32 + name | ServiceAddress |
| Resolve=2 | name | ServiceAddress |
| Unregister=3 | service ID uint32 | Rỗng |

`ControlCodec` encode/decode payload tường minh:

- Name: uint16 byte length rồi đúng số byte tên, không NUL/padding/truncation.
  Tên dài 1..128 byte, case-sensitive, chỉ ASCII `A-Z a-z 0-9 _ - . /`.
- ServiceAddress: endpoint ID uint64 + service ID uint32 (12 byte).
- Service ID trong registration/address/unregistration phải khác 0;
  endpoint trong address phải khác 0.
- Mỗi helper decoder yêu cầu payload đúng kích thước; không bỏ qua trailing byte.

Lần Register đầu tiên có thể chưa có source endpoint. Driver trả kết quả trực
tiếp trên connection đăng ký, đặt destination và ServiceAddress về identity
được cấp. Các Register sau trên cùng session giữ endpoint đó. Resolve trả về
address của provider trong payload; destination header vẫn là caller nhận kết quả.

Envelope codec không tự kiểm tra schema control payload: Driver/RPC phải chọn
đúng ControlCodec decoder theo operation, và yêu cầu response Unregister rỗng.
Không nhầm business operation Register=1 với Driver operation: service=0 mới
xác định Driver API. Registry và các operation đã có trong Driver V1; xem [driver.md](driver.md).

## Event hệ thống

Driver phát Event PeerDisconnected với source=0, service=0, operation=4,
requestId=0; payload đúng 8 byte endpoint ID khác 0 (big endian). Operation 4 là
notification của Driver, không phải API control Request. Nó cho phép service
cleanup subscriber mà không đẩy business subscription registry vào Driver.

## Ví dụ

```cpp
ipc::ProtocolMessage request;
request.type = ipc::MessageType::Request;
request.source = endpointA;
request.destination = endpointB;
request.service = serviceBId;
request.operation = doTaskId;
request.request = nextRequestId;
request.payload = serializedArguments;

connection->asyncSend(ipc::MessageProtocol::encode(request));

// Trong onFrame; callback không throw ra ngoài Asio handler:
try {
    auto message = ipc::MessageProtocol::decode(frame);
    // Dispatch tới Driver router hoặc RPC layer.
} catch (const std::invalid_argument&) {
    connection->close();
}
```

`Bytes` là `std::vector<uint8_t>`. `SocketBuffer` chỉ còn alias để các bản phác
thảo cũ chuyển đổi dần; code mới dùng `ipc::Bytes`.

## Validation

`make protocol` build test độc lập không cần Asio. `make test` chạy cả protocol,
transport và Looper. Protocol test có golden byte fixture độc lập, các loại
message/routing ID, mọi prefix bị truncate của packet mẫu, trailing bytes,
header sai, biên kích thước, payload control và corpus 4000 input ngẫu nhiên
cố định seed. Protocol test không chứng minh routing/RPC/subscription end-to-end.
Lõi RPC và test qua router trung tâm riêng được mô tả trong [rpc.md](rpc.md).
