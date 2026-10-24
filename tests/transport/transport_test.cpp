#include "TcpListener.h"
#include "MessageProtocol.h"
#include <algorithm>
#include <condition_variable>
#include <future>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

using tcp = asio::ip::tcp;
using ipc::Bytes;
using ipc::TcpConnection;
using namespace std::chrono_literals;

void check(bool value, const char* reason) {
    if (!value)
        throw std::runtime_error(reason);
}

Bytes frame(unsigned id, std::size_t payload = 32) {
    ipc::ProtocolMessage message;
    message.type = ipc::MessageType::Event;
    message.source = 11;
    message.destination = 22;
    message.service = 7;
    message.operation = id;
    message.payload.resize(payload);
    for (std::size_t i = 0; i < payload; ++i)
        message.payload[i] = static_cast<unsigned char>((id + i) % 251);
    return ipc::MessageProtocol::encode(message);
}

struct Signals {
    std::mutex mutex;
    std::condition_variable cv;
    std::vector<Bytes> frames;
    std::vector<TcpConnection::Error> closed;
    std::vector<TcpConnection::Error> sent;
    void received(Bytes bytes) {
        std::lock_guard<std::mutex> lock(mutex);
        frames.push_back(std::move(bytes));
        cv.notify_all();
    }
    void disconnected(TcpConnection::Error ec) {
        std::lock_guard<std::mutex> lock(mutex);
        closed.push_back(ec);
        cv.notify_all();
    }
    void completed(TcpConnection::Error ec) {
        std::lock_guard<std::mutex> lock(mutex);
        sent.push_back(ec);
        cv.notify_all();
    }
    template <class Predicate> void wait(Predicate predicate) {
        std::unique_lock<std::mutex> lock(mutex);
        check(cv.wait_for(lock, 5s, predicate), "timed out waiting for transport callback");
    }
};

struct Server {
    asio::io_context io;
    asio::executor_work_guard<asio::io_context::executor_type> work{io.get_executor()};
    Signals signals;
    std::mutex mutex;
    std::vector<TcpConnection::Ptr> connections;
    bool stopping = false;
    ipc::TcpListener::Ptr listener;
    std::vector<std::thread> workers;

    explicit Server(ipc::TransportLimits limits = {}, bool echo = false) {
        listener = ipc::TcpListener::create(
            io,
            {asio::ip::address_v4::loopback(), 0},
            [this](TcpConnection::Ptr c) {
                std::lock_guard<std::mutex> lock(mutex);
                connections.push_back(c);
                if (stopping)
                    c->close();
                else
                    c->start();
            },
            {[this, echo](TcpConnection::Ptr c, Bytes bytes) {
                 if (echo)
                     c->asyncSend(bytes);
                 signals.received(std::move(bytes));
             },
             [this](TcpConnection::Ptr, TcpConnection::Error ec) { signals.disconnected(ec); }},
            limits);
        listener->start();
        listener->start();
        for (int i = 0; i < 2; ++i)
            workers.emplace_back([this] { io.run(); });
    }
    void own(TcpConnection::Ptr c) {
        std::lock_guard<std::mutex> lock(mutex);
        connections.push_back(std::move(c));
    }
    ~Server() {
        listener->stop();
        listener->stop();
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            for (const auto& c : connections)
                c->close();
        }
        work.reset();
        for (auto& worker : workers)
            worker.join(); // No io.stop(): cancellation must drain.
    }
};

void fragmentationAndCoalescing() {
    Server server;
    asio::io_context io;
    tcp::socket peer(io);
    peer.connect(server.listener->localEndpoint());
    auto first = frame(11), second = frame(22, 0), third = frame(33);
    asio::write(peer, asio::buffer(first.data(), 1));
    // Force partial-header and partial-body reads without relying on TCP write boundaries.
    std::this_thread::sleep_for(20ms);
    asio::write(peer, asio::buffer(first.data() + 1, ipc::FrameCodec::headerSize - 1));
    std::this_thread::sleep_for(20ms);
    Bytes rest(first.begin() + ipc::FrameCodec::headerSize, first.end());
    rest.insert(rest.end(), second.begin(), second.end());
    rest.insert(rest.end(), third.begin(), third.end());
    asio::write(peer, asio::buffer(rest));
    server.signals.wait([&] { return server.signals.frames.size() == 3; });
    std::lock_guard<std::mutex> lock(server.signals.mutex);
    check(server.signals.frames == std::vector<Bytes>{first, second, third},
          "framing changed bytes or boundaries");
}

void concurrentOwnedWrites() {
    Signals clientSignals;
    Server server({}, true);
    auto client = TcpConnection::create(
        server.io,
        {[&](TcpConnection::Ptr, Bytes bytes) { clientSignals.received(std::move(bytes)); },
         [&](TcpConnection::Ptr, TcpConnection::Error ec) { clientSignals.disconnected(ec); }});
    server.own(client);
    std::promise<TcpConnection::Error> connected;
    auto future = connected.get_future();
    client->asyncConnect(server.listener->localEndpoint(),
                         [&](auto ec) { connected.set_value(ec); });
    check(future.wait_for(5s) == std::future_status::ready && !future.get(), "connect failed");
    std::vector<std::thread> senders;
    for (unsigned t = 0; t < 4; ++t)
        senders.emplace_back([&, t] {
            for (unsigned i = 0; i < 40; ++i)
                client->asyncSend(frame(t * 40 + i, 2048),
                                  [&](auto ec) { clientSignals.completed(ec); });
        });
    for (auto& sender : senders)
        sender.join();
    clientSignals.wait(
        [&] { return clientSignals.frames.size() == 160 && clientSignals.sent.size() == 160; });
    {
        std::lock_guard<std::mutex> lock(clientSignals.mutex);
        std::vector<Bytes> expected;
        for (unsigned i = 0; i < 160; ++i)
            expected.push_back(frame(i, 2048));
        std::sort(expected.begin(), expected.end());
        std::sort(clientSignals.frames.begin(), clientSignals.frames.end());
        check(expected == clientSignals.frames, "concurrent frames corrupted, lost or duplicated");
        for (auto ec : clientSignals.sent)
            check(!ec, "write failed");
    }
    client->close();
    client->close();
    clientSignals.wait([&] { return clientSignals.closed.size() == 1; });
    client->asyncSend(frame(1), [&](auto ec) { clientSignals.completed(ec); });
    clientSignals.wait([&] { return clientSignals.sent.size() == 161; });
    std::lock_guard<std::mutex> lock(clientSignals.mutex);
    check(clientSignals.sent.back() == asio::error::not_connected, "send after close not rejected");
}

void protocolEnvelopesOverTransport() {
    Server server;
    asio::io_context io;
    tcp::socket peer(io);
    peer.connect(server.listener->localEndpoint());
    std::vector<Bytes> expected;
    Bytes stream;
    for (auto type : {ipc::MessageType::Request,
                      ipc::MessageType::Response,
                      ipc::MessageType::Event,
                      ipc::MessageType::Error}) {
        ipc::ProtocolMessage message;
        message.type = type;
        message.source = 0x0102030405060708ULL;
        message.destination = 0x1112131415161718ULL;
        message.service = 7;
        message.operation = 8;
        message.request = type == ipc::MessageType::Event ? 0 : 0x899aabbccddeeff0ULL;
        message.status =
            type == ipc::MessageType::Error ? ipc::Status::Unavailable : ipc::Status::Ok;
        message.payload = {0, 0xff};
        auto wire = ipc::MessageProtocol::encode(message);
        expected.push_back(wire);
        stream.insert(stream.end(), wire.begin(), wire.end());
    }
    asio::write(peer, asio::buffer(stream));
    server.signals.wait([&] { return server.signals.frames.size() == expected.size(); });
    std::lock_guard<std::mutex> lock(server.signals.mutex);
    check(server.signals.frames == expected, "transport changed V1 envelopes");
    for (const auto& bytes : server.signals.frames)
        check(ipc::MessageProtocol::decode(bytes).destination == 0x1112131415161718ULL,
              "V1 identity did not survive transport");
}

void badFramesAndDisconnect() {
    ipc::TransportLimits limits;
    limits.maxFrameBytes = 128;
    Server server(limits);
    asio::io_context io;
    std::vector<Bytes> invalid;
    auto magic = frame(1);
    magic[0] = 0;
    invalid.push_back(magic);
    auto version = frame(1);
    version[2] = 2;
    invalid.push_back(version);
    auto oversized = frame(1);
    oversized[4] = 0;
    oversized[5] = 0;
    oversized[6] = 1;
    oversized[7] = 0;
    invalid.push_back(oversized);
    auto partialHeader = frame(1);
    partialHeader.resize(12);
    invalid.push_back(partialHeader);
    auto partialBody = frame(1);
    partialBody.resize(45);
    invalid.push_back(partialBody);
    for (std::size_t i = 0; i < invalid.size(); ++i) {
        tcp::socket peer(io);
        peer.connect(server.listener->localEndpoint());
        asio::write(peer, asio::buffer(invalid[i]));
        peer.shutdown(tcp::socket::shutdown_send);
        server.signals.wait([&] { return server.signals.closed.size() == i + 1; });
    }
    std::lock_guard<std::mutex> lock(server.signals.mutex);
    check(server.signals.frames.empty(), "invalid/incomplete frame was delivered");
    check(server.signals.closed[0] == asio::error::invalid_argument, "bad magic accepted");
    check(server.signals.closed[1] == asio::error::invalid_argument,
          "unsupported version accepted");
    check(server.signals.closed[2] == asio::error::message_size, "oversize limit not enforced");
    check(server.signals.closed[3] == asio::error::eof &&
              server.signals.closed[4] == asio::error::eof,
          "truncated stream did not close");
}

void backpressureAndValidation() {
    Signals results;
    Server server;
    ipc::TransportLimits limits;
    limits.maxQueuedBytes = 64;
    auto client = TcpConnection::create(server.io, {}, limits);
    server.own(client);
    client->asyncConnect(server.listener->localEndpoint(), [client, &results](auto ec) {
        if (ec) {
            results.disconnected(ec);
            return;
        }
        // Same strand callback: none of the posted sends can run before all reservations.
        for (int i = 0; i < 3; ++i)
            client->asyncSend(frame(i, 18), [&results](auto error) { results.completed(error); });
        client->asyncSend(Bytes{0xff}, [&results](auto error) { results.completed(error); });
    });
    results.wait([&] { return results.sent.size() == 4; });
    std::lock_guard<std::mutex> lock(results.mutex);
    check(std::count(results.sent.begin(), results.sent.end(), TcpConnection::Error{}) == 1,
          "expected exactly one admitted send");
    check(std::count(results.sent.begin(), results.sent.end(), asio::error::no_buffer_space) == 2,
          "queue byte bound not enforced before strand admission");
    check(std::count(results.sent.begin(), results.sent.end(), asio::error::invalid_argument) == 1,
          "invalid outgoing frame accepted");
}

void closeWithQueuedWrites() {
    Signals results;
    Server server;
    ipc::TransportLimits limits;
    limits.maxQueuedBytes = 8 * 1024 * 1024;
    auto client = TcpConnection::create(
        server.io,
        {{}, [&results](TcpConnection::Ptr, auto ec) { results.disconnected(ec); }},
        limits);
    server.own(client);
    client->asyncConnect(server.listener->localEndpoint(), [client, &results](auto ec) {
        if (ec) {
            results.disconnected(ec);
            return;
        }
        for (int i = 0; i < 64; ++i)
            client->asyncSend(frame(i, 60000),
                              [&results](auto error) { results.completed(error); });
        client->close();
        client->close();
    });
    results.wait([&] { return results.sent.size() == 64 && results.closed.size() == 1; });
    // All pending operations must complete exactly once; destructor drains cancellation.
}

void failedConnectAndCloseBeforeConnect() {
    asio::io_context io;
    tcp::acceptor reserve(io, {asio::ip::address_v4::loopback(), 0});
    auto endpoint = reserve.local_endpoint();
    reserve.close();
    Signals signals;
    auto client = TcpConnection::create(io, {{}, [&](auto, auto ec) { signals.disconnected(ec); }});
    client->asyncConnect(endpoint, [&](auto ec) { signals.completed(ec); });
    io.run();
    check(signals.sent.size() == 1 && bool(signals.sent[0]) && signals.closed.size() == 1,
          "failed connect did not complete and close once");
    io.restart();
    auto other = TcpConnection::create(io, {{}, [&](auto, auto ec) { signals.disconnected(ec); }});
    other->asyncConnect(endpoint, [&](auto ec) { signals.completed(ec); });
    other->close();
    other->close();
    io.run();
    check(signals.sent.size() == 2 && bool(signals.sent[1]) && signals.closed.size() == 2,
          "close during connect did not complete once");
}

int main() {
    try {
        fragmentationAndCoalescing();
        std::cout << "PASS framing: fragmented, coalesced, empty body\n";
        protocolEnvelopesOverTransport();
        std::cout << "PASS V1 request/response/event/error over TCP\n";
        concurrentOwnedWrites();
        std::cout << "PASS concurrent owned writes and full-duplex echo\n";
        badFramesAndDisconnect();
        std::cout << "PASS malformed, oversized, truncated frames\n";
        backpressureAndValidation();
        std::cout << "PASS queue limits and outgoing validation\n";
        closeWithQueuedWrites();
        std::cout << "PASS shutdown with pending writes\n";
        failedConnectAndCloseBeforeConnect();
        std::cout << "PASS connection failure/cancellation\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
