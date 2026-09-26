/*

Sử dụng thư viện Asio để tạo thư viện socket
Mỗi service sẽ là 1 socket server lắng nghe event từ các service khác (socket client)
Đồng thời main thread của service cũng là 1 socket client để sử dụng cơ chế callAPI
---> Làm sao service B biết đâu là event, đâu là api call từ service A vì service B cũng là socket server lắng nghe even
---> khi call API chỉ sử dụng 1 kênh chung ntn để khi kết quả trả về cho đúng main thread của service A
---> Trả lời: Vì sử dụng 2 interface khác nhau: Bn, Bp


ServiceA : Bn --> Call API -> Bn --> Driver -> Bp (call real API serviceB -> onResponse) -> Driver ....
--> Driver socket sẽ block cho đến khi nhận response từ Bp và return lại cho Bn -> Service
tức là socket client gửi request và block cho đến khi nhận được response. Socket server (service B) sẽ
bị call từ 1 thread socket (B có thể là singleTon) 
How driver know to call Bp --> sử dụng template đoạn này, rồi kết hợp với polyphism

Trong trường hợp Service
Khi lắng nghe event thì đương nhiên sử dụng looper-messageQueue-Handler rồi
--> lúc này sẽ hiểu sâu hơn về cơ thể sử dụng thread trên looper")))
ThreadPool cho socket Server

*/

// Service A -> requestADA (API) -> socketSend() - block chờ return state --> socketDriver -> socketServer -> BpSocket -> requestADA - service B
// socketServer của service B sẽ listen ....


// Cơ chế event-driven:
// Service A -> register event to Service B --> socketDriver -> Service B save receiver -> when event occured -> notify to service A through driver: socketClient của service B notify tới socketServer của service A
// SocketServer A sẽ call callback func tương ứng.
// Nhưng làm thế nào để socketServer A call được callback đó?
// Lúc này service A sẽ là serverSocket chờ các event, còn service B sẽ là clientSocket chủ đụng gửi data tới (cơ chế để connect tới đúng socket server -> có thể dựa trên port chăng)
// ThreadPool cho socketServer:
// tức là sẽ ntn:

#pragma once
#include "SocketBuffer.h"

class Socket {
    public:
        Socket() = default;
        virtual ~Socket() = default;

        /*
        * connect to server
        */
        virtual bool connect(const std::string& address, int port) = 0;

        /*
        * Send data through socket
        */
        virtual bool send(const SocketBuffer &buffer) = 0;

        /*
        * receive data through socket
        */
        virtual SocketBuffer receive() = 0;

        /*
        * Close socket
        */
        virtual void close() = 0;
};