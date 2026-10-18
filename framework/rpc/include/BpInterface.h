#pragma once
#include "SocketBuffer.h"
#include <string>

class BpInterface {
public:
    virtual ~BpInterface() = default;

    /*
    * Xử lý response trả về cho client
    */
    virtual void onResponse(const SocketBuffer& response) = 0;

    /*
    * Xử lý event push từ service khác
    */
    virtual void onEvent(const SocketBuffer& event) = 0;

    /*
    * Xử lý request thực tế từ client
    */
    virtual SocketBuffer handleRequest(const SocketBuffer& request) = 0;
};
