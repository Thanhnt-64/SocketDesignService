# Đặc tả kết nối, tìm service và phục hồi IPC

**Trạng thái** — Đã triển khai Phase 1 trên `dev`. Mục 2 mô tả API hiện có.
Các mục 1, 3, 4 và 5 mô tả mục tiêu các giai đoạn tiếp theo. Xem [Driver V1](driver.md), [RPC](rpc.md),
[event](events.md) và [lifecycle](service-lifecycle.md) để đối chiếu hành vi hiện tại.

| Tình huống | Hiện tại | Mục tiêu |
|---|---|---|
| Driver chưa chạy | Khởi động có thể thất bại ngay | Chờ kết nối và đăng ký thành công |
| Register trùng tên | Driver trả `AlreadyExists` | Giữ nguyên và tách chính sách xử lý lỗi |
| Resolve lần đầu thiếu B | Trả `nullptr`, A retry khi NotFound | Trả `nullptr`, A hẹn Handler thử lại |
| API nghiệp vụ lỗi | API nghiệp vụ trả `Result<T>` | `Result<T>` hoặc `Result<void>` |
| B chết sau khi A có Proxy | Có thông báo peer chết | Tự tìm lại B, rebind và khôi phục subscription |
| Driver restart | Endpoint cũ đóng | Tạo phiên mới, đăng ký lại và phục hồi các binding |

## 1. Khởi động và kết nối Driver

Mỗi process chủ động kết nối đến Driver. Framework có thể khởi tạo I/O và
component local trước, chỉ chạy nghiệp vụ sau khi các Stub bắt buộc đã bind
và Driver xác nhận đăng ký. Không chờ mọi service khác cùng sẵn sàng.
Ứng dụng phải dừng được kể cả khi đang chờ Driver lần đầu.

```mermaid
stateDiagram-v2
    [*] --> Connecting
    Connecting --> Registering: TCP connected
    Connecting --> RetryWait: transient failure
    Registering --> RetryWait: transient failure
    Registering --> Failed: duplicate name or invalid config
    Registering --> Ready: registrations confirmed
    Ready --> RetryWait: connection lost
    RetryWait --> Connecting: timer
    Failed --> Connecting: explicit retry
```

Từ mọi trạng thái, `stop()` chuyển sang Stopping rồi Stopped. Chặn request mới,
hủy timer, vô hiệu hóa callback trễ, hoàn tất RPC đang chờ đúng một lần, đóng
phiên và join worker. Không tự reconnect khi chủ động dừng.

- Lỗi kết nối tạm thời được retry vô hạn khi process còn hoạt động. Dùng
  exponential backoff từ 100 ms, nhân đôi, jitter ±20%, chặn tối đa 5 s.
  Reset sau khi Ready. Chỉ một lượt connect hoặc timer chờ tại một thời điểm.
- Nếu Register timeout và kết quả không rõ, đóng phiên rồi tạo Endpoint mới.
  Không gửi lại Register trên phiên có trạng thái chưa xác định.
- Driver giữ đăng ký thành công đầu tiên cho một tên. Từ chối bên đến sau bằng
  `Status::AlreadyExists`, kể cả khi đang phục hồi. Service ID trùng trong cùng
  session cũng bị từ chối. ID của cùng interface có thể xuất hiện ở các phiên khác tên.
- **Chính sách mặc định đề xuất** cho xung đột tên là báo lỗi kèm tên và ID,
  dừng vòng retry tự động và để ứng dụng quyết định thử lại hoặc thoát.
  Không chiếm tên của owner cũ. Cấu hình sai và thiếu quyền cũng phải báo rõ.
  Nếu chỉ đăng ký được một phần, đóng phiên để Driver dọn các tên của phiên đó.

## 2. Tìm service lần đầu và trả lỗi

`getService<Api>()` thực hiện một Resolve đồng bộ và trả `shared_ptr<Proxy>`
hoặc `nullptr` khi thất bại. `tryGetService<Api>()` trả
`Result<std::shared_ptr<typename Api::Proxy>>` và giữ chi tiết lỗi.
Chọn một trong hai API cho mỗi lượt. Không gọi lần thứ hai chỉ để lấy lỗi.

1. Luồng chính của A gọi `tryGetService`. Chỉ `Remote/NotFound` mới hẹn retry.
   Tên sai, sai interface, mất Driver hoặc timeout được báo ra ứng dụng.
2. `DiscoveryHandler` hẹn một message sau 200 ms trên Looper dùng chung.
   Handler đánh thức luồng chính để Resolve. Các Handler khác vẫn xử lý message.
3. Mỗi lần chỉ có một timer hoặc một Resolve. Khi thành công, A chạy nghiệp vụ
   một lần. A kiểm tra tín hiệu dừng trước mỗi lần Resolve và sau khi nhận Proxy.
   Khi dừng trong lúc chờ, A có thể phải chờ timer hiện tại hoặc RPC đang chạy
   kết thúc. Khi Driver mất, kết nối lại và tiếp tục discovery thuộc Phase 2–3.

Các hàm nghiệp vụ của interface, Proxy và implementation dùng cùng chữ ký,
ví dụ `Result<std::int32_t> add(std::int32_t, std::int32_t)`. Kiểm tra
`ok()` trước `value()` vì phiên bản Result hiện tại ném lỗi nếu lấy giá trị thất bại.
Giá trị âm hợp lệ không biểu diễn lỗi.

| Điều kiện | Kết quả dự kiến tại caller |
|---|---|
| Driver mất kết nối đã được phát hiện | `ErrorCode::Disconnected` ngay |
| Proxy đã mất provider và đang rebind | Lỗi unavailable cục bộ, đề xuất thêm `ErrorCode::Unavailable` |
| Driver hoặc Stub trả lỗi | `ErrorCode::Remote` và giữ nguyên `Status` V1 |
| Quá hạn, hết quota, chủ động đóng | `Timeout`, `ResourceLimit`, `Closed` tương ứng |

Không xếp hàng chờ reconnect hoặc replay RPC nghiệp vụ. Timeout không chứng minh
thao tác chưa thực thi. Lỗi trước khi phát hiện mất kết nối vẫn có thể chờ đến deadline.

## 3. Tách phiên Driver và binding của từng provider

| Chủ sở hữu | Giữ qua mất kết nối | Phải làm mới |
|---|---|---|
| Framework local | Địa chỉ Driver, tên, ServiceId và Stub của các API còn publish | TCP, Endpoint, identity và pending calls |
| Proxy theo tên | Tên, ServiceId, object Proxy chung và nhu cầu subscribe | Địa chỉ đích, death recipient, tuyến nhận và token remote |
| Service | Implementation, Manager, Handler, Looper, listener local | Độ tin cậy của cache và dữ liệu nghiệp vụ |
| Provider | Dữ liệu nghiệp vụ còn hợp lệ | Xóa subscriber của phiên cũ, kể cả khi không có PeerDisconnected |

**Driver mất.** Framework local phát hiện lỗi transport, vô hiệu hóa phiên trước
khi thông báo `onDriverDisconnected()` cho listener tùy chọn đăng ký trong process.
Tạo Endpoint mới, bind lại Stub, Register lại và báo `onDriverConnected()` khi
Ready. Không chạy lại phần khởi tạo nghiệp vụ. API đã unpublish không được hồi sinh.

**Chỉ B mất.** A giữ nguyên kết nối Driver. Khi nhận PeerDisconnected, đánh dấu
binding B mất hiệu lực, báo `onBinderDied()` và retry Resolve theo tên qua Driver.
Không tạo thêm vòng retry trong service. Sau khi kiểm tra ServiceId, cập nhật
binding dùng chung, gắn lại `linkToDeath`, phục hồi subscription rồi báo
`onServiceConnected()`. Các provider khác vẫn hoạt động. Proxy từ `getPeer(id)`
chỉ biết ID của caller nên hết hiệu lực khi phiên mất, không tự đoán tên để rebind.

**Chống dữ liệu cũ.** Dùng generation local cho mỗi phiên Driver và revision cho
từng lần bind provider. Khi gửi, lấy Endpoint, generation, revision và địa chỉ
trong cùng một thao tác đồng bộ. Callback, timer, kết quả Resolve và event đã
enqueue phải kiểm tra phiên/binding trước khi cập nhật trạng thái. ID số có thể
lặp lại sau khi Driver restart. Không cần thay đổi wire format V1 cho hai bộ đếm này.

## 4. Phục hồi subscription

Một tuyến nhận cho mỗi nguồn, ServiceId và OperationId. Nếu nhiều Manager
quan tâm cùng signal, service tự phân phối trên Handler/Looper của mình.
Giữ listener local bằng ownership của service. Proxy lưu nhu cầu đăng ký độc lập
với token do B cấp. Đề xuất dùng handle local ổn định để unregister qua nhiều phiên.

- Khi binding mất, xóa token và bỏ event cũ. Sau khi bind lại, cài tuyến nhận
  trước Subscribe, giới hạn buffer event đến sớm và chỉ phát event đúng token mới.
- Unregister khi offline phải xóa nhu cầu local ngay. Nếu phản hồi Subscribe
  đến sau khi hủy, không kích hoạt listener và dọn subscription thừa nếu còn đúng phiên.
- Chỉ khôi phục subscription còn được yêu cầu. Tách retry điều khiển khỏi RPC
  nghiệp vụ. Không tạo subscription trùng khi có nhiều thông báo reconnect.
- Ví dụ đồng hồ tốc độ giữ 85 khi mất kết nối, xe đã lên 100 khi kết nối lại.
  Sau khi subscribe, DisplayService chủ động đọc snapshot tốc độ. Nếu cần nhất quán,
  dùng version nghiệp vụ để snapshot cũ không ghi đè event mới hơn.

## 5. Heartbeat và watchdog — giai đoạn sau

Heartbeat là cơ chế kiểm tra tiến độ định kỳ. Có thể chạy timer trong framework
để gửi ping và chờ pong trên kết nối Driver hiện có. Cần đặc tả operation,
deadline và ngưỡng mất nhịp trước khi triển khai. Một RPC timeout riêng lẻ
không đủ kết luận Driver chết.

Watchdog giám sát từ bên ngoài tiến trình cần theo dõi. Trên Linux ưu tiên
đánh giá systemd với `WatchdogSec=`, `sd_notify("WATCHDOG=1")` và chính sách
restart. Chỉ báo khỏe khi vòng xử lý cần giám sát còn tiến triển. Thread timer
vẫn chạy có thể che việc Looper bị treo. Chỉ cân nhắc daemon riêng nếu cần
giám sát liên service vượt khả năng của systemd. Không phụ thuộc vào Driver
để ra lệnh khởi động lại chính Driver.

BootUpComplete, ApplicationMgr, tích hợp systemd và HandlerThread sẽ review riêng.

## 6. Thứ tự triển khai và tiêu chí nghiệm thu

| Đợt | Phép thử bắt buộc |
|---|---|
| 1. Result và discovery (đã triển khai) | `add(-2,1)` trả thành công -1. A lên trước B nhận null, retry có delay, B lên thì bind đúng một lần. Sai kiểu không retry mãi. Dừng A khi còn timer an toàn. |
| 2. Kết nối và đăng ký | Khởi động khi chưa có Driver, xác nhận nghiệp vụ chưa chạy. Bật Driver thì chạy một lần. Hai process trùng tên, bên sau nhận AlreadyExists và bên trước vẫn phục vụ. |
| 3. Recovery và generation | Restart Driver trong khi RPC đang chạy. Không restart A/B, RPC cũ thất bại đúng một lần, không replay, có thể gọi mới. Ép trùng ID số và kiểm tra callback cũ bị loại. |
| 4. Rebind và subscription | Chỉ restart B, giữ Proxy A, nhận lại event đúng một lần. Hủy khi offline không đăng ký lại. Stop trong backoff không mở socket mới. |

Đo riêng trường hợp provider restart với client sống liên tục. Bài test tạo
client mới sau khi B restart chưa chứng minh Proxy cũ tự phục hồi.
