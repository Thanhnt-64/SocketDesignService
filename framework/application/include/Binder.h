#pragma once
#include "Process.h"

namespace ipc::rpc {
// Only Binder constructs a remote handle. Events and calls use the same
// resolved address, even if a provider later re-registers under the same name.
class Remote final {
  public:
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

template<class Interface>
class ServiceStub : public IService {
  public:
    explicit ServiceStub(std::shared_ptr<Interface> service) : service_(std::move(service)) {
        if (!service_)
            throw std::invalid_argument("null service");
    }

  protected:
    const std::shared_ptr<Interface> service_;
};

// Lightweight handle to a single process. It has no socket of its own.
// Api supplies the service id, default name, provider interface and adapters.
class Binder final {
  public:
    explicit Binder(Process& process) : process_(process) {}

    template<class Api>
    void publish(unsigned short port, std::shared_ptr<typename Api::Interface> implementation,
                 const std::string& name = Api::name) const {
        process_.bind(Api::id, std::make_shared<typename Api::Stub>(std::move(implementation)));
        process_.start(port, Api::id, name);
    }

    template<class Api>
    typename Api::Proxy getService(const std::string& name = Api::name) const {
        auto address = process_.resolve(name);
        if (address.service != Api::id)
            throw std::invalid_argument("resolved service has a different API");
        return getPeer<Api>(address.endpoint);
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
    template<class T, class... Args>
    std::shared_ptr<T> makeHandler(Args&&... args) const {
        return process_.makeHandler<T>(std::forward<Args>(args)...);
    }
    void waitForSignal() const { process_.waitForSignal(); }

  private:
    Process& process_;
};
} // namespace ipc::rpc
