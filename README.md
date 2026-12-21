# SocketDesignService

IPC C++17 mô phỏng mô hình Binder: **mọi request, response và event giữa các
process đều đi qua Driver**. Service không mở kết nối trực tiếp tới service khác.
Transport dùng standalone Asio (`asio.hpp`), không dùng Boost.

## Trạng thái triển khai

[Đặc tả kết nối, discovery và phục hồi IPC](docs/architecture/recovery.md)
mô tả Phase 1 đã triển khai và các giai đoạn tiếp theo. A có thể khởi động
sau Driver nhưng trước B. Khi B chưa đăng ký, A in `WAITING demo.b` và
thử lại sau 200 ms. SIGTERM dừng quá trình chờ. Driver vẫn cần chạy trước A/B.

## Các layer

```text
framework/protocol/   Protocol V1, codec envelope/control payload
framework/transport/  TcpConnection, TcpListener
framework/rpc/        IService, Proxy, Stub, Endpoint, Result, Error
framework/runtime/    Handler, Looper, MessageQueue
framework/application/ Binder, Process, runService
driver/              Driver V1: sessions, registry, routing, disconnect
services/service_a/   api/ cho Ping, implementation và listener của B
services/service_b/   api/ cho phép tính và sự kiện, implementation quản lý subscription
tests/               runtime, protocol, transport, rpc, driver, integration
docs/                Architecture và các bản phác thảo lưu trữ
```

`make all` liên kết trực tiếp các file object để tạo Driver, service A/B và các test. Các phác thảo ADA/RemoteDiag trước đây chưa phải
C++ hợp lệ được giữ nguyên nội dung dưới dạng text trong `docs/archive`; chúng
không được coi là component đang chạy. Diagnostic tái hiện lỗi toolchain trong
`docs/diagnostics` là chương trình tùy chọn, không thuộc test ứng dụng.

## Thêm service

Trong `services/<tên>/api/`, định nghĩa interface C++ thuần như `IServiceB.h`.
Proxy và implementation cùng triển khai interface này. Khi thêm phương thức mới,
khai báo chữ ký một lần trong interface rồi dùng `override` ở hai phía.

Trong `ServiceBApi.h`, `Api` gắn ID, tên mặc định, interface, Proxy và Stub với nhau.
Ví dụ đường đi của `add(20, 22)`:

1. Proxy kế thừa `ServiceProxy<IService>`, mã hóa hai số và gọi
   `transact(Operation::Add, std::move(bytes))`.
2. Framework gửi request đến Driver, Driver chuyển cho endpoint đã đăng ký.
3. `ServiceStub<IService>` thiết lập ngữ cảnh người gọi. `Stub::onTransact`
   giải mã payload, gọi `service_->add(a, b)` và trả về `Reply`.
4. Framework chuyển phản hồi qua Driver. Proxy giải mã kết quả cho bên gọi.

`Binder::callingPeer()` chỉ hợp lệ trong lúc xử lý đồng bộ lời gọi Stub trên
luồng hiện tại. ID xuất phát từ Driver. Nếu cần chuyển việc sang luồng khác,
hãy lấy ID trước khi chuyển việc.

Đặt implementation trong `include/` và `src/`. Hàm `create(Binder)` trả về
`shared_ptr` tới implementation. Ví dụ khởi chạy B trong `main`:

```cpp
return ipc::rpc::runService<demo::b::Api, demo::b::ServiceB>(argc, argv, "service_b");
```

Framework tạo Process, gắn Stub, kết nối và đăng ký với Driver trước khi báo
READY hoặc chạy callback của ứng dụng. Trong phương thức `ServiceA::run` có thể viết:

```cpp
auto service = binder_.getService<demo::b::Api>();
if (!service)
    return;
auto sum = service->add(20, 22);
if (sum.ok())
    std::cout << sum.value() << std::endl;
else
    std::cerr << sum.error()->message << std::endl;
```

`getService<Api>()` trả `shared_ptr` hoặc `nullptr` nếu tra cứu thất bại.
Dùng `tryGetService<Api>()` để phân biệt lỗi trong cùng lần tra cứu.
A chỉ retry khi `code == ErrorCode::Remote` và `status == Status::NotFound`.
Binder kiểm tra ID khi tra tên. B gọi ngược bằng
`binder.getPeer<demo::a::Api>(peer).ping(value)` với ID do Driver xác thực.
Service A sở hữu Looper, luồng xử lý và các Handler cho ping, sự kiện và retry.
`service->registerListener(listener_)` cài callback cục bộ và đăng ký với B qua Driver.
`service->unregisterListener(token)` gỡ callback và hủy subscription.
Xem [vòng đời component trong service](docs/architecture/service-lifecycle.md).

`binder.unpublish<demo::b::Api>()` gỡ tên ở Driver và gỡ Stub cục bộ.
Có thể dùng `binder.publish<demo::b::Api>(port, implementation)` để đăng ký
lại trên cùng phiên. `proxy->linkToDeath(callback)` trả về token để hủy bằng
`proxy->unlinkToDeath(token)`. Callback chạy khi nhận thông báo mất kết nối
của endpoint từ Driver, kể cả khi endpoint đó phục vụ nhiều API.
Việc gỡ một tên riêng lẻ không kích hoạt callback này.

Thêm tên vào `SERVICES` và khai báo `<tên>_APIS` trong Makefile, gồm API của
chính service và các API cần gọi. Makefile liên kết các object API được khai báo
với implementation riêng của service. Target `libs` biên dịch các object dùng chung.

## Build và test

Cần g++ hỗ trợ C++17, GNU Make, pthread, GNU timeout và Python 3.
Nhúng standalone Asio tại local rồi trỏ tới thư mục chứa `asio.hpp`:

```sh
make -j2 all ASIO_INCLUDE=/path/to/asio/include
make test ASIO_INCLUDE=/path/to/asio/include
```

Trên cloud, khi đã có Asio tại `.deps/asio/usr/include`:

```sh
make -j2 all
make test
```

Các target nhỏ: `libs`, `driver`, `services`, `runtime`, `protocol`, `transport`,
`rpc`, `integration`. Object/dependency files được cache trong `build/obj`.
Khi đổi compiler flags, dùng `BUILD_DIR` khác hoặc `make clean` để tránh dùng
nhầm object cũ. Có thể dùng `CXXFLAGS`, `LDFLAGS`, `ASIO_INCLUDE` để override.

`make test` chạy tất cả unit/component test và test Driver/A/B ở ba process thật.
Test integration dùng port Driver tạm thời, tự dọn process sau khi chạy và kiểm tra
API thuận/ngược, event qua Handler/Looper, unsubscribe, SIGKILL subscriber,
provider restart và graceful shutdown.

## Chạy thủ công — ba terminal

```sh
./build/driver 9000
./build/service_b 9000
./build/service_a 9000
```

A chạy self-test và thoát; B/Driver nhận SIGINT/SIGTERM để shutdown.
Driver CLI bind loopback; API Driver::create cho phép cấu hình endpoint khác.
`service_a 9000 --linger observer` giữ subscription tới khi nhận signal.
`service_a 9000 --count probe` in số subscriber B đang giữ.

## Subscription nằm ở service

B lưu `(subscriber endpoint, subscription token)`, kiểm tra ownership khi
unsubscribe và cleanup khi Driver báo `PeerDisconnected`. A cài event handler
trước Subscribe, kiểm tra provider/token và enqueue sang Handler/Looper có giới
hạn. RPC không sở hữu subscriber registry và Driver không hiểu payload nghiệp vụ.

RPC chỉ cung cấp `notify`, event handler trên executor riêng và giới hạn queue.
Queue overflow đóng endpoint để tránh drop event âm thầm; B nhận peer-disconnect
và dọn subscriber. Notify completion chỉ xác nhận ghi socket tới Driver.

## API bất đồng bộ và lỗi

Các API async của Endpoint trả `future<Result<T>>`. `get()` trả dữ liệu kết quả/lỗi;
`value()` trả value hoặc ném Error tại thread gọi. Synchronous Proxy::call vẫn trả
Bytes hoặc ném Error. Không truyền shared exception_ptr giữa các I/O/caller thread.

```cpp
auto result = endpoint->asyncCall(address, method, arguments).get();
if (!result.ok()) { /* inspect result.error() */ }
auto bytes = result.value();
```

Chi tiết: [Protocol](docs/architecture/protocol.md),
[Transport](docs/architecture/transport.md), [RPC](docs/architecture/rpc.md),
[Driver](docs/architecture/driver.md), [Subscription](docs/architecture/events.md).

Protocol V1 không tương thích packet text/42-byte cũ; Driver demo cũ đã bỏ.
Retry chỉ áp dụng cho lần tìm B đầu tiên. Chưa có tự động reconnect Driver,
rebind Proxy, khôi phục subscription hoặc phát lại event. Timeout không hủy business operation đã bắt đầu.

## Sanitizer

Dùng output directory riêng, không dùng object thường cho sanitizer:

```sh
make -j2 test BUILD_DIR=build-asan ASIO_INCLUDE=/path/to/asio/include \
  CXXFLAGS='-std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer'
make -j2 test BUILD_DIR=build-tsan ASIO_INCLUDE=/path/to/asio/include \
  CXXFLAGS='-std=c++17 -Wall -Wextra -O1 -g -fsanitize=thread -fno-omit-frame-pointer'
```

Full suite gồm unit/component và test ba process đã pass với ASan/UBSan và TSan
trong cloud environment. Không thêm suppression. GCC vẫn cảnh báo compile-time
về atomic_thread_fence của Asio khi build TSan; runtime không báo race trong suite.
Kết quả này không phải chứng minh không còn mọi race/bug có thể xảy ra.

## Logging & Trace Studio

Khởi động nhanh sau khi build:

```sh
make demo       # Chạy Driver + A/B + tool; Ctrl+C dừng cả nhóm
make logview    # Chỉ mở tool để đọc log có sẵn
```

Mở http://localhost:8765. `make demo` dùng chung thư mục log tuyệt đối cho cả
ba process, mặc định DEBUG, giữ A chạy để quan sát event. Driver tự chọn port
IPC trống. Có thể đổi thư mục/port tool: `make demo LOG_DIR=logs LOGVIEW_PORT=8766`.
Hai lệnh trên không tự build; nếu thiếu binary, build `make driver services`
với `ASIO_INCLUDE` trỏ tới thư mục thật chứa `asio.hpp`.

Logger có thể build/install độc lập và dùng lại qua CMake target `IpcLog::Logging`:
[Hướng dẫn thư viện IpcLog](framework/logging/README.md).

Mỗi process tự ghi JSONL vào `logs/` (rotate theo dung lượng). Bật DEBUG để xem
protocol/routing/RPC; file không có ANSI hoặc dấu phân cách trang trí.

```sh
IPC_LOG_LEVEL=DEBUG ./build/driver 9000
# Chạy service_b và service_a ở terminal khác với cùng IPC_LOG_LEVEL.
python3 tools/logview.py serve logs --port 8765
```

Trace Studio: filter nhiều service, màu service tùy chỉnh, search, level/time,
caller + request tracing, live follow, local file import và filtered export.
Nút **Clear logs** xóa nội dung file log trên đĩa, gồm cả file rotate; reload
không khôi phục log đã xóa. File đang mở được làm rỗng để service ghi tiếp.
Tool chỉ cần Python/browser, không cần npm install. Có CLI khi cần lọc nhanh:

```sh
python3 tools/logview.py show logs --service service_b --follow
```

Hướng dẫn/API, giới hạn window/rotation và ảnh giao diện:
[File logging & Trace Studio](docs/architecture/logging.md).
