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


    serviceAMgr.setOnMessageHandler([&service](int clientId, const SocketBuffer& buf) {
        std::cout << "Message from client " << clientId << "\n";
        // chuyển message sang ServiceB
        std::vector<uint8_t> data = buf.data();
        if(data.size() == 0) {
            std::cout << "No data from client " << clientId << "\n";
            return;
        }
        // parse data
        int what = data[0];
        std::string payload = std::string(data.begin() + 1, data.end());
        // send message to ServiceB
        auto inputMgr = serviceAMgr.getInputMgr();
        switch(what) {
            // 2 cây đầu này nhận event thôi k phải func call nên sẽ vứt message vào queue để sử dụng dần
            case 1:
                serviceAMgr.getServiceB()->callback1();
                break;
            case 2:
                serviceAMgr.getServiceB()->callback2();
                break;
            case 3: // cây này là call API luôn chả hạn thì lý thuyết là phải chạy trên 1 thread riêng chứ k phải
            // là vứt vào queue nữa nhỉ
            default:
                std::cout << "Unknown command " << what << "\n";
                break;
        }
    });

    mServiceBMgr->doTask1();
    /*
        Solution 1: tự tạo 1 interface riêng biệt kế thứa service B, ở phía service A, rồi sẽ tự triển khai proxy, stub bằng cách tự call socket api (gửi cho driver)
    */
    return 0;
}

/*
ServiceA : Bn --> Call API -> Bn --> Driver -> Bp (call real API serviceB -> onResponse) -> Driver ....
--> Driver socket sẽ block cho đến khi nhận response từ Bp và return lại cho Bn -> Service
tức là socket client gửi request và block cho đến khi nhận được response. Socket server (service B) sẽ
bị call từ 1 thread socket (B có thể là singleTon) 
How driver know to call Bp --> sử dụng template đoạn này, rồi kết hợp với polyphism


Note: Driver là process riêng rồi nhé

với làm sao để socket tầng dưới là mình bắn cho ai,
mặc định thì socket server sẽ chỉ bắn cho driver, driver cần bóc dữ liệu 1 lượt nữa để có thể get ip, socketfd tương ứng để bắn ngược lại service kia
ý tưởng thiên tài nào, hết AI rồi:))))))
*/