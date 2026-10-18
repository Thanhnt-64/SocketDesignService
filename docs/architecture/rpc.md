# RPC core

Framework dùng namespace `ipc::rpc` và tên chung: `IService`, `Proxy`, `Stub`,
`Endpoint`, `Context`, `Reply`, `Error`. Không có class mang tên Service A/B
trong framework. Code dùng C++17 và standalone Asio.

## Quan hệ lớp và vai trò Proxy/Stub

```text
Caller -> typed Bp adapter -> Proxy -> Endpoint -> TcpConnection
                                                      |
                                                   Driver
                                                      |
Implementation <- typed IService adapter <- Stub <- Endpoint <- TcpConnection
```

- `IService` là contract dispatch generic: `invoke(operation, payload, context)`
  trả `Reply`. Nó không phải contract typed của riêng một service nghiệp vụ.
- Typed adapter bên interface layer implement `IService`, decode tham số,
  switch operation, gọi implementation và encode kết quả. Framework không có
  switch method nghiệp vụ. Operation không tồn tại trả `Status::NotFound`.
- `Proxy` giữ shared Endpoint và immutable `ServiceAddress`. Typed Bp adapter
  compose Proxy để cung cấp API C++ có kiểu; không sở hữu socket riêng.
- `Stub` giữ shared IService và strand trên executor nghiệp vụ được cung cấp.
  Stub tuần tự hóa invocation và giới hạn số invocation chờ/chạy (mặc định 64).
  Typed adapter/implementation không cần kế thừa socket.
- `Endpoint` dùng một connection tới Driver, chia sẻ cho mọi proxy/stub trong
  process. Nó quản lý request IDs, pending calls, timers, local service bindings
  và kiểm tra envelope. Driver mới là nơi route giữa các process.

## Bắt đầu một session

Endpoint mới có identity=0. `connect()` chỉ mở transport, không tự bịa identity.
Caller bind local stub trước khi gửi Request Register tới `{endpoint=0,service=0}`
bằng ControlCodec. Call đầu tiên trên session chưa có identity bắt buộc là
Register hợp lệ; không cho nhiều bootstrap registration đồng thời.

Register response phải tới từ Driver, mang đúng operation/request/service,
ServiceAddress hợp lệ, service ID đúng yêu cầu và destination khớp endpoint ID
trong address. Endpoint nhận identity này trước khi hoàn tất future. Sau đó
source của tất cả request/response được framework đặt theo identity đó.
Bootstrap lỗi/timeout đóng session vì không biết Driver đã đăng ký hay chưa.
Không retry Register trên session có trạng thái không rõ.

Ví dụ dưới đây chạy trên application thread, trong khi io_context đã có I/O
threads; `serviceExecutor` chạy riêng với I/O context:

```cpp
auto endpoint = ipc::rpc::Endpoint::create(io);
endpoint->connect(driverAddress).get();

auto stub = std::make_shared<ipc::rpc::Stub>(serviceAdapter, serviceExecutor);
endpoint->bind(localServiceId, stub).get();

ipc::rpc::Proxy driver(endpoint, {0, 0});
auto registered = ipc::ControlCodec::decodeAddress(driver.call(
    static_cast<ipc::OperationId>(ipc::DriverOperation::Register),
    ipc::ControlCodec::encodeRegistration({localServiceId, "my-service"})));

// Discovery sẽ dùng Resolve qua Driver, không dùng port hay kết nối trực tiếp.
ipc::rpc::Proxy remote(endpoint, resolvedAddress);
auto bytes = remote.call(operation, encodedArguments, std::chrono::seconds(2));
```

`bind()` chỉ đăng ký dispatch table cục bộ, không quảng bá với Driver. Chưa có
helper typed registration/discovery; ControlCodec + call cung cấp wire operation.
Endpoint không reconnect: session mới cần Endpoint mới và resolve lại proxy.

## Pending calls và deadline

`asyncCall` trả `future<Bytes>`; `call` đợi future. Pending entry lưu destination,
service/operation dự kiến, promise và deadline timer. ID tăng đơn điệu, không tái
sử dụng trong session; sau khi hết dải uint64 không nhận call mới.

Response phải có destination đúng identity, request ID còn pending và khớp
service/operation/source. Error từ Driver source=0 được nhận nếu khớp correlation
và metadata còn lại. Driver là trusted routing boundary, phải kiểm tra/đóng dấu
source dựa trên socket session. Không xem decode thành công là đã xác thực peer.
Response sai metadata hoặc tới muộn bị bỏ, không làm hoàn tất nhầm promise.

Tất cả mutation pending/timer chạy trên Endpoint strand. Response, timeout,
send failure, disconnect và close chỉ hoàn tất mỗi call một lần. Deadline tính
từ khi application submit, bao gồm thời gian chờ strand. Timeout không hủy
implementation đã chạy và không tự retry.

`Error` phân biệt Timeout, Disconnected, Closed, Remote, ResourceLimit,
WouldBlock, InvalidArgument. Remote Error giữ status và payload. Stub chuyển
`invalid_argument` từ adapter thành InvalidRequest, exception khác thành
InternalError, không gửi exception message nội bộ. Reply quá lớn/status sai cũng
trả InternalError nếu còn gửi được. Không gửi được response sẽ đóng session;
client còn lại chờ Driver thông báo hoặc deadline.

## Threading và resource limits

I/O context/thread do process sở hữu. Callback network chỉ enqueue/decode và
dispatch; implementation chạy trên executor của Stub. Caller được phép chờ trên
application thread. `call()` từ thread đang chạy chính I/O context của Endpoint
bị reject bằng WouldBlock trước khi tạo request. Đừng chặn I/O context khác hoặc
service executor cần thiết để hoàn tất chính call đó; guard không giải quyết
vòng gọi đồng bộ A chờ B và B chờ executor A. Chưa mô phỏng Binder reentrancy.

Giới hạn mặc định mỗi Endpoint: 256 pending calls, 4 MiB pending payload,
256 inbound frames chờ strand và 4 MiB inbound frame bytes. Reservation tính cả
submission đã post chưa xử lý. Inbound vượt giới hạn đóng session và hoàn tất
pending bằng ResourceLimit; outbound vượt budget reject call, không đóng session.
Transport có write queue budget riêng; Stub có admission budget riêng.

`unbind()` ngăn request mới tìm thấy service; invocation đã dispatch giữ Stub và
implementation sống để hoàn tất. `close()` idempotent, hoàn tất pending, dừng
connection và bỏ local bindings. Invocation nghiệp vụ đang chạy không bị hủy.
Owner phải close Endpoint, drain công việc business, drain I/O cancellation và
join threads trước khi hủy io_context. Không dùng io.stop để giả lập shutdown
bình thường. Mọi future phải được chờ ở thread không cản progress của executor.

## Phạm vi hiện tại và test

Core hiện xử lý API Request/Response/Error và bootstrap Register response.
Event không được ghép với pending calls, nhưng **chưa có subscription/event
dispatch/Handler adapter**; event chưa đăng ký bị bỏ. Chưa có production Driver
V1, registry/discovery helper, peer-disconnect notification, cancellation RPC,
auto retry hoặc reconnect.

`tests/rpc/rpc_test.cpp` có **router trung tâm dành riêng cho test**: listener,
session identity assignment, Register acknowledgment, forward và lỗi destination.
Nó không phải Driver production và không implement registry ownership/discovery.
Test xác minh Proxy/Stub qua router, caller identity, 120 calls từ nhiều thread,
out-of-order responses, metadata giả/sai, timeout/late response, lỗi service,
oversize reply, budgets, blocking guard, Stub admission, shutdown, connect failure,
bootstrap invalid/timeout và inbound overload. Không có direct connection A-B.

```sh
make rpc ASIO_INCLUDE=/path/to/asio/include
make test ASIO_INCLUDE=/path/to/asio/include
```

Các base cũ `BnInterface`, `BpInterface`, `IBpInterface`, `ICallbackFunc` đã bỏ.
Interface/service drafts cũ còn tham chiếu chúng và chờ thay bằng typed adapters;
không giả vờ các draft đó đã build hay chạy được.

## Kết quả sanitizer trong cloud environment

Build/test thường và ASan/UBSan của RPC đã pass. ThreadSanitizer chạy hết bảy
nhóm test nhưng exit 66 với hai cảnh báo race giữa đọc exception trong catch và
`std::__exception_ptr::exception_ptr::_M_release()` của libstdc++ (GCC 14).
Chưa có kết quả TSan sạch; không suy ra framework không có race.

Cùng loại cảnh báo tái hiện được bằng chương trình chuẩn C++ độc lập, không có
RPC hay Asio: [exception_ptr_tsan.cpp](../diagnostics/exception_ptr_tsan.cpp).
Đây là bằng chứng vấn đề runtime/toolchain cần được phân biệt với code RPC.
Không thêm suppression hoặc đổi assertion để che cảnh báo.

```sh
g++ -std=c++17 -O1 -g -fsanitize=thread -pthread \
  docs/diagnostics/exception_ptr_tsan.cpp -o build/future_tsan_repro
./build/future_tsan_repro
```
