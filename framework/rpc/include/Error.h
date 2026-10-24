#pragma once
#include "ProtocolMessage.h"
#include <stdexcept>
#include <system_error>
#include <utility>

namespace ipc::rpc {
enum class ErrorCode {
    Timeout,
    Disconnected,
    Closed,
    Remote,
    ResourceLimit,
    WouldBlock,
    InvalidArgument
};
class Error : public std::runtime_error {
  public:
    Error(ErrorCode code,
          const char* message,
          Status status = Status::Ok,
          std::error_code transport = {},
          Bytes payload = {})
        : std::runtime_error(message), code_(code), status_(status), transport_(transport),
          payload_(std::move(payload)) {
    }
    ErrorCode code() const noexcept {
        return code_;
    }
    Status status() const noexcept {
        return status_;
    }
    std::error_code transport() const noexcept {
        return transport_;
    }
    const Bytes& payload() const noexcept {
        return payload_;
    }

  private:
    ErrorCode code_;
    Status status_;
    std::error_code transport_;
    Bytes payload_;
};
} // namespace ipc::rpc
