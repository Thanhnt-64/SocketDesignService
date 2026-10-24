// Independent toolchain diagnostic: no RPC, transport, or Asio code.
// g++ -std=c++17 -O1 -g -fsanitize=thread -pthread exception_ptr_tsan.cpp -o repro
#include <future>
#include <stdexcept>
#include <thread>

struct Error : std::runtime_error {
    int code = 7;
    Error() : std::runtime_error("error") {
    }
};

int main() {
    for (int i = 0; i < 2000; ++i) {
        std::promise<void> promise;
        auto future = promise.get_future();
        std::thread worker([promise = std::move(promise)]() mutable {
            promise.set_exception(std::make_exception_ptr(Error{}));
        });
        try {
            future.get();
        } catch (const Error& error) {
            if (error.code != 7)
                return 1;
        }
        worker.join();
    }
}
