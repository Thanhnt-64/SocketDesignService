# SocketDesignService

Framework IPC C++ theo mô hình Driver trung tâm, lấy cảm hứng từ Binder.
Mọi request, response và event giữa các process service đều đi qua Driver.
Mỗi service dùng kết nối TCP hai chiều tới Driver; không cần kết nối trực tiếp
tới service khác để nhận API hoặc event.

## Cấu trúc theo layer

```text
framework/
  protocol/       Envelope V1, MessageProtocol, FrameCodec, ControlCodec
  transport/      TcpListener và TcpConnection (standalone Asio)
  rpc/            Endpoint, Proxy, Stub, IService và Error
  runtime/        Handler, Looper, MessageQueue, Message
driver/           Gateway/router process: registry, sessions, forwarding
interfaces/
  service_b/      Interface, proxy/stub thử nghiệm của Service B
  ada/            Interface và proxy/stub ADA
  remote_diag/    Interface, proxy/stub và dữ liệu RemoteDiag
services/
  service_a/      Manager và adapter Handler của Service A
  service_b/      Implementation phát event của Service B
examples/
  driver_demo/    Demo hiện tại: Driver và hai client trong cùng executable
  looper/         Demo Handler/Looper
tests/protocol/   Wire format, message validation và Driver control payloads
tests/rpc/        Proxy/Stub, pending calls và central router dành riêng cho test
tests/runtime/    Regression test hiện có của Looper
tests/transport/  Framing, concurrency, backpressure và lifecycle TCP
docs/
  architecture/   Topology mục tiêu, layer và ghi chú migration
  runtime/        Sơ đồ Looper hiện tại và các phương án thiết kế
  domain/         Sơ đồ nghiệp vụ gateway/diagnostic
```

Các layer có header trong `include/` và implementation trong `src/`.
Build output nằm trong `build/`, không ghi vào thư mục source.

## Build và kiểm tra

Yêu cầu: C++17, GNU Make, pthread, standalone Asio headers và `timeout` (GNU coreutils).
Transport và Driver dùng **standalone Asio** (`asio.hpp`), không phụ thuộc Boost.
Nhúng thư viện local, rồi truyền `ASIO_INCLUDE` trỏ tới thư mục chứa `asio.hpp`.

```sh
make runtime
make protocol
make transport
make rpc
make test

# Khi standalone Asio được cài trong /usr/include:
make driver

# Hoặc chỉ định thư mục chứa asio.hpp:
make all ASIO_INCLUDE=/path/to/asio/include
```

Trong cloud environment đã chuẩn bị, dependency hiện nằm ngoài checkout:

```sh
make all ASIO_INCLUDE=/workspace/.cloud-setup/deps/asio/asio/include
make test ASIO_INCLUDE=/workspace/.cloud-setup/deps/asio/asio/include
```

`make test` chạy assertion test `looper_v1_test`, demo Looper, protocol, transport và RPC test có timeout.
RPC test đi qua router trung tâm dành riêng cho test; chưa xác minh Driver production hoặc subscription/event end-to-end.

`build/driver_demo` là demo cũ có listener port 9000 và hai client tích hợp.
Nó chưa có shutdown hoàn chỉnh và có thể treo khi join thread; protocol text
chưa xử lý TCP fragmentation/coalescing. Không đưa demo này vào `make test`
như một kiểm thử thành công giả. Có thể khảo sát với
`timeout 6 stdbuf -oL -eL ./build/driver_demo` (exit 124 là timeout, không phải pass).

## Phạm vi hiện tại

Runtime, transport mới và Driver demo build được. Transport đã thay bằng
`TcpListener`/`TcpConnection`, dùng envelope Protocol V1 mới. Protocol encode/decode
và payload điều khiển Driver đã được kiểm thử; xem
[protocol.md](docs/architecture/protocol.md). V1 không tương thích packet cũ.
Lõi RPC đã có generic `IService`, `Proxy`, `Stub`, `Endpoint`, xử lý pending calls,
timeout, lỗi và bước nhận identity từ Register response. Xem
[rpc.md](docs/architecture/rpc.md). Registry/router V1 production, service discovery
và subscription/event chưa được tích hợp. Các interface/service mẫu cũ vẫn là
bản phác thảo, chưa thuộc target `all`.

Đặc biệt, tên Bp/Bn và các tham chiếu lớp socket cũ trong bản phác thảo chưa
được chuyển sang RPC endpoint. Thiết kế và API transport nằm trong
[docs/architecture/transport.md](docs/architecture/transport.md). Topology mục tiêu nằm trong
[docs/architecture/layers.plantuml](docs/architecture/layers.plantuml).
Danh sách dọn file nằm trong
[docs/architecture/migration.md](docs/architecture/migration.md).
