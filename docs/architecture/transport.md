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

`framework/protocol/include/FrameCodec.h` dùng envelope **Protocol V1**, header
44 byte và payload length uint32 big endian tại byte 4..7. Chi tiết layout,
message types và routing identity trong [protocol.md](protocol.md).

Đọc đủ header, kiểm tra magic/version/length/limit trước khi cấp phát và đọc body.
Frame có payload rỗng hợp lệ. Transport không đọc service/type/request ID và
không decode payload. RPC/Driver gọi `MessageProtocol::decode` để kiểm tra
semantic header trước khi dispatch. Frame sai framing đóng connection.

Frame tối đa mặc định 1 MiB, tổng byte chờ gửi mặc định 1 MiB. Admission reservation
bao gồm frame đã post nhưng chưa vào write queue; vượt giới hạn trả
`no_buffer_space` và không đóng connection. Chỉ một composed write chạy mỗi
connection. Outgoing frame sai declared size bị reject trước khi gửi.

V1 thay thế layout 42 byte tạm thời của thiết kế transport đầu tiên, không tương
thích wire format cũ. Protocol và transport được cập nhật/test cùng nhau.
Read timeout, tổng số client và quota toàn process chưa được triển khai:
Driver/runtime phải quản lý session admission; transport hiện chỉ có connect
deadline và giới hạn frame/write queue.

## Tích hợp từng bước

Đã bỏ `Socket`, `CSocket`, `SSocket`, cùng wrapper kế thừa socket
`IClientService` và `IServerSocket` (`IServerService.h`). Những service/interface
phác thảo trong `interfaces/` và `services/` còn nhắc tên lớp cũ và chưa build
được từ trước; cần chuyển sang typed adapters compose RPC Endpoint mới.
Lõi RPC hiện có trong [rpc.md](rpc.md), chưa gồm subscription/event.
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
