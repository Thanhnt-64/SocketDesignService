#include "Proxy.h"
#include "TcpListener.h"
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>

using namespace ipc;
using namespace ipc::rpc;
using namespace std::chrono_literals;

void check(bool value, const char* text) {
    if (!value)
        throw std::runtime_error(text);
}
template <class T> T await(std::future<T> future) {
    check(future.wait_for(4s) == std::future_status::ready, "future did not complete");
    return future.get();
}
template <class T> T await(std::future<Result<T>> future) {
    check(future.wait_for(4s) == std::future_status::ready, "future did not complete");
    return future.get().value();
}
template <class T>
void expect(std::future<Result<T>> future, ErrorCode code, Status status = Status::Ok) {
    check(future.wait_for(4s) == std::future_status::ready, "error future did not complete");
    const auto result = future.get();
    check(!result.ok() && result.error()->code == code && result.error()->status == status,
          "wrong RPC error");
}

// TEST ONLY central router. Assigns session identities and acknowledges Register.
// Production registry ownership/discovery is deliberately not implemented here.
struct Harness {
    asio::io_context io;
    asio::executor_work_guard<asio::io_context::executor_type> work{io.get_executor()};
    asio::thread_pool services{4};
    asio::strand<asio::io_context::executor_type> router{asio::make_strand(io)};
    TcpListener::Ptr listener;
    std::unordered_map<EndpointId, TcpConnection::Ptr> sessions;
    std::vector<Endpoint::Ptr> endpoints;
    std::vector<std::thread> workers;
    EndpointId allocated = 0;
    EndpointId accepted = 0;
    std::function<bool(const ProtocolMessage&)> intercept;
    bool stopped = false;

    Harness() {
        listener = TcpListener::create(
            io,
            {asio::ip::address_v4::loopback(), 0},
            [this](auto connection) {
                asio::post(router, [this, connection] {
                    if (stopped) {
                        connection->close();
                        return;
                    }
                    sessions.emplace(++accepted, connection);
                    connection->start();
                });
            },
            {[this](auto connection, Bytes bytes) {
                 asio::post(router, [this, connection, bytes = std::move(bytes)] {
                     if (stopped)
                         return;
                     auto message = MessageProtocol::decode(bytes);
                     bool known = false;
                     for (const auto& session : sessions)
                         if (session.second == connection) {
                             message.source = session.first;
                             known = true;
                             break;
                         }
                     if (!known)
                         return;
                     if (intercept && intercept(message))
                         return;
                     forward(message);
                 });
             },
             [this](auto connection, auto) {
                 asio::post(router, [this, connection] {
                     for (auto it = sessions.begin(); it != sessions.end(); ++it)
                         if (it->second == connection) {
                             sessions.erase(it);
                             break;
                         }
                 });
             }});
        listener->start();
        for (int i = 0; i < 2; ++i)
            workers.emplace_back([this] { io.run(); });
    }
    void sendTo(EndpointId socket, const ProtocolMessage& message) {
        auto found = sessions.find(socket);
        if (found != sessions.end())
            found->second->asyncSend(MessageProtocol::encode(message));
    }
    void forward(const ProtocolMessage& message) {
        if (message.type == MessageType::Request && message.destination == 0 &&
            message.service == 0 &&
            message.operation == static_cast<OperationId>(DriverOperation::Register)) {
            const auto registration = ControlCodec::decodeRegistration(message.payload);
            auto reply = message;
            reply.type = MessageType::Response;
            reply.source = 0;
            reply.destination = message.source;
            reply.payload = ControlCodec::encodeAddress({message.source, registration.service});
            sendTo(reply.destination, reply);
            return;
        }
        if (sessions.count(message.destination))
            sendTo(message.destination, message);
        else if (message.type == MessageType::Request) {
            auto error = message;
            error.type = MessageType::Error;
            error.status = Status::NotFound;
            error.destination = message.source;
            error.source = driverEndpoint;
            error.payload.clear();
            sendTo(error.destination, error);
        }
    }
    void configure(std::function<void()> change) {
        auto done = std::make_shared<std::promise<void>>();
        auto future = done->get_future();
        asio::post(router, [change = std::move(change), done] {
            change();
            done->set_value();
        });
        await(std::move(future));
    }
    Endpoint::Ptr client(Limits limits = {}) {
        const auto expected = ++allocated;
        auto endpoint = Endpoint::create(io, limits);
        endpoints.push_back(endpoint);
        await(endpoint->connect(listener->localEndpoint()));
        auto registration =
            ControlCodec::encodeRegistration({7, "service-" + std::to_string(expected)});
        const auto address = ControlCodec::decodeAddress(await(endpoint->asyncCall(
            {0, 0}, static_cast<OperationId>(DriverOperation::Register), std::move(registration))));
        check(address.endpoint == expected && endpoint->identity() == expected,
              "Driver bootstrap did not assign identity");
        return endpoint;
    }
    ~Harness() {
        for (auto& endpoint : endpoints)
            endpoint->close();
        services.join(); // Let running business work finish while I/O is still alive.
        configure([this] {
            stopped = true;
            listener->stop();
            for (auto& session : sessions)
                session.second->close();
        });
        endpoints.clear();
        work.reset();
        for (auto& worker : workers)
            worker.join();
    }
};

struct Service final : IService {
    std::atomic<int> slowCalls{0};
    std::promise<void> entered;
    std::shared_future<void> release;
    Reply invoke(OperationId op, const Bytes& payload, const Context& context) override {
        if (op == 1)
            return {Status::Ok, payload};
        if (op == 2)
            return {Status::Ok, {static_cast<std::uint8_t>(context.caller)}};
        if (op == 3)
            throw std::invalid_argument("malformed business payload");
        if (op == 4)
            throw std::runtime_error("internal detail must not cross wire");
        if (op == 5) {
            ++slowCalls;
            std::this_thread::sleep_for(80ms);
            return {Status::Ok, payload};
        }
        if (op == 6)
            return {Status::Ok, Bytes(FrameCodec::maxWireSize)};
        if (op == 7)
            return {static_cast<Status>(999), {}};
        if (op == 8) {
            entered.set_value();
            release.wait();
            return {Status::Ok, payload};
        }
        return {Status::NotFound, {}};
    }
};
std::shared_ptr<Service> bindService(Harness& h,
                                     const Endpoint::Ptr& endpoint,
                                     ServiceId id = 7,
                                     std::size_t capacity = 512) {
    auto service = std::make_shared<Service>();
    await(endpoint->bind(id, std::make_shared<Stub>(service, h.services.get_executor(), capacity)));
    return service;
}

void callsAndConcurrency() {
    Harness h;
    auto a = h.client(), b = h.client(), c = h.client();
    bindService(h, b);
    Proxy proxy(a, {b->identity(), 7}), other(c, {b->identity(), 7});
    check(proxy.call(1, {0, 255, 3}) == Bytes({0, 255, 3}), "blocking proxy result changed");
    auto first = proxy.asyncCall(2, {}), second = other.asyncCall(2, {});
    check(await(std::move(first)) == Bytes{static_cast<std::uint8_t>(a->identity())},
          "caller A lost");
    check(await(std::move(second)) == Bytes{static_cast<std::uint8_t>(c->identity())},
          "caller C lost");
    std::atomic<int> completed{0};
    std::vector<std::thread> callers;
    for (int thread = 0; thread < 4; ++thread)
        callers.emplace_back([&, thread] {
            for (int i = 0; i < 30; ++i) {
                const Bytes expected{static_cast<std::uint8_t>(thread),
                                     static_cast<std::uint8_t>(i)};
                if (proxy.call(1, expected) == expected)
                    ++completed;
            }
        });
    for (auto& caller : callers)
        caller.join();
    check(completed == 120, "concurrent calls lost/corrupted");
}

void reorderedAndMismatchedResponses() {
    Harness h;
    auto a = h.client(), b = h.client();
    bindService(h, b);
    Proxy proxy(a, {b->identity(), 7});
    auto held = std::make_shared<std::vector<ProtocolMessage>>();
    h.configure([&] {
        h.intercept = [&, held](const ProtocolMessage& message) {
            if (message.type != MessageType::Response)
                return false;
            held->push_back(message);
            if (held->size() == 2) {
                auto wrong = held->at(0);
                wrong.payload = {99};
                wrong.service++;
                h.sendTo(a->identity(), wrong);
                wrong = held->at(0);
                wrong.payload = {99};
                wrong.operation++;
                h.sendTo(a->identity(), wrong);
                wrong = held->at(0);
                wrong.payload = {99};
                wrong.source = 999;
                h.sendTo(a->identity(), wrong);
                wrong = held->at(0);
                wrong.payload = {99};
                wrong.destination = 999;
                h.sendTo(a->identity(), wrong);
                wrong = held->at(0);
                wrong.payload = {99};
                wrong.request += 999;
                h.sendTo(a->identity(), wrong);
                wrong = held->at(0);
                wrong.payload = {99};
                wrong.type = MessageType::Event;
                wrong.request = 0;
                h.sendTo(a->identity(), wrong);
                h.sendTo(a->identity(), held->at(1));
                // First response stays held to prove second can finish independently.
            }
            return true;
        };
    });
    auto first = proxy.asyncCall(1, {1}), second = proxy.asyncCall(1, {2});
    check(await(std::move(second)) == Bytes{2}, "out-of-order second response failed");
    check(first.wait_for(10ms) == std::future_status::timeout,
          "mismatched response completed first call");
    h.configure([&] {
        h.sendTo(a->identity(), held->at(0));
        h.intercept = {};
    });
    check(await(std::move(first)) == Bytes{1}, "first response did not complete");
}

void timeoutsAndErrors() {
    Harness h;
    auto a = h.client(), b = h.client();
    auto service = bindService(h, b);
    Proxy proxy(a, {b->identity(), 7});
    expect(proxy.asyncCall(5, {1}, 10ms), ErrorCode::Timeout);
    check(proxy.call(1, {2}) == Bytes{2}, "late response corrupted next call");
    check(service->slowCalls == 1, "timed out request was retried");
    expect(proxy.asyncCall(999, {}), ErrorCode::Remote, Status::NotFound);
    bool localException = false;
    try {
        proxy.call(999, {});
    } catch (const Error& error) {
        localException = error.code() == ErrorCode::Remote && error.status() == Status::NotFound;
    }
    check(localException, "synchronous call did not raise its error locally");
    expect(proxy.asyncCall(3, {}), ErrorCode::Remote, Status::InvalidRequest);
    expect(proxy.asyncCall(4, {}), ErrorCode::Remote, Status::InternalError);
    expect(proxy.asyncCall(6, {}), ErrorCode::Remote, Status::InternalError);
    expect(proxy.asyncCall(7, {}), ErrorCode::Remote, Status::InternalError);
    expect(a->asyncCall({999, 7}, 1, {}), ErrorCode::Remote, Status::NotFound);
    expect(a->asyncCall({b->identity(), 999}, 1, {}), ErrorCode::Remote, Status::NotFound);
    expect(proxy.asyncCall(1, {}, 0ms), ErrorCode::InvalidArgument);
    expect(proxy.asyncCall(1, {}, std::chrono::milliseconds::max()), ErrorCode::InvalidArgument);
    expect(proxy.asyncCall(1, Bytes(FrameCodec::maxWireSize)), ErrorCode::InvalidArgument);
    await(b->unbind(7));
    expect(proxy.asyncCall(1, {}), ErrorCode::Remote, Status::NotFound);
}

void limitsAndBlockingGuard() {
    Harness h;
    auto a = h.client({1, 64}), b = h.client();
    bindService(h, b);
    Proxy proxy(a, {b->identity(), 7});
    h.configure([&] {
        h.intercept = [](const auto& message) { return message.type == MessageType::Response; };
    });
    auto pending = proxy.asyncCall(1, {1}, 150ms);
    expect(proxy.asyncCall(1, {}), ErrorCode::ResourceLimit);
    expect(std::move(pending), ErrorCode::Timeout);
    expect(proxy.asyncCall(1, Bytes(65)), ErrorCode::ResourceLimit);
    h.configure([&] { h.intercept = {}; });
    check(proxy.call(1, {2}) == Bytes{2}, "pending reservation not released");
    auto done = std::make_shared<std::promise<bool>>();
    auto future = done->get_future();
    asio::post(h.io, [proxy, done] {
        try {
            proxy.call(1, {});
            done->set_value(false);
        } catch (const Error& error) {
            done->set_value(error.code() == ErrorCode::WouldBlock);
        }
    });
    check(await(std::move(future)), "blocking I/O-thread RPC not rejected");
}

void stubAdmission() {
    // Release worker before Harness teardown even when a check fails.
    auto gate = std::make_shared<std::promise<void>>();
    struct Release {
        std::shared_ptr<std::promise<void>> gate;
        ~Release() {
            if (gate)
                gate->set_value();
        }
    };
    Harness h;
    auto a = h.client(), b = h.client();
    auto service = std::make_shared<Service>();
    service->release = gate->get_future().share();
    await(b->bind(7, std::make_shared<Stub>(service, h.services.get_executor(), 1)));
    Release release{gate};
    Proxy proxy(a, {b->identity(), 7});
    auto entered = service->entered.get_future();
    auto blocked = proxy.asyncCall(8, {8});
    await(std::move(entered));
    expect(proxy.asyncCall(1, {}), ErrorCode::Remote, Status::Unavailable);
    gate->set_value();
    release.gate.reset();
    check(await(std::move(blocked)) == Bytes{8}, "admitted request did not finish");
}

void shutdownAndConnectionFailure() {
    Harness h;
    auto a = h.client(), b = h.client(), c = h.client();
    bindService(h, b);
    Proxy proxy(a, {b->identity(), 7});
    h.configure([&] { h.intercept = [](const auto&) { return true; }; });
    auto first = proxy.asyncCall(1, {}), second = proxy.asyncCall(1, {});
    a->close();
    a->close();
    expect(std::move(first), ErrorCode::Closed);
    expect(std::move(second), ErrorCode::Closed);
    expect(proxy.asyncCall(1, {}), ErrorCode::Closed);
    auto disconnected = c->asyncCall({b->identity(), 7}, 1, {});
    h.configure([&] {
        for (auto& session : h.sessions)
            session.second->close();
    });
    expect(std::move(disconnected), ErrorCode::Disconnected);

    asio::ip::tcp::acceptor reserve(h.io, {asio::ip::address_v4::loopback(), 0});
    auto unavailable = reserve.local_endpoint();
    reserve.close();
    auto bad = Endpoint::create(h.io);
    h.endpoints.push_back(bad);
    expect(bad->connect(unavailable), ErrorCode::Disconnected);
}

void bootstrapAndInboundLimits() {
    {
        Harness h;
        auto endpoint = Endpoint::create(h.io);
        h.endpoints.push_back(endpoint);
        await(endpoint->connect(h.listener->localEndpoint()));
        check(endpoint->identity() == 0, "identity assigned before Driver reply");
        expect(endpoint->asyncCall({123, 7}, 1, {}), ErrorCode::InvalidArgument);
        expect(endpoint->asyncCall({0, 0}, static_cast<OperationId>(DriverOperation::Register), {}),
               ErrorCode::InvalidArgument);
        h.configure([&] {
            h.intercept = [&](const ProtocolMessage& request) {
                if (request.destination ||
                    request.operation != static_cast<OperationId>(DriverOperation::Register))
                    return false;
                auto reply = request;
                reply.type = MessageType::Response;
                reply.source = 0;
                reply.destination = request.source;
                reply.payload = ControlCodec::encodeAddress({request.source, 999});
                h.sendTo(reply.destination, reply);
                return true;
            };
        });
        expect(endpoint->asyncCall({0, 0},
                                   static_cast<OperationId>(DriverOperation::Register),
                                   ControlCodec::encodeRegistration({7, "test"})),
               ErrorCode::Disconnected);
        check(endpoint->identity() == 0, "invalid bootstrap reply assigned identity");
    }
    {
        Harness h;
        auto endpoint = Endpoint::create(h.io);
        h.endpoints.push_back(endpoint);
        await(endpoint->connect(h.listener->localEndpoint()));
        h.configure([&] { h.intercept = [](const auto&) { return true; }; });
        expect(endpoint->asyncCall({0, 0},
                                   static_cast<OperationId>(DriverOperation::Register),
                                   ControlCodec::encodeRegistration({7, "test"}),
                                   20ms),
               ErrorCode::Timeout);
        expect(endpoint->asyncCall({0, 0}, 1, {}), ErrorCode::Closed);
    }
    {
        Harness h;
        Limits limits;
        limits.maxInboundBytes = 64;
        auto a = h.client(limits), b = h.client();
        bindService(h, b);
        expect(a->asyncCall({b->identity(), 7}, 1, Bytes(100)), ErrorCode::ResourceLimit);
        expect(a->asyncCall({b->identity(), 7}, 1, {}), ErrorCode::Closed);
    }
}

int main() {
    try {
        callsAndConcurrency();
        std::cout << "PASS shared Proxy/Stub and 120 concurrent calls via central test router\n";
        reorderedAndMismatchedResponses();
        std::cout << "PASS out-of-order and mismatched responses\n";
        timeoutsAndErrors();
        std::cout << "PASS timeout/late response and remote/codec/service errors\n";
        limitsAndBlockingGuard();
        std::cout << "PASS pending budgets and I/O blocking guard\n";
        stubAdmission();
        std::cout << "PASS bounded serialized Stub dispatch\n";
        shutdownAndConnectionFailure();
        std::cout << "PASS shutdown/disconnect/connect failure\n";
        bootstrapAndInboundLimits();
        std::cout << "PASS Driver-assigned identity/bootstrap failure/inbound limits\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
