#pragma once

#include "CSocket.h"

class IClientService : public CSocket {
public:
    IClientService(asio::io_context& io, int port) : CSocket(io, port) {}
    void transact(uint8_t method) = 0;
    void onTransact() = 0;
};