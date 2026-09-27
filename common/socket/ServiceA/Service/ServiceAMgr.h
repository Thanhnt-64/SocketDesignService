#pragma once

#include "IServiceB.h"
#include "SSocket.h"
#include "ServiceAInputMgr.h"

#include <memory>

class ServiceAMgr : public SSocket {
public:
    ServiceAMgr(boost::asio::io_context& io, int port, Looper& looper)
        : SSocket(io, port) {
        mInputMgr = std::make_shared<ServiceAInputMgr>(looper);
    }

    class StubServiceB {
    public:
        explicit StubServiceB(std::shared_ptr<ServiceAInputMgr> handler)
            : handler_(std::move(handler)) {}

        void onSocketMessage(const SocketBuffer& buf) {
            handler_->sendMessage(deserialize(buf));
        }

    private:
        std::shared_ptr<ServiceAInputMgr> handler_;

        static Message deserialize(const SocketBuffer& buf) {
            const auto& data = buf.data();
            if (data.empty()) {
                return Message{};
            }
            return Message{static_cast<int>(data[0]),
                           std::string(data.begin() + 1, data.end())};
        }
    };

    std::shared_ptr<ServiceAInputMgr> getInputMgr() { return mInputMgr; }

private:
    std::shared_ptr<ServiceAInputMgr> mInputMgr;
};
