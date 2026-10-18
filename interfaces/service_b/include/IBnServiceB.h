#pragma once
#include <vector>
#include "SocketBuffer.h"
#include "BnInterface.h"
enum class Method : uint8_t {
    DoTask1,
    DoTask2
};

class IBnServiceB : public BnInterface, IInterfaceServiceB {
public:
    explicit IBnServiceB(std::shared_ptr<IClientService> service)
        : mService_(std::move(service))
    {
    }

    void doTask1()
    {
        mService_->transact(static_cast<uint8_t>(Method::DoTask1));
    }

    void doTask2()
    {
        mService_->transact(static_cast<uint8_t>(Method::DoTask2));
    }

private:
    std::shared_ptr<IService> mService_;
};
