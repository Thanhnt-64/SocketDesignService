# Transport layer

Transport dùng standalone Asio 1.30.2 (`asio.hpp`), C++17 và `std::error_code`.
Không phụ thuộc Boost. Makefile định nghĩa `ASIO_STANDALONE`; nhúng thư viện
local và truyền `ASIO_INCLUDE` trỏ tới thư mục chứa `asio.hpp`.

```text
Service endpoint -> TcpConnection <-> TCP <-> TcpConnection -> Driver router
                                                  ^
                                             TcpListener
```

## API và ownership

- Process sở hữu `io_context`, work guard và I/O threads.
- `TcpListener::create()` mở/bind/listen đồng bộ, throw nếu lỗi. Port 0 dùng
  cho test; `localEndpoint()` trả endpoint đã bind.
- `start()` bắt đầu accept. Accept callback nhận `shared_ptr<TcpConnection>`;
  owner lưu connection và gọi `start()` để đọc. `stop()` chỉ dừng listener,
  không đóng connection đã accept. Lỗi accept dừng listener và gọi error
  callback thay vì lặp vô hạn khi cạn tài nguyên. Listener đã stop không restart;
  tạo instance mới nếu cần retry.
- Service tạo `TcpConnection::create(io, callbacks, limits)` rồi
  `asyncConnect(endpoint, done)`. Resolver có thể chạy ở caller; API hiện nhận
  endpoint IP/port đã resolve. Connect có deadline (mặc định 5 giây), tự bắt đầu
  read khi thành công. Connection đã thất bại/đóng không reconnect; tạo instance mới.
- `asyncSend(Bytes, done)` nhận buffer theo value: truyền `std::move` để chuyển
  ownership hoặc truyền lvalue để copy. Frame được giữ tới completion. `done`
  nhận kết quả ghi socket cục bộ, không phải acknowledgment từ destination.
- `onFrame(connection, Bytes)` nhận frame đầy đủ theo value. `onClosed` được
  gọi đúng một lần cho terminal state, kể cả đóng chủ động. Close đang connect
  cũng hoàn tất connect callback bằng lỗi. Send khi chưa Running bị reject.
- `close()`/`stop()` là asynchronous, idempotent. Đóng từng connection và stop
  listener, reset work guard, để `io_context::run()` drain cancellation rồi join
  threads trước khi hủy context. Không dùng `io.stop()` thay cho drain bình thường.

Mỗi object có strand riêng. Callbacks của cùng connection được tuần tự hóa,
nhưng callback của connection khác/listener có thể chạy song song. Entry points
`asyncConnect`, `start`, `asyncSend`, `close`, `stop` có thể gọi từ nhiều thread.
Callbacks phải không throw, không block; đưa nghiệp vụ sang RPC executor/Looper.
Callback không được giữ strong reference tạo vòng sở hữu lâu dài với chính
connection. Trong khi đang đọc/accept, handler giữ object sống; owner phải gọi
close/stop khi shutdown, không chỉ thả shared_ptr.

## Framing hiện tại

`framework/protocol/include/FrameCodec.h` định nghĩa framing duy nhất cho
transport mới, theo layout **MessageProtocol::toBytes() hiện có**:

| Offset | Field |
| --- | --- |
| 0–1 | Magic FF FE |
| 2–17 | Destination |
| 18–33 | Source |
| 34–35 | Tổng kích thước frame, big endian uint16 |
| 36–39 | Service ID |
| 40 | Type |
| 41 | Method ID |
| 42 trở đi | Payload |

Đọc đủ 42 byte, kiểm tra magic/length/limit rồi mới cấp phát body và đọc đủ.
Packet không hợp lệ đóng connection. Frame có body rỗng hợp lệ. TCP partial
reads và coalescing không thay đổi message boundary. Transport không đọc ý nghĩa
destination/type/method, không route và không phân biệt request/response/event.

Header tối thiểu 42 byte, frame tối đa mặc định 65535 byte, tổng byte chờ gửi
mặc định 1 MiB. Admission reservation bao gồm frame đã post nhưng chưa vào write
queue; vượt giới hạn trả `no_buffer_space` và không đóng connection. Chỉ một
composed write chạy mỗi connection. Sender phải tạo frame có declared length
đúng; outgoing frame sai bị reject trước khi gửi.

Đây chưa phải protocol routing/RPC cuối cùng. `MessageProtocol` cũ vẫn cần sửa
serializer/deserializer; layout khác trong `SSocket` đã bị bỏ cùng transport cũ.
Read timeout, tổng số client và quota toàn process chưa được triển khai:
Driver/runtime phải quản lý session admission; transport hiện chỉ có connect
deadline và giới hạn frame/write queue.

## Tích hợp từng bước

Đã bỏ `Socket`, `CSocket`, `SSocket`, cùng wrapper kế thừa socket
`IClientService` và `IServerSocket` (`IServerService.h`). Những service/interface
phác thảo trong `interfaces/` và `services/` còn nhắc tên lớp cũ và chưa build
được từ trước; cần chuyển sang composition với RPC endpoint ở bước tiếp theo.
Không thêm compatibility shim giả lập RPC bằng raw socket.

Driver demo hiện vẫn dùng standalone Asio và protocol text cũ, chưa dùng transport
mới. Giữ target riêng để không âm thầm đổi hành vi routing trong đợt transport.

## Build và test

```sh
make transport ASIO_INCLUDE=/path/to/asio/include
make test ASIO_INCLUDE=/path/to/asio/include
```

Nếu `asio.hpp` có trong `/usr/include`, không cần truyền `ASIO_INCLUDE`.
`tests/transport/transport_test.cpp` kiểm tra partial header/body, coalesced frames,
empty body, full-duplex echo, multi-thread sends với hai I/O threads, malformed
header, oversize/truncated input, queue backpressure, send sau close, close khi
còn writes và failed/canceled connect. Test tự stop/close và drain context.
