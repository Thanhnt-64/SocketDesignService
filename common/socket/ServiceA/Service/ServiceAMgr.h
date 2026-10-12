#pragma once

#include "android/Handler.h"
#include "android/Looper.h"
#include "IService.h"
#include "ServiceAInputMgr.h"
#include "IServiceB.h"
#include <memory>


class ServiceAMgr : public IServerService {
public:
    ServiceAMgr(unique_ptr<ICallbackFunc> callback)
        : IServerService(callback) {
        mInputMgr = std::make_shared<ServiceAInputMgr>(looper);
    }
    /*
    ->> Ý tưởng này: onTransact là 1 callback function, 
    Kỹ thuật tương tự handler
    */

    void registerServiceToServer(uint32_t serviceID, std::unique_ptr<ICallbackFunc> onTransact) {
        registerServiceHandler(serviceID, onTransact);
    }

    class MyCallback : public ICallbackFunc {
        public:
        void onTransact(const SocketBuffer& buffer){}
        void Transact(const SocketBuffer& buffer) {
            /*
                    1st byte: method ID
                    2nd byte: Data
            */
            uint8_t methodID = buffer.data()[0];
            switch (methodID) {
                case 1:
                {
                    doTask1();
                    break;
                }
                case 2:
                {
                    doTas2();
                    break;
                }
            }
        }
    };

    class MyCLient : public IClientService {
        void transact(uint8_t method);
    };

    class StubServiceB : public ICallbackFunc{
    public:
        explicit StubServiceB(std::shared_ptr<ServiceAInputMgr> handler)
            : handler_(std::move(handler)) {}

        void Transact(const SocketBuffer& buffer) {}

        void onTransact(const SocketBuffer& buffer){
            uint8_t methodID = buffer.data()[0];
            switch (methodID) {
                case 1:
                {
                    handler_->sendMessage(signal1);
                    break;
                }
                case 2:
                {
                    handler_->sendMessage(signal2);
                    break;
                }
            }
        }
        

    private:
        std::shared_ptr<ServiceAInputMgr> handler_;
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