#pragma once

#include "SSocket.h"

class IService : public CSocket {
public:
    IService(asio::io_context& io, int port) : SSocket(io, port) {}
    void transact() = 0;
    void onTransact() = 0;
};