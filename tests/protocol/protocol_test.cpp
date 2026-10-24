#include "MessageProtocol.h"
#include "ControlCodec.h"
#include <functional>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

using namespace ipc;
void check(bool condition, const char* reason) {
    if (!condition)
        throw std::runtime_error(reason);
}
void rejects(const std::function<void()>& operation) {
    try {
        operation();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("malformed input was accepted");
}
ProtocolMessage sample() {
    ProtocolMessage m;
    m.source = 0x0102030405060708ULL;
    m.destination = 0x1112131415161718ULL;
    m.service = 0x11223344;
    m.operation = 0x55667788;
    m.request = 0x899aabbccddeeff0ULL;
    m.payload = {0, 0xff, 0x7e};
    return m;
}

void goldenWire() {
    // Independent network-order fixture: validates field offsets, widths and length semantics.
    const Bytes golden{0xff, 0xfe, 1,    1,    0,    0,    0,    3,    1,    2,    3,    4,
                       5,    6,    7,    8,    0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18,
                       0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x89, 0x9a, 0xab, 0xbc,
                       0xcd, 0xde, 0xef, 0xf0, 0,    0,    0,    0,    0,    0xff, 0x7e};
    check(MessageProtocol::encode(sample()) == golden, "wire layout/endian changed");
    auto m = MessageProtocol::decode(golden);
    check(m.source == sample().source && m.destination == sample().destination &&
              m.service == sample().service && m.operation == sample().operation &&
              m.request == sample().request && m.payload == sample().payload &&
              m.type == MessageType::Request && m.status == Status::Ok,
          "golden decode mismatch");
    Bytes header(golden.begin(), golden.begin() + FrameCodec::headerSize);
    check(FrameCodec::frameSize(header) == golden.size(), "header-only framing failed");
}

void messageKindsAndIdentity() {
    auto request = sample();
    auto response = request;
    response.type = MessageType::Response;
    std::swap(response.source, response.destination);
    response.payload.clear();
    auto event = response;
    event.type = MessageType::Event;
    event.request = 0;
    event.payload = {0, 0, 255};
    auto error = response;
    error.type = MessageType::Error;
    error.status = Status::NotFound;
    for (const auto& m : {request, response, event, error}) {
        auto wire = MessageProtocol::encode(m);
        check(MessageProtocol::encode(MessageProtocol::decode(wire)) == wire,
              "kind round trip mismatch");
    }
    auto second = request;
    second.request = request.request + 1;
    check(MessageProtocol::decode(MessageProtocol::encode(second)).request == second.request &&
              MessageProtocol::decode(MessageProtocol::encode(response)).request == request.request,
          "out-of-order correlation IDs changed");
    auto otherCaller = request;
    otherCaller.source++;
    check(MessageProtocol::decode(MessageProtocol::encode(otherCaller)).source != request.source,
          "caller identity lost for identical request IDs");
    request.source = request.destination = request.request =
        std::numeric_limits<std::uint64_t>::max();
    request.service = request.operation = std::numeric_limits<std::uint32_t>::max();
    check(MessageProtocol::decode(MessageProtocol::encode(request)).request == request.request,
          "64-bit identity truncated");
}

void malformedFrames() {
    auto good = MessageProtocol::encode(sample());
    for (std::size_t size = 0; size < good.size(); ++size)
        rejects([&] { MessageProtocol::decode(Bytes(good.begin(), good.begin() + size)); });
    auto extra = good;
    extra.push_back(0);
    rejects([&] { MessageProtocol::decode(extra); });
    auto concatenated = good;
    concatenated.insert(concatenated.end(), good.begin(), good.end());
    rejects([&] { MessageProtocol::decode(concatenated); });
    for (auto offset : {0, 1, 2, 3}) {
        auto bad = good;
        bad[offset] = 0;
        rejects([&] { MessageProtocol::decode(bad); });
    }
    auto badLength = good;
    badLength[4] = badLength[5] = badLength[6] = badLength[7] = 0xff;
    rejects([&] { MessageProtocol::decode(badLength); });
    auto badStatus = good;
    badStatus[43] = 255;
    rejects([&] { MessageProtocol::decode(badStatus); });
    auto nonOkRequest = good;
    nonOkRequest[43] = 1;
    rejects([&] { MessageProtocol::decode(nonOkRequest); });
    auto missingId = good;
    for (int i = 32; i < 40; ++i)
        missingId[i] = 0;
    rejects([&] { MessageProtocol::decode(missingId); });
    auto eventId = good;
    eventId[3] = static_cast<std::uint8_t>(MessageType::Event);
    rejects([&] { MessageProtocol::decode(eventId); });
    auto errorOk = good;
    errorOk[3] = static_cast<std::uint8_t>(MessageType::Error);
    rejects([&] { MessageProtocol::decode(errorOk); });
    auto invalid = sample();
    invalid.type = static_cast<MessageType>(255);
    rejects([&] { MessageProtocol::encode(invalid); });
    invalid = sample();
    invalid.status = static_cast<Status>(255);
    rejects([&] { MessageProtocol::encode(invalid); });
    invalid = sample();
    invalid.request = 0;
    rejects([&] { MessageProtocol::encode(invalid); });
    invalid = sample();
    invalid.type = MessageType::Error;
    rejects([&] { MessageProtocol::encode(invalid); });
}

void sizeBoundary() {
    auto m = sample();
    m.payload.resize(FrameCodec::maxWireSize - FrameCodec::headerSize, 0x80);
    auto bytes = MessageProtocol::encode(m);
    check(bytes.size() == FrameCodec::maxWireSize &&
              MessageProtocol::decode(bytes).payload == m.payload,
          "maximum frame failed");
    m.payload.push_back(0);
    rejects([&] { MessageProtocol::encode(m); });
}

void controlPayloads() {
    Registration registration{0x11223344, "ServiceB"};
    const Bytes wire{0x11, 0x22, 0x33, 0x44, 0, 8, 'S', 'e', 'r', 'v', 'i', 'c', 'e', 'B'};
    check(ControlCodec::encodeRegistration(registration) == wire, "registration wire mismatch");
    auto decoded = ControlCodec::decodeRegistration(wire);
    check(decoded.service == registration.service && decoded.name == registration.name,
          "registration lost fields");
    ServiceAddress address{0x0102030405060708ULL, 0x11223344};
    const Bytes addressWire{1, 2, 3, 4, 5, 6, 7, 8, 0x11, 0x22, 0x33, 0x44};
    check(ControlCodec::encodeAddress(address) == addressWire, "address wire mismatch");
    check(ControlCodec::decodeAddress(addressWire).endpoint == address.endpoint &&
              ControlCodec::decodeAddress(addressWire).service == address.service,
          "address decode mismatch");
    check(ControlCodec::decodeServiceId(ControlCodec::encodeServiceId(123)) == 123,
          "unregister payload mismatch");
    auto name = std::string(ControlCodec::maxNameBytes, 'a');
    check(ControlCodec::decodeName(ControlCodec::encodeName(name)) == name, "maximum name failed");
    for (const auto& bad : {std::string{},
                            name + "a",
                            std::string("a\0b", 3),
                            std::string("a b"),
                            std::string("\xff")})
        rejects([&] { ControlCodec::encodeName(bad); });
    for (std::size_t size = 0; size < wire.size(); ++size)
        rejects(
            [&] { ControlCodec::decodeRegistration(Bytes(wire.begin(), wire.begin() + size)); });
    auto extra = wire;
    extra.push_back(0);
    rejects([&] { ControlCodec::decodeRegistration(extra); });
    auto zero = wire;
    zero[0] = zero[1] = zero[2] = zero[3] = 0;
    rejects([&] { ControlCodec::decodeRegistration(zero); });
    rejects([&] { ControlCodec::decodeName({0, 1, 0}); });
    rejects([&] { ControlCodec::encodeRegistration({0, "B"}); });
    rejects([&] { ControlCodec::encodeAddress({0, 7}); });
    rejects([&] { ControlCodec::encodeAddress({7, 0}); });
    rejects([&] { ControlCodec::decodeAddress(Bytes(12)); });
    rejects([&] { ControlCodec::decodeAddress(Bytes(13)); });
    rejects([&] { ControlCodec::decodeServiceId(Bytes(3)); });
    rejects([&] { ControlCodec::decodeServiceId(Bytes(4)); });
    check(ControlCodec::decodeEndpoint(ControlCodec::encodeEndpoint(0x0102030405060708ULL)) ==
              0x0102030405060708ULL,
          "peer identity codec failed");
    rejects([&] { ControlCodec::encodeEndpoint(0); });
    rejects([&] { ControlCodec::decodeEndpoint(Bytes(7)); });
    rejects([&] { ControlCodec::decodeEndpoint(Bytes(8)); });
    // Driver control uses the same envelope, not a second message format.
    ProtocolMessage call;
    call.operation = static_cast<OperationId>(DriverOperation::Register);
    call.request = 1;
    call.payload = wire;
    auto received = MessageProtocol::decode(MessageProtocol::encode(call));
    check(received.destination == driverEndpoint && received.service == driverService &&
              ControlCodec::decodeRegistration(received.payload).name == "ServiceB",
          "control envelope failed");
}

void deterministicMalformedCorpus() {
    std::mt19937 rng(20261018);
    for (int i = 0; i < 4000; ++i) {
        Bytes bytes(rng() % 200);
        for (auto& b : bytes)
            b = static_cast<std::uint8_t>(rng());
        try {
            auto message = MessageProtocol::decode(bytes);
            check(MessageProtocol::encode(message) == bytes, "accepted frame not canonical");
        } catch (const std::invalid_argument&) {
        }
    }
}

int main() {
    try {
        goldenWire();
        std::cout << "PASS golden wire/endian/header framing\n";
        messageKindsAndIdentity();
        std::cout << "PASS message kinds/routing/correlation fields\n";
        malformedFrames();
        std::cout << "PASS malformed/truncated/invalid semantic headers\n";
        sizeBoundary();
        std::cout << "PASS maximum frame size boundary\n";
        controlPayloads();
        std::cout << "PASS Driver control payloads and validation\n";
        deterministicMalformedCorpus();
        std::cout << "PASS 4000 deterministic malformed inputs\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
