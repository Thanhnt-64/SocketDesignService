#include "ServiceAMgr.h"
#include "ServiceAInputMgr.h"

void ServiceAMgr::MyCLient::transact(uint8_t method) {
    switch (method) {
        case static_cast<uint8_t>(Method::DoTask1):
        {
            SocketBuffer buffer;
            auto method =
                static_cast<uint8_t>(Method::DoTask1);

            buffer.append(&method, sizeof(method));
            doWrite(std::move(buffer));
            break;
        }
        case static_cast<uint8_t>(Method::DoTask2):
        {
            SocketBuffer buffer;
            auto method =
                static_cast<uint8_t>(Method::DoTask1);

            buffer.append(&method, sizeof(method));
            doWrite(std::move(buffer));
            break;
        }
    }
}

int main() {
    Looper looper;
    ServiceAMgr serviceAMgr(looper);
    serviceAMgr.start();
    mServiceBMgr = new (IBnServiceB(this));

  
    mServiceBMgr->doTask1();
    /*
        Solution 1: tự tạo 1 interface riêng biệt kế thứa service B, ở phía service A, rồi sẽ tự triển khai proxy, stub bằng cách tự call socket api (gửi cho driver)
    */
    return 0;
}