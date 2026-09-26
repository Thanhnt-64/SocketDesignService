#include "IADADiagManagerService.h"
#include <vector>
void BnIADADiagManagerService::requestADA(uint8_t* data){
    std::vector<uint8_t> requestData(data, data+3);
    // gọi hàm xử lý thật
    handleRequest(requestData);
}

void BpIADADiagManagerService::requestADA(uint8_t* data){
    std::vector<uint8_t> requestData(data, data+3);
    // serialize và gửi qua socket
    sendToSocket(requestData);
    // nhận response từ socket
    auto response = receiveFromSocket();
    processResponse(response);
}