# File logging và Trace Studio

Logging dùng thư viện chuẩn C++17, không phụ thuộc Asio, RPC, fmt hoặc spdlog.
File là **JSONL UTF-8**, mỗi dòng một record, không ANSI color hoặc dấu phân cách
trang trí. Tool trình bày thành bảng và gán màu theo service.

## Bắt đầu

```sh
make -j2 all ASIO_INCLUDE=/path/to/asio/include
```

Ở ba terminal, tạo log DEBUG cho luồng IPC:

```sh
IPC_LOG_LEVEL=DEBUG ./build/driver 9000
IPC_LOG_LEVEL=DEBUG ./build/service_b 9000
IPC_LOG_LEVEL=DEBUG ./build/service_a 9000
```

Mỗi process tự ghi file riêng trong `logs/`, ví dụ
`driver-4321-<run-id>.jsonl`, `service_a-4322-<run-id>.jsonl`.
Tên process/PID/run-id tránh các process ghi lẫn vào cùng file.
Stdout `READY`, `PASS`, `COUNT` vẫn được giữ để script/test hoạt động như trước.

Mở tool (chỉ cần Python, không cần npm hoặc cài web framework):

```sh
python3 tools/logview.py serve logs --port 8765
```

Mở địa chỉ HTTP mà chương trình in ra trong browser local.
Server mặc định bind `127.0.0.1`, đọc thư mục được chỉ định. Nút **Clear logs**
xóa nội dung file log trong thư mục đó qua POST; không có analytics hay request
ra dịch vụ ngoài. `--host` chỉ dành cho trường
hợp bạn chủ động cấu hình truy cập mạng phù hợp; tool không có authentication.

![Trace Studio](../images/logview.png)

## Giao diện

- Chọn nhiều **service**; các lựa chọn trong cùng nhóm là OR,
  với các filter khác là AND. Không chọn mục nào nghĩa là tất cả.
- Mỗi service có màu riêng mặc định; click swatch để đổi, lưu trong localStorage.
  Màu chỉ áp dụng ở viewer, không được ghi thành escape code trong log file.
- Search literal không phân biệt hoa/thường trong message/location/IDs và các
  field của record. Kết quả được highlight bằng text nodes, không render log như HTML.
- Filter level, caller endpoint, request ID, thời gian. Raw timestamps là UTC;
  bảng/thời gian nhập filter hiển thị theo timezone của browser.
- Click dòng mở inspector: timestamp, class/function/file/line, PID/TID, routing
  IDs, raw JSON và byte offset trong file. Có nút copy JSON.
- Click `caller / req` hoặc **Filter caller + request** để bỏ filter service
  và xem cùng correlation qua nhiều process. ID 64-bit lưu dạng string để JS
  không làm tròn. Pair chỉ unique trong vòng đời một Driver; khi trộn nhiều run/Driver phải
  giới hạn time range để tránh gộp các ID được dùng lại. Nút filter giữ time range
  hiện tại. First Register có caller=0 trước khi Driver cấp identity;
  cần xem log bootstrap riêng (không bật nút trace cho caller=0). Event request=0 không phải một RPC transaction.
- **Live/Pause**, tự cuộn tùy chọn; follow qua append, rename/rotation và truncate.
  Index giữ phần JSONL chưa có newline tới khi writer hoàn tất dòng.
- **Open files** đọc nhiều file local trong browser, không upload lên server.
  Import tối đa 40 MiB; hỗ trợ cùng filter/search/color/export. File lớn hơn nên
  dùng server đọc thư mục. **Return to live files** quay lại theo dõi directory.
- **Export filtered** tải toàn bộ kết quả đang được index và khớp filter, không
  chỉ các dòng đang hiển thị. Nên lưu export ngoài thư mục đang theo dõi, tránh
  chính file export được index như một nguồn log mới.
- `/` focus search, `Esc` đóng inspector; có bố cục cho màn hình nhỏ.

## CLI filter và export

```sh
# Chỉ service_b và search một chuỗi; tự có màu theo service khi stdout là TTY.
python3 tools/logview.py show logs --service service_b -q 'token='

# Theo dõi WARN/ERROR mới.
python3 tools/logview.py show logs --min-level WARN --follow

# Trace một API qua nhiều process. Dùng cả caller + request vì ID chỉ unique trong session.
python3 tools/logview.py show logs --caller 2 --request 37

# Export JSONL; --json xuất các kết quả được giữ trong index, không chèn ANSI.
python3 tools/logview.py show logs --service service_b --json > service-b-filtered.jsonl

# Time window, UTC nếu không chỉ định timezone.
python3 tools/logview.py show logs --after '2026-11-24T10:00:00+07:00' \
  --before '2026-11-24T10:30:00+07:00' --color never
```

`--service`, `--level` có thể lặp. `--module` còn hỗ trợ ở CLI để lọc file cũ. Có `--pid`, `--tid`, `--limit`,
`--max-records`, `--max-files`, `--color auto|always|never`. Tên level viết hoa.
Terminal output escape control characters trong imported records để tránh log
chèn terminal command/escape sequence.

## Window và hiệu năng viewer

Đây là tool debug có giới hạn bộ nhớ, không phải database lưu trữ toàn bộ lịch sử.
Server mặc định giữ tối đa 50.000 records trong accounting budget 64 MiB (text
+ ước lượng metadata; RSS thực tế còn có overhead Python), tối đa 256 file và bắt đầu từ 2 MiB cuối mỗi
file lớn. Mỗi lần scan giới hạn 8 MiB, UI poll khoảng một giây, hiển thị 500 dòng
mặc định (tối đa 5.000). Notice hiển thị khi đang index, có dữ liệu cũ ngoài window,
file prefix bị bỏ qua, file quá nhiều hoặc dòng sai định dạng. Không diễn giải
"không tìm thấy" là record chắc chắn chưa từng tồn tại ngoài window đó.

Đọc từ đầu file và tăng window khi cần search lịch sử:

```sh
python3 tools/logview.py serve logs --tail-bytes 0 --max-records 200000 --max-files 512 --max-index-mib 256
```

CLI mặc định scan từ đầu, giữ tối đa 100.000 records và báo eviction/skipped files
ở stderr. Mỗi record tối đa 128 KiB; dòng quá lớn/malformed bị đếm và bỏ qua.
File symlink trong thư mục theo dõi không được mở. Record partial chờ newline.

## Logger API và format

Main cấu hình logger **trước khi tạo framework objects/I/O threads**:

```cpp
// Đặt trong .cpp, trước mọi include, tránh define trong shared header.
#define IPC_LOG_SERVICE "service_a"
#define IPC_LOG_CLASS "ServiceA"
#include <ipc/log/Log.h>

// Trong hàm startup, trước các thread:
ipc::log::Config config;
config.service = "service_a";
config.directory = "logs";
config.level = ipc::log::Level::Debug;
ipc::log::Logger::instance().configure(config);

IPC_LOG_INFO("Subscribed peer=" << peer);
IPC_LOG_DEBUG_CTX(trace, "Request sent");
```

Các macro TRACE/DEBUG/INFO/WARN/ERROR nhận **một message expression**, hỗ trợ `<<`,
tự chèn function/file/line. `IPC_LOG_SERVICE` gắn tên service vào từng record;
không define (hoặc chuỗi rỗng) thì dùng `Config.service` của process.
`IPC_LOG_CLASS` gắn class/component; không define thì là `"Unknown"`.
Module mặc định `"SocketTest"`, giữ trong JSONL để tương thích; không còn cột/filter
module trên web. Class/component dùng cùng một tag.

Nếu một .cpp có nhiều class, dùng `IPC_LOG_INFO_AS("OtherClass", "message")` để
chỉ định class cho một dòng. Dạng có trace là
`IPC_LOG_INFO_AS_CTX("OtherClass", trace, "message")`.
Cú pháp cũ ba tham số không còn dùng; chuyển
`IPC_LOG_INFO("rpc", "Proxy", "Call")` thành `IPC_LOG_INFO("Call")` với
`#define IPC_LOG_CLASS "Proxy"` đầu file.

Service define chỉ đổi metadata record, không cấu hình lại singleton hay mở file
riêng. Tên file vẫn lấy từ `Config.service` + PID/run-id; nên dùng cùng tên cho
Config và define ở các file của cùng service. Thư viện framework để service
fallback về Config để tái sử dụng trong Driver, A và B.

Field: timestamp UTC milliseconds, time_us (để sắp thứ tự chi tiết hơn), level,
service/module/component/class/function/file/line, PID/TID, sequence, message.
Khi có request context: caller/request/source/destination/service_id/operation
được lưu dạng decimal string. `Context` của RPC thêm callee/service để Stub và
interface adapter log đúng correlation mà không phải đoán destination.
Transport không parse payload/packet để lấy RPC metadata. Không dump raw business
payload mặc định. Các log giá trị số ở A/B là dữ liệu minh họa của demo.

Environment overrides:

| Biến | Mặc định | Ý nghĩa |
| --- | --- | --- |
| `IPC_LOG_DIR` | `logs` | Thư mục output |
| `IPC_LOG_LEVEL` | `INFO` | TRACE/DEBUG/INFO/WARN/ERROR/OFF |
| `IPC_LOG_CONSOLE` | `0` | `1` mirror ra stderr |

DEBUG có packet encode/decode, routing và dispatch. TRACE thêm runtime enqueue/
dispatch. INFO ghi lifecycle/register/subscription; WARN/ERROR ghi failure.
Filter trong viewer không thể khôi phục level đã bị tắt lúc ghi.

## Concurrency, rotation và shutdown

Caller enqueue record; writer thread riêng encode/ghi/flush theo batch. Queue có
4096 slots mặc định; batch đang xử lý có thể giữ thêm một queue-size. Không chờ
file I/O ở hot path sau startup. Macro không evaluate expression khi level tắt
và không throw vào Asio callback. Lazy fallback có thể mở file ở lần log đầu;
để tránh việc đó trên I/O thread, luôn configure ở startup như ví dụ trên.

Config mặc định rotate ở 10 MiB, giữ 5 backups (`.jsonl.1` ... `.jsonl.5`). Rotation
không cắt một record giữa chừng nên một record có thể vượt size target nhỏ được
cấu hình. Run files lịch sử được giữ lại, không tự xóa logs của process/run khác.
Các giới hạn queue/rotation/message có thể cấu hình qua `Config` trước first log.
Message mặc định tối đa 8192 byte, upper bound 16384; thêm `[truncated]` khi cắt,
replace UTF-8 hỏng để file vẫn parse được.

Queue đầy tăng dropped counter và ghi WARN tổng hợp từ writer (sequence=0).
`stats()` cho biết written/dropped/errors; không âm thầm xem dropped là đã ghi.
File/enqueue failure disable logging và báo stderr, không throw ở callback.
`flush()` là blocking barrier, chỉ dùng ở application/shutdown thread; `shutdown()`
drain rồi join writer. Singleton tự shutdown khi process thoát bình thường, sau
các object/thread local trong main. Flush không phải fsync; SIGKILL/crash có thể
mất queue/batch cuối. Level OFF không tạo file hoặc writer.

## Validation

`make test` gồm toàn bộ IPC regression, logger harness và Python viewer tests.
Logger test: nhiều thread, JSON/UTF-8/control characters, 64-bit IDs, rotation,
queue pressure và dropped accounting, lazy macro evaluation, truncate, OFF.
Viewer test: filter, cursor, append/partial/rotate/truncate, malformed input,
eviction, CLI/export, HTTP bounds và static assets.

Browser QA tùy chọn (Playwright + Chromium đã cài, không phải dependency của tool):

```sh
python3 tests/tools/browser_smoke.py
```

QA thực hiện multi-service filter, search, request trace, export download,
color persistence, live pause/resume/rotate, local import, literal HTML safety và
mobile overflow. Logger harness được kiểm tra thêm ASan/UBSan và TSan.

### Clear logs để test lượt mới

Bấm **Clear logs** để **xóa nội dung log trên đĩa**, bao gồm các file rotate và
file ngoài giới hạn index. Đây không phải thao tác ẩn lượt xem: reload trang,
mở lại tool hoặc đổi filter đều không khôi phục được nội dung đã xóa.
Nếu cần giữ một lượt test, Export filtered trước khi clear, lưu ngoài thư mục log.

Tool làm rỗng file tại chỗ, không unlink file đang được service mở. File rỗng vẫn
còn tên; Driver/A/B tiếp tục append log mới bình thường. Chỉ các file log được
nhận diện trong thư mục đang xem bị tác động; không đệ quy thư mục con, không
xóa file khác hay đi theo symlink. Clear áp dụng cho tất cả service/level, không
chỉ các dòng khớp filter. Lỗi xóa được báo trên giao diện, không báo thành công giả.
Các tab khác cập nhật theo lần poll kế tiếp; tab Pause cập nhật khi resume/reload.

Log mới vẫn được ghi nếu service đang chạy, kể cả các record còn chờ trong queue
của process lúc bấm. Dừng service trước nếu muốn thư mục giữ trống hoàn toàn.
Logger giữ chế độ append sau rotate và cập nhật lại bộ đếm dung lượng để tiếp tục
rotate đúng sau clear. Rebuild các binary để nhận cập nhật này.

Với **Open files**, browser không có quyền xóa file gốc nên nút Clear logs bị
vô hiệu hóa; chọn **Return to live files** để xóa log trong thư mục server.

### Bảng log dạng DLT Viewer

Giao diện dùng nền sáng, font monospace và một hàng cho mỗi record:
`# | Time | Level | Service | Class | Function | Line | Message`.
Các cột metadata có độ rộng cố định; Message dùng phần còn lại, có thanh cuộn
ngang khi cửa sổ hẹp. Nội dung dài được rút gọn, xuống dòng hiển thị bằng `↵`.
Click hàng (hoặc focus rồi Enter) để đọc message nguyên bản và metadata ở panel
bên dưới; Raw JSON có thể mở rộng. Di chuột lên Time xem ngày đầy đủ, lên Line
xem source file. Màu vẫn theo module và cho phép tùy chỉnh như trước.
Ảnh giao diện trong tài liệu dùng dữ liệu mẫu từ bài kiểm tra UI.
