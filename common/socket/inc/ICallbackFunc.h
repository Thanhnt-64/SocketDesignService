#pragma once

class ICallbackFunc
{
public:
    virtual ~ICallbackFunc() = default;

    virtual void onTransact(const SocketBuffer& buffer) = 0;

    virtual void Transact(const SocketBuffer& buffer) = 0;
};