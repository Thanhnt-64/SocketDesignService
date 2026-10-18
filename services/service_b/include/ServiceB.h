// ServiceB.h
#pragma once
#include "SSocket.h"
#include "BpServiceB.h"
#include <memory>

class ServiceB : public SSocket {
public:
    ServiceB(boost::asio::io_context& io, int port)
        : SSocket(io, port) {}

    void setProxy(std::shared_ptr<BpServiceB> proxy) { mBp = proxy; }

    void resolveEvent(int event) {
        switch (event) {
            case 1: if (mBp) mBp->callback1(); break;
            case 2: if (mBp) mBp->callback2(); break;
        }
    }

private:
    std::shared_ptr<IBpServiceB> mBp;
};
