#pragma once

#include "android/Handler.h"
#include "android/Looper.h"
#include "IService.h"
#include "ServiceAInputMgr.h"
#include "IServiceB.h"
#include <memory>

class ServiceAMgr : public IServerService {
public:
    ServiceAMgr(boost::asio::io_context& io, int port)
        : IServerService(io, port) {
        mInputMgr = std::make_shared<ServiceAInputMgr>(looper);
    }
    
    void onTransact(SocketBuffer& buff); // Sao biết là của service nào

    /*
    ->> Ý tưởng này: onTransact là 1 callback function, 
    Kỹ thuật tương tự handler
    */
    class MyCLient : public IClientService {
        void transact(uint8_t method);
    };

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

    class MyHandler : public Handler {
    public:
        explicit MyHandler(Looper& looper) : Handler(looper) {}
        void handleMessage(const Message& msg) override {
            std::cout << "[ServiceA] handleMessage: what=" << msg.what
                      << " payload=" << msg.payload << "\n";
        }
    };  

    std::shared_ptr<ServiceAInputMgr> getInputMgr() { return mInputMgr; }

    class ServiceB : public IInterfaceServiceB {
    public:
        explicit ServiceB(std::shared_ptr<IService> mService, std::shared_ptr<MyHandler> handler){
            mService_ = std::move(mService);
            handler_ = std::move(handler);
        }
        void callback1() override {
            handler_->sendMessage(1, "callback1");
        }
        void callback2() override {
            handler_->sendMessage(2, "callback2");
        }
    private:
        std::shared_ptr<MyHandler> handler_;
        std::shared_ptr<IService> mService_;
    };
private:
    std::shared_ptr<ServiceAInputMgr> mInputMgr;
    std::shared_ptr<IServiceB> mServiceB;
    std::shared_ptr<IBnServiceB> mServiceBMgr;
    // mServiceBMgr = new IBnServiceB() -> constructor
};


/*
// Đoạn này service phải tự define để sử dụng call tương ứng với từng stub, tự parse data, ví dụ dựa trên id hay gì đó nhé
service.setOnMessageHandler([&service](int clientId, const SocketBuffer& buf) {
        std::cout << "Message from client " << clientId << "\n";
        // chuyển message sang ServiceB
        auto inputMgr = service.getInputMgr();
        ServiceAMgr::StubServiceB stub(inputMgr);
        stub.onSocketMessage(buf);
    });

*/