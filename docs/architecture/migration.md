# Sắp xếp repository theo layer

Trạng thái mới nhất: Driver V1 và service A/B đã hoạt động; ADA/RemoteDiag
được lưu dưới docs/archive dạng text. SocketBuffer là alias Bytes. Những ghi chú
và bảng bên dưới mô tả các đợt migration trước, không phải danh sách lỗi hiện tại.

Tài liệu này ghi lại đợt di chuyển thư mục ban đầu. Các base RPC cũ
`BnInterface`, `BpInterface`, `IBpInterface`, `ICallbackFunc` cũng đã được thay bằng
`IService`, `Proxy`, `Stub`, `Endpoint`; xem [rpc.md](rpc.md). Sau đó transport cũ và hai
wrapper `IClientService`/`IServerSocket` đã được thay thế; xem
[transport.md](transport.md) cho trạng thái hiện tại và phạm vi tích hợp còn lại.

## Di chuyển

| Đường dẫn cũ | Đường dẫn mới |
| --- | --- |
| `common/android/inc`, `common/android/src` | `framework/runtime/include`, `framework/runtime/src` |
| `common/android/test/main.cpp` | `examples/looper/main.cpp` |
| `common/android/test/looper_v1_test.cpp` | `tests/runtime/looper_v1_test.cpp` |
| `common/socket/inc/SocketBuffer.h`, `MessageProtocol.*` | `framework/protocol/` |
| `common/socket/inc/Socket.h`, `CSocket.*`, `SSocket.*` | `framework/transport/` |
| Các abstraction Bp/Bn, callback, client/server service trong `common/socket/inc` | `framework/rpc/include/` |
| `common/socket/driver/Driver.*` | `driver/include`, `driver/src` |
| `common/socket/driver/main.cpp` | `examples/driver_demo/main.cpp` |
| `common/socket/ServiceA/Service` | `services/service_a/` |
| `common/socket/ServiceB` proxy/interface headers | `interfaces/service_b/include/` |
| `common/socket/ServiceB/ServiceB.h` | `services/service_b/include/ServiceB.h` |
| `service/ADA/interface` | `interfaces/ada/` |
| `service/RemoteDiag/inteface` | `interfaces/remote_diag/` |
| `doc/common` | `docs/runtime/` |
| `doc/component`, ảnh `out/doc/designDoc/componentSys/componentSys.png` | `docs/domain/` |

Giữ tên lớp và hành vi hiện tại. Chỉ sửa include đường dẫn Handler/Looper cũ
và lỗi hoa/thường `ICallBackFunc.h` để trỏ đúng file hiện hữu.

## Xóa

- `C++Relearn/main.cpp`, `main.exe`: bài tập overload và binary Windows độc lập,
  không được build/source IPC tham chiếu.
- Bốn file rỗng `service/ADA/service/ADADiag{InputMgr,ManagerService}.{h,cpp}`:
  chưa chứa implementation; giữ các interface ADA có nội dung.
- `doc/designDoc/componentSys.plantuml`: file rỗng; giữ PNG nghiệp vụ.
- Hai sơ đồ `common/socket/{classDiagram,layer}.plantuml`: mô tả Bp/Bn/layer
  không còn đúng; thay bằng sơ đồ topology mục tiêu qua Driver.
- Bốn Makefile cũ trong `common`, `common/android`, `common/socket/driver`,
  `common/socket/ServiceA/Service`: thay bằng Makefile gốc cho các target đã
  build được, bỏ target trỏ tới source không tồn tại.
- Gitlink `common/asio`: checkout rỗng, không có `.gitmodules` để khôi phục
  dependency. SHA trước khi bỏ: `55684d42ac00021b4c31ba8571aca414c863ead5`.
  Dependency của demo hiện được truyền bằng `ASIO_INCLUDE`; môi trường cloud
  dùng standalone Asio ngoài checkout, commit
  `12e0ce9e0500bf0f247dbd1ae894272656456079` (tag `asio-1-30-2`).

## Chưa xóa các abstraction còn được tham chiếu

`Socket`, `IClientService`, `IServerSocket`, `IBpInterface` còn liên quan tới
các lớp thử nghiệm. Xóa chúng ngay đòi hỏi đổi inheritance/API, vượt phạm vi
dọn folder. Giữ trong layer hiện tại cho tới bước refactor endpoint/Bp/Bn.

`SSocket` hiện vẫn chứa parsing/dispatch; `SocketBuffer` vẫn chưa khớp API
mà callers sử dụng. Đặt vào layer không có nghĩa các trách nhiệm hoặc lỗi
implementation đã được giải quyết. Chưa đổi standalone Asio sang Boost.Asio.
