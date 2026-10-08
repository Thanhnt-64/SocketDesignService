#pragma once
#include "SSocket.h"

class IServerSocket : public SSocket {
    public:
        void onTransact(SocketBuffer& buff) = 0;
};