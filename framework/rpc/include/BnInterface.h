#pragma once
#include "SocketBuffer.h"
#include <string>

class BnInterface {
public:
    virtual ~BnInterface() = default;

    /*
    * Gọi API từ client side
    * request: dữ liệu gửi đi (SocketBuffer)
    * return: dữ liệu trả về (SocketBuffer)
    */
    virtual SocketBuffer callAPI(const SocketBuffer& request) = 0;
};
