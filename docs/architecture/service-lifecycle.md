# Vòng đời component trong service

Thiết kế này dùng ý tưởng Handler và Looper của Android. IPC vẫn là giao thức
TCP của dự án. Mọi lời gọi, phản hồi và sự kiện liên tiến trình đều qua Driver.

```text
                          Service A
Driver → Stub A → ping() ────────────────────────→ pingHandler_   ┐
                                                                  ├→ MessageQueue → Looper
Driver → Proxy B → ServiceBListener::onChanged() → changeHandler_ ┘       (một luồng của A)
```

- Framework quản lý kết nối, luồng I/O, thực thi RPC và định tuyến callback
  theo endpoint, service và operation. Thư mục runtime cung cấp Handler,
  Looper và MessageQueue để service tự khởi tạo.
- Service A truyền cùng `looper_` vào hai Handler. Các callback IPC đưa dữ liệu
  vào hàng đợi, rồi Looper gọi lần lượt từng Handler trên luồng của A.
  Muốn thêm component xử lý tuần tự với chúng, truyền cùng Looper vào constructor.
  Công việc chặn lâu cần được tách ra để tránh làm chậm mọi Handler cùng luồng.
- Service B quản lý subscriber, token và dọn subscriber khi peer mất kết nối.
  B dùng luồng RPC sẵn có, không tạo Looper riêng.

## Hẹn message và tìm service

`Handler::sendMessageDelayed(what, delay, payload)` dùng `steady_clock` và trả
`false` nếu delay âm, quá lớn hoặc queue đang dừng. Message có deadline sớm
hơn đánh thức Looper. Deadline bằng nhau giữ thứ tự thêm vào queue.
`removeMessages(what)` chỉ xóa message đang chờ trên chính Handler đó.
Callback đã bắt đầu vẫn chạy. `quit()` giữ message đã đến hạn và bỏ timer tương lai.

A dùng thêm DiscoveryHandler trên cùng Looper. Khi B chưa đăng ký, Handler
hẹn đánh thức luồng chính sau 200 ms. Xem [đặc tả discovery](recovery.md).

## Đăng ký và dừng

A giữ listener bằng shared_ptr. Proxy giữ weak_ptr và cài tuyến nhận sự kiện
trước khi gửi subscribe. Listener tạm giữ tối đa 64 sự kiện đến sớm và chỉ chuyển
sự kiện đúng token tới Handler. Mỗi phiên có một tuyến cho mỗi bộ ba nguồn,
service và operation. Nếu nhiều component cần cùng sự kiện, listener của A
có thể chuyển tiếp tới nhiều Handler.

Khi dừng, A vô hiệu hóa listener dưới mutex, gỡ tuyến nhận và hủy subscription.
Callback đã bắt đầu sẽ hoàn tất trước khi A đóng hàng đợi hoặc thấy listener
đã dừng. A gọi `quit()`, chờ luồng bằng `join()` rồi mới hủy Handler vì Message
giữ con trỏ tới Handler. Khi A bị kill, Driver báo cho B dọn subscriber.

## Đề xuất chờ review — HandlerThread

Chưa triển khai. Nếu nhiều service lặp lại phần quản lý luồng, cân nhắc thêm
`HandlerThread` vào runtime để đóng gói một thread và một Looper. Service vẫn
sở hữu từng instance và quyết định nhóm Handler nào dùng chung Looper.

Khi review, cần thống nhất thời điểm `start()` và `getLooper()` sẵn sàng,
cách `quitSafely()` từ chối message mới nhưng xử lý hết hàng đợi, và trách nhiệm
`join()` trước khi hủy Handler. Cần kiểm tra cả lỗi khởi động và trường hợp
gọi dừng từ chính luồng Looper.
