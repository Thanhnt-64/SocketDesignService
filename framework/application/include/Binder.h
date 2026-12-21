#pragma once
#include "Process.h"

namespace ipc::rpc {
// Adapt the throwing synchronous transport and codecs at the typed API boundary.
template<class F>
auto asResult(F operation) -> Result<decltype(operation())> {
    try {
        return operation();
    } catch (const Error& error) {
        return Failure{error.code(), error.what(), error.status(), error.transport(), error.payload()};
    } catch (const std::invalid_argument& error) {
        return Failure{ErrorCode::InvalidArgument, error.what(), Status::InvalidRequest, {}, {}};
    }
}

template<class T, class Encode>
Reply encodeReply(Result<T> result, Encode encode) {
    if (auto error = result.error()) {
        auto status = error->status;
        if (status == Status::Ok) {
            switch (error->code) {
            case ErrorCode::InvalidArgument:
                status = Status::InvalidRequest;
                break;
            case ErrorCode::Remote:
                status = Status::InternalError;
                break;
            default:
                status = Status::Unavailable;
            }
        }
        return {status, error->payload};
    }
    return {Status::Ok, encode(result.value())};
}

// Only Binder constructs a remote handle. Events and calls use the same
// resolved address, even if a provider later re-registers under the same name.
class Remote final {
  public:
    Process::DeathToken linkToDeath(std::function<void()> handler) const {
        return process_.linkToDeath(address_.endpoint, std::move(handler));
    }
    void unlinkToDeath(Process::DeathToken token) const {
        process_.unlinkToDeath(address_.endpoint, token);
    }
    Bytes call(OperationId op, Bytes payload) const {
        return process_.remote(address_).call(op, std::move(payload));
    }
    void listen(OperationId op, std::function<void(const Bytes&)> handler) const {
        process_.listen(address_.endpoint, address_.service, op, std::move(handler));
    }

  private:
    friend class Binder;
    Remote(Process& process, ServiceAddress address) : process_(process), address_(address) {}
    Process& process_;
    ServiceAddress address_;
};

// A typed proxy exposes the same business methods as its implementation.
template<class Interface>
class ServiceProxy : public Interface {
  public:
    explicit ServiceProxy(Remote remote) : remote_(std::move(remote)) {}
    Process::DeathToken linkToDeath(std::function<void()> handler) const {
        return remote_.linkToDeath(std::move(handler));
    }
    void unlinkToDeath(Process::DeathToken token) const {
        remote_.unlinkToDeath(token);
    }

  protected:
    template<class Operation>
    Bytes transact(Operation op, Bytes payload = {}) const {
        return remote_.call(static_cast<OperationId>(op), std::move(payload));
    }
    void listen(OperationId op, std::function<void(const Bytes&)> handler) const {
        remote_.listen(op, std::move(handler));
    }

  private:
    Remote remote_;
};

// Only the framework can install the caller for a synchronous Stub dispatch.
class CallingContext final {
    template<class> friend class ServiceStub;
    friend class Binder;
    inline static thread_local EndpointId caller_ = 0;
    const EndpointId previous_ = caller_;
    explicit CallingContext(EndpointId caller) { caller_ = caller; }
    ~CallingContext() { caller_ = previous_; }
};

template<class Interface>
class ServiceStub : public IService {
  public:
    explicit ServiceStub(std::shared_ptr<Interface> service) : service_(std::move(service)) {
        if (!service_)
            throw std::invalid_argument("null service");
    }

  protected:
    const std::shared_ptr<Interface> service_;
    virtual Reply onTransact(OperationId, const Bytes&) = 0;

  private:
    Reply invoke(OperationId op, const Bytes& payload, const Context& context) final {
        CallingContext scope(context.caller);
        return onTransact(op, payload);
    }
};

// Lightweight handle to a single process. It has no socket of its own.
// Api supplies the service id, default name, provider interface and adapters.
class Binder final {
  public:
    explicit Binder(Process& process) : process_(process) {}

    template<class Api>
    void publish(unsigned short port, std::shared_ptr<typename Api::Interface> implementation,
                 const std::string& name = Api::name) const {
        process_.publish(port, Api::id, name,
                         std::make_shared<typename Api::Stub>(std::move(implementation)));
    }

    template<class Api>
    void unpublish() const {
        process_.unregisterService(Api::id);
    }
    static EndpointId callingPeer() {
        if (!CallingContext::caller_)
            throw std::logic_error("no active Binder transaction");
        return CallingContext::caller_;
    }

    template<class Api>
    Result<std::shared_ptr<typename Api::Proxy>>
    tryGetService(const std::string& name = Api::name) const {
        return asResult([&] {
            auto address = process_.resolve(name);
            if (address.service != Api::id)
                throw std::invalid_argument("resolved service has a different API");
            return std::make_shared<typename Api::Proxy>(Remote(process_, address));
        });
    }

    template<class Api>
    std::shared_ptr<typename Api::Proxy> getService(const std::string& name = Api::name) const {
        auto result = tryGetService<Api>(name);
        return result.ok() ? result.value() : nullptr;
    }

    // Reverse RPC uses the caller id supplied by the Driver, never a peer socket.
    template<class Api>
    typename Api::Proxy getPeer(EndpointId peer) const {
        return typename Api::Proxy(Remote(process_, {peer, Api::id}));
    }

    template<class Api>
    bool notify(EndpointId peer, OperationId operation, Bytes payload) const {
        return process_.notify({peer, Api::id}, operation, std::move(payload)).get().ok();
    }
    void onDisconnect(std::function<void(EndpointId)> handler) const {
        process_.onDisconnect(std::move(handler));
    }
    bool stopRequested() const { return process_.stopRequested(); }
    void waitForSignal() const { process_.waitForSignal(); }

  private:
    Process& process_;
};
} // namespace ipc::rpc
