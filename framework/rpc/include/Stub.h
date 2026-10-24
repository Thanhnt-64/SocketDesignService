#pragma once
#include "IService.h"
#include <asio.hpp>
#include <atomic>
#include <functional>
#include <memory>

namespace ipc::rpc {
// Owns a generic service adapter and serializes its invocations off the I/O executor.
class Stub : public std::enable_shared_from_this<Stub> {
  public:
    using Completion = std::function<void(Reply)>;
    Stub(std::shared_ptr<IService>, asio::any_io_executor, std::size_t capacity = 64);
    void asyncInvoke(Context, OperationId, Bytes, Completion);

  private:
    std::shared_ptr<IService> service_;
    asio::strand<asio::any_io_executor> executor_;
    const std::size_t capacity_;
    std::atomic<std::size_t> queued_{0};
};
} // namespace ipc::rpc
