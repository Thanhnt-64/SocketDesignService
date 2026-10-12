#pragma once
#include "SSocket.h"
#include <unique_ptr>

class IServerSocket : public SSocket {
    public:
        IServerSocket(unique_ptr<ICallbackFunc> callback) : callback_(std::move(callback)){}
    private:
        unique_ptr<ICallbackFunc> callback_;
};