# IpcLog

Thư viện C++17 ghi JSONL bất đồng bộ, queue giới hạn, level, rotate file và
metadata service/module/component/function/line. Chỉ cần standard library và
POSIX threads; không phụ thuộc Asio, protocol hay RPC. Hỗ trợ POSIX, đã kiểm tra
trên Linux; chưa hỗ trợ Windows.

Có thể copy nguyên thư mục `framework/logging` sang project khác.

## Dùng trực tiếp từ source

```cmake
add_subdirectory(third_party/logging)
target_link_libraries(my_app PRIVATE IpcLog::Logging)
```

## Build và install

```sh
cmake -S framework/logging -B build/ipclog -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$PWD/build/ipclog-install"
cmake --build build/ipclog -j2
cmake --install build/ipclog
```

Mặc định build static. Thêm `-DBUILD_SHARED_LIBS=ON` để build shared.
Project khác dùng:

```cmake
find_package(IpcLog 1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE IpcLog::Logging)
```

Truyền `-DCMAKE_PREFIX_PATH=/path/to/ipclog-install` khi configure project đó.
Target tự truyền include path, C++17 và dependency threads.

## API tối thiểu

```cpp
#define IPC_LOG_SERVICE "my_app"
#define IPC_LOG_CLASS "Resolver"
#include <ipc/log/Log.h>

int main() {
    ipc::log::Config config;
    config.service = "my_app";
    config.directory = "logs";
    auto& logger = ipc::log::Logger::instance();
    logger.configure(config); // Trước khi khởi động application threads.
    IPC_LOG_INFO("Found service " << 42);
    const bool ok = logger.flush();
    logger.shutdown(); // Sau khi dừng các thread có thể ghi log.
    return ok ? 0 : 1;
}
```

`IPC_LOG_DIR`, `IPC_LOG_LEVEL`, `IPC_LOG_CONSOLE` ghi đè cấu hình tương ứng.
`configure()` dùng một lần, có thể throw khi cấu hình/file không hợp lệ.
Macro log không throw; queue đầy sẽ drop và tăng `stats().dropped`, writer ghi
summary. `flush()` chờ các record đã nhận, trả false nếu lỗi ghi file; kiểm tra
`stats()` để biết dropped/errors. `shutdown()` kết thúc logger, không restart.
Không gọi flush/shutdown từ callback cần tránh blocking. Khi dùng shared library,
các thành phần trong cùng process nên dùng cùng một bản library để chia sẻ singleton.

Ví dụ consumer độc lập:

```sh
cmake -S framework/logging/examples/consumer -B build/log-consumer \
  -DCMAKE_PREFIX_PATH="$PWD/build/ipclog-install"
cmake --build build/log-consumer -j2
./build/log-consumer/log_consumer
```

File JSONL tương thích Trace Studio (`tools/logview.py` trong repository gốc).
Service mới được nhận diện từ record, không phải khai báo danh sách.
Adapter protocol `MessageLog.h` nằm ở layer protocol, không thuộc thư viện này.
Header cũ `Log.h` vẫn được giữ làm compatibility include.

Kiểm tra đóng gói từ repository gốc: `python3 tests/logging/check_package.py`
(cần CMake và compiler C++17). Test copy riêng thư viện, build static/shared,
install rồi di chuyển prefix, build/run consumer và kiểm tra JSONL; đồng thời
kiểm tra cách dùng `add_subdirectory`.

## Metadata theo file

Đặt `IPC_LOG_SERVICE` và `IPC_LOG_CLASS` trước mọi include trong `.cpp`.
Không define service thì dùng `Config.service`; không define class thì dùng
`"Unknown"`. Function/file/line tự động. Module luôn là `"SocketTest"` trong
macro API. Service override chỉ thay metadata, không thay file output hay singleton.

Các level TRACE/DEBUG/INFO/WARN/ERROR cùng nhận một expression. Với context dùng
`IPC_LOG_INFO_CTX(trace, "Request " << id)`. Nếu một file có nhiều class, dùng
`IPC_LOG_INFO_AS("OtherClass", "Message")` hoặc
`IPC_LOG_INFO_AS_CTX("OtherClass", trace, "Message")`.
Cú pháp cũ `(module, class, message)` cần chuyển sang API mới.
