#pragma once
#include "Error.h"
#include <variant>
#include <string>

namespace ipc::rpc {
struct Failure {
    ErrorCode code;
    std::string message;
    Status status = Status::Ok;
    std::error_code transport;
    Bytes payload;
    [[noreturn]] void raise() const {
        throw Error(code, message.c_str(), status, transport, payload);
    }
};
// Errors cross threads as plain values, not shared exception_ptr objects.
template <class T> class Result {
  public:
    Result(T value) : state_(std::move(value)) {
    }
    Result(Failure error) : state_(std::move(error)) {
    }
    bool ok() const {
        return std::holds_alternative<T>(state_);
    }
    const Failure* error() const {
        return std::get_if<Failure>(&state_);
    }
    T value() {
        if (auto error = std::get_if<Failure>(&state_))
            error->raise();
        return std::move(std::get<T>(state_));
    }

  private:
    std::variant<T, Failure> state_;
};
template <> class Result<void> {
  public:
    Result() = default;
    Result(Failure error) : state_(std::move(error)) {
    }
    bool ok() const {
        return std::holds_alternative<std::monostate>(state_);
    }
    const Failure* error() const {
        return std::get_if<Failure>(&state_);
    }
    void value() {
        if (auto error = std::get_if<Failure>(&state_))
            error->raise();
    }

  private:
    std::variant<std::monostate, Failure> state_;
};
} // namespace ipc::rpc
