#include "Driver.h"
#include "Process.h"
#include "ServiceBApi.h"
#include "ServiceB.h"
#include <iostream>
#include <thread>
using namespace ipc;
using namespace ipc::rpc;
using namespace std::chrono_literals;
void check(bool value, const char* why) {
    if (!value)
        throw std::runtime_error(why);
}
template <class T> T wait(std::future<Result<T>> future) {
    check(future.wait_for(4s) == std::future_status::ready, "RPC hung");
    return future.get().value();
}
template <class T>
void expect(std::future<Result<T>> future, ErrorCode code, Status status = Status::Ok) {
    check(future.wait_for(4s) == std::future_status::ready, "error RPC hung");
    auto result = future.get();
    check(!result.ok() && result.error()->code == code && result.error()->status == status,
          "wrong error result");
}
struct Network {
    asio::io_context io;
    asio::executor_work_guard<asio::io_context::executor_type> work{io.get_executor()};
    Driver::Ptr driver;
    std::thread first, second;
    explicit Network(DriverLimits limits = {})
        : driver(Driver::create(io, {asio::ip::address_v4::loopback(), 0}, limits)) {
        driver->start();
        first = std::thread([this] { io.run(); });
        second = std::thread([this] { io.run(); });
    }
    unsigned short port() const {
        return driver->localEndpoint().port();
    }
    ~Network() {
        driver->stop().get();
        driver.reset();
        work.reset();
        first.join();
        second.join();
    }
};
struct Service final : IService {
    std::promise<void> entered;
    std::shared_future<void> release;
    Reply invoke(OperationId op, const Bytes& payload, const Context& context) override {
        if (op == 1)
            return {Status::Ok, payload};
        if (op == 2)
            return {Status::Ok, ControlCodec::encodeEndpoint(context.caller)};
        if (op == 3) {
            entered.set_value();
            release.wait();
            return {Status::Ok, payload};
        }
        if (op == 4) {
            std::this_thread::sleep_for(120ms);
            return {Status::Ok, payload};
        }
        return {Status::NotFound, {}};
    }
};
std::shared_ptr<Service> bindService(Process& process, ServiceId id) {
    auto service = std::make_shared<Service>();
    process.bind(id, service);
    return service;
}
ProtocolMessage read(asio::ip::tcp::socket& socket) {
    Bytes bytes(FrameCodec::headerSize);
    asio::read(socket, asio::buffer(bytes));
    const auto size = FrameCodec::frameSize(bytes);
    bytes.resize(size);
    asio::read(socket,
               asio::buffer(bytes.data() + FrameCodec::headerSize, size - FrameCodec::headerSize));
    return MessageProtocol::decode(bytes);
}
void write(asio::ip::tcp::socket& socket, const ProtocolMessage& message) {
    auto bytes = MessageProtocol::encode(message);
    asio::write(socket, asio::buffer(bytes));
}
void registryAndRouting() {
    Network net;
    Process a, b;
    bindService(b, 2);
    a.start(net.port(), 1, "a");
    b.start(net.port(), 2, "b");
    const auto address = a.resolve("b");
    check(address.endpoint == b.identity() && address.service == 2, "resolve failed");
    auto remote = a.remote(address), driver = a.remote({0, 0});
    check(remote.call(1, {0, 255, 1}) == Bytes({0, 255, 1}), "production routing failed");
    expect(driver.asyncCall(static_cast<OperationId>(DriverOperation::Register),
                            ControlCodec::encodeRegistration({3, "b"})),
           ErrorCode::Remote,
           Status::AlreadyExists);
    expect(driver.asyncCall(static_cast<OperationId>(DriverOperation::Unregister),
                            ControlCodec::encodeServiceId(2)),
           ErrorCode::Remote,
           Status::PermissionDenied);
    expect(driver.asyncCall(static_cast<OperationId>(DriverOperation::Resolve),
                            ControlCodec::encodeName("missing")),
           ErrorCode::Remote,
           Status::NotFound);
    expect(driver.asyncCall(999, {}), ErrorCode::Remote, Status::NotFound);
    expect(driver.asyncCall(static_cast<OperationId>(DriverOperation::Register), {0}),
           ErrorCode::Remote,
           Status::InvalidRequest);
    auto providerDriver = b.remote({0, 0});
    check(providerDriver
              .call(static_cast<OperationId>(DriverOperation::Unregister),
                    ControlCodec::encodeServiceId(2))
              .empty(),
          "unregister failed");
    expect(remote.asyncCall(1, {}), ErrorCode::Remote, Status::NotFound);
    providerDriver.call(static_cast<OperationId>(DriverOperation::Register),
                        ControlCodec::encodeRegistration({2, "b"}));
    check(remote.call(1, {7}) == Bytes{7}, "registration not reusable");
}
void sourceAndResponseOwnership() {
    Network net;
    Process a, b;
    auto service = bindService(b, 2);
    a.start(net.port(), 1, "a");
    b.start(net.port(), 2, "b");
    asio::io_context io;
    asio::ip::tcp::socket raw(io);
    raw.connect(net.driver->localEndpoint());
    ProtocolMessage registration;
    registration.request = 1;
    registration.operation = static_cast<OperationId>(DriverOperation::Register);
    registration.payload = ControlCodec::encodeRegistration({3, "raw"});
    write(raw, registration);
    const auto rawId = ControlCodec::decodeAddress(read(raw).payload).endpoint;
    ProtocolMessage request;
    request.source = b.identity();
    request.destination = b.identity();
    request.service = 2;
    request.operation = 2;
    request.request = 2;
    write(raw, request);
    check(ControlCodec::decodeEndpoint(read(raw).payload) == rawId,
          "client spoofed source identity");
    auto gate = std::make_shared<std::promise<void>>();
    service->release = gate->get_future().share();
    struct Release {
        std::shared_ptr<std::promise<void>> gate;
        ~Release() {
            if (gate)
                gate->set_value();
        }
    } release{gate};
    auto entered = service->entered.get_future();
    auto pending = a.remote({b.identity(), 2}).asyncCall(3, {42});
    check(entered.wait_for(4s) == std::future_status::ready, "provider did not receive request");
    ProtocolMessage forged;
    forged.type = MessageType::Response;
    forged.source = b.identity();
    forged.destination = a.identity();
    forged.service = 2;
    forged.operation = 3;
    forged.request = 2;
    forged.payload = {99};
    write(raw, forged);
    check(pending.wait_for(30ms) == std::future_status::timeout, "forged reply completed caller");
    gate->set_value();
    release.gate.reset();
    check(wait(std::move(pending)) == Bytes{42}, "genuine reply lost after spoof attempt");
}
void peerFailureAndRouteExpiry() {
    DriverLimits limits;
    limits.routeTimeout = 30ms;
    Network net(limits);
    Process a, b;
    bindService(b, 2);
    a.start(net.port(), 1, "a");
    b.start(net.port(), 2, "b");
    expect(a.remote({b.identity(), 2}).asyncCall(4, {}, 2s),
           ErrorCode::Remote,
           Status::Unavailable);
    // Allow serialized business work to finish; Driver deadlines include service queue time.
    std::this_thread::sleep_for(150ms);
    // Normal requests still work after the delayed response expires at Driver.
    check(wait(a.remote({b.identity(), 2}).asyncCall(1, {4})) == Bytes{4},
          "expired route harmed subsequent request");
    auto gone = std::make_shared<std::promise<EndpointId>>();
    auto future = gone->get_future();
    a.onDisconnect([gone](EndpointId id) { gone->set_value(id); });
    a.onEvent([](const ProtocolMessage&) {}); // Must not replace disconnect handling.
    const auto peer = b.identity();
    b.stop();
    check(future.wait_for(4s) == std::future_status::ready && future.get() == peer,
          "peer cleanup notification missing");
    auto driver = a.remote({0, 0});
    expect(driver.asyncCall(static_cast<OperationId>(DriverOperation::Resolve),
                            ControlCodec::encodeName("b")),
           ErrorCode::Remote,
           Status::NotFound);
}
void eventsAndBackpressure() {
    Network net;
    Process a, b;
    bindService(b, 2);
    a.start(net.port(), 1, "a");
    b.start(net.port(), 2, "b");
    auto value = std::make_shared<std::promise<ProtocolMessage>>();
    auto future = value->get_future();
    a.onEvent([value, provider = b.identity()](const auto& event) {
        if (event.source == provider && event.operation == 10)
            value->set_value(event);
    });
    wait(b.notify({a.identity(), 2}, 10, {0, 255, 3}));
    check(future.wait_for(4s) == std::future_status::ready, "event not delivered");
    auto event = future.get();
    check(event.source == b.identity() && event.payload == Bytes({0, 255, 3}),
          "event identity/payload incorrect");
    a.clearEvents();

    asio::io_context io;
    auto work = asio::make_work_guard(io);
    Limits limits;
    limits.maxQueuedEvents = 1;
    asio::io_context stalled; // Supplied event executor must outlive Endpoint.
    auto slow = Endpoint::create(io, limits);
    std::thread worker([&] { io.run(); });
    struct Cleanup {
        Endpoint::Ptr p;
        asio::executor_work_guard<asio::io_context::executor_type>& w;
        std::thread& t;
        ~Cleanup() {
            p->close();
            w.reset();
            t.join();
        }
    } cleanup{slow, work, worker};
    wait(slow->connect(net.driver->localEndpoint()));
    Proxy control(slow, {0, 0});
    control.call(static_cast<OperationId>(DriverOperation::Register),
                 ControlCodec::encodeRegistration({3, "slow"}));
    wait(slow->setEventHandler(stalled.get_executor(), [](const auto&) {}));
    auto pending = slow->asyncCall({b.identity(), 2}, 4, {}, 2s);
    wait(b.notify({slow->identity(), 2}, 10, {1}));
    wait(b.notify({slow->identity(), 2}, 10, {2}));
    expect(std::move(pending), ErrorCode::ResourceLimit);
    expect(slow->asyncCall({b.identity(), 2}, 1, {}), ErrorCode::Closed);
    stalled.poll(); // Inactive callbacks drain without accessing destroyed consumers.
}
void binderLifecycle() {
    Network net;
    Process client, server;
    client.start(net.port(), 1, "client");
    Binder binder(server);
    auto implementation = demo::b::ServiceB::create(binder);
    binder.publish<demo::b::Api>(net.port(), implementation);
    auto proxy = Binder(client).getService<demo::b::Api>();
    check(proxy != nullptr, "provider lookup failed");
    demo::b::IService& api = *proxy;
    auto negative = api.add(-2, 1);
    check(negative.ok() && negative.value() == -1, "negative value confused with error");
    auto overflow = api.add(INT32_MAX, 1);
    check(!overflow.ok() && overflow.error()->code == ErrorCode::Remote &&
              overflow.error()->status == Status::InvalidRequest, "lost overflow error");
    check(api.add(-2, 5).value() == 3, "interface dispatch failed");
    auto death = std::make_shared<std::promise<void>>();
    auto observed = death->get_future();
    auto canceled = std::make_shared<std::atomic<bool>>(false);
    auto token = proxy->linkToDeath([canceled] { *canceled = true; });
    proxy->unlinkToDeath(token);
    proxy->linkToDeath([death] { death->set_value(); });

    binder.unpublish<demo::b::Api>();
    check(!Binder(client).getService<demo::b::Api>(), "unpublished name still registered");
    auto missing = Binder(client).tryGetService<demo::b::Api>();
    check(!missing.ok() && missing.error()->code == ErrorCode::Remote &&
              missing.error()->status == Status::NotFound, "lost discovery status");
    auto stale = api.add(0, 0);
    check(!stale.ok() && stale.error()->status == Status::NotFound, "stale proxy succeeded");
    binder.publish<demo::b::Api>(net.port(), implementation);
    check(api.add(11, 12).value() == 23, "failed to rebind Stub on same session");
    check(observed.wait_for(0s) != std::future_status::ready, "unpublish reported peer death");
    server.stop();
    check(observed.wait_for(3s) == std::future_status::ready, "death notification missing");
    client.stop();
    auto lookup = Binder(client).tryGetService<demo::b::Api>();
    check(!lookup.ok() && lookup.error()->code == ErrorCode::Closed,
          "closed lookup confused with missing provider");
    auto closed = api.add(1, 2);
    check(!closed.ok() && closed.error()->code == ErrorCode::Closed, "closed proxy succeeded");
    check(!canceled->load(), "unlinked observer ran");
}
void subscriptionOwnershipAndProviderFailure() {
    Network net;
    Process a, b, c;
    auto provider = demo::b::ServiceB::create(Binder(b));

    a.start(net.port(), 1, "a");
    Binder(b).publish<demo::b::Api>(net.port(), provider, "b");
    c.start(net.port(), 3, "c");
    auto invalid = Binder(a).tryGetService<demo::b::Api>("invalid name");
    check(!invalid.ok() && invalid.error()->code == ErrorCode::InvalidArgument,
          "invalid name should not be retried");
    auto wrong = Binder(a).tryGetService<demo::b::Api>("c");
    check(!wrong.ok() && wrong.error()->code == ErrorCode::InvalidArgument,
          "Binder accepted a service with the wrong API");
    auto first = Binder(a).getService<demo::b::Api>("b");
    auto second = Binder(c).getService<demo::b::Api>("b");
    check(first && second, "missing provider");
    struct Listener final : demo::b::IServiceBListener {
        std::promise<demo::b::Event> changed;
        void onChanged(demo::b::Event event) override { changed.set_value(event); }
    };
    auto listener = std::make_shared<Listener>();
    auto received = listener->changed.get_future();
    const auto token = first->registerListener(listener).value();
    check(first->set(-17).value() == -17, "set failed");
    check(received.wait_for(3s) == std::future_status::ready, "typed event not delivered");
    const auto event = received.get();
    check(event.subscription == token && event.value == -17, "incorrect event payload");
    check(first->subscribe().value() == token && first->subscriberCount().value() == 1,
          "duplicate subscription leaked");
    check(!second->unsubscribe(token).value() && first->subscriberCount().value() == 1,
          "other client removed subscription");
    check(first->unregisterListener(token).value() && first->subscriberCount().value() == 0,
          "owner could not unsubscribe");
    second->subscribe().value();
    c.stop();
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (first->subscriberCount().value() != 0) {
        check(std::chrono::steady_clock::now() < deadline, "service did not clean dead subscriber");
        std::this_thread::sleep_for(10ms);
    }

    auto blocking = bindService(b, 9);
    auto control = b.remote({0, 0});
    control.call(static_cast<OperationId>(DriverOperation::Register),
                 ControlCodec::encodeRegistration({9, "blocking"}));
    auto gate = std::make_shared<std::promise<void>>();
    blocking->release = gate->get_future().share();
    struct Release {
        std::shared_ptr<std::promise<void>> gate;
        ~Release() {
            if (gate)
                gate->set_value();
        }
    } release{gate};
    auto entered = blocking->entered.get_future();
    auto pending = a.remote({b.identity(), 9}).asyncCall(3, {}, 2s);
    check(entered.wait_for(4s) == std::future_status::ready, "blocking provider never started");
    b.disconnect();
    expect(std::move(pending), ErrorCode::Remote, Status::Unavailable);
    gate->set_value();
    release.gate.reset();
}
void configurationValidation() {
    asio::io_context io;
    DriverLimits limits;
    limits.routeTimeout = std::chrono::milliseconds::max();
    bool rejected = false;
    try {
        Driver::create(io, {asio::ip::address_v4::loopback(), 0}, limits);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected, "overflowing Driver deadline accepted");
}
int main() {
    try {
        registryAndRouting();
        std::cout << "PASS production registry/routing/ownership/unregister\n";
        sourceAndResponseOwnership();
        std::cout << "PASS source spoofing and forged response rejection\n";
        peerFailureAndRouteExpiry();
        std::cout << "PASS route expiry and peer cleanup notifications\n";
        eventsAndBackpressure();
        std::cout << "PASS production event forwarding and bounded dispatch\n";
        binderLifecycle();
        std::cout << "PASS shared interface, unpublish, rebind and death notifications\n";
        subscriptionOwnershipAndProviderFailure();
        std::cout << "PASS service-owned subscription permissions/cleanup and in-flight provider "
                     "failure\n";
        configurationValidation();
        std::cout << "PASS Driver deadline configuration validation\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
