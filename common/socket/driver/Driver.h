#pragma once
#include "asio.hpp"
#include <memory>
#include <unordered_map>
#include <string>
#include <vector>

struct Session {
    int id;
    std::string serviceName;
    std::shared_ptr<asio::ip::tcp::socket> socket;
};

class Driver {
public:
    Driver(asio::io_context& io, int listenPort);
    void start();

private:
    void startAccept();
    void doRead(std::shared_ptr<Session> session);
    void handleMessage(std::shared_ptr<Session> session, const std::string& msg);
    void registerService(std::shared_ptr<Session> session, const std::string& name);
    void unregisterService(const std::string& name);
    void sendToService(const std::string& serviceName, const std::string& msg);

    asio::io_context& io_;
    asio::ip::tcp::acceptor acceptor_;
    int nextClientId_;
    std::unordered_map<int, std::shared_ptr<Session>> sessions_;
    std::unordered_map<std::string, int> registry_;
};


//  API call: myServiceB.doTask1(); -> trước đó phải có mServiceB = getServiceByName("ServiceB");
// Tầng SSocket trước đó sẽ lưu lại serviceName ứng với object chả hạn (BnInterface type -> class được kế thừa)
// Tiếp đó SSocket sẽ gửi request tới driver process (gửi name) để lấy được serviceID của serivce đó -> rồi trả lại -> từ đó SSocket ứng với objectB sẽ 
// sử dụng ID đó để request cho các lần sau, và driver process cũng chỉ care serviceID để forward thôi
// Để làm được như vậy, thì khi init(), các service phải chủ động register tới driver process
// 1. Tạo 1 map lưu trữ serviceName ứng với class được kế thừa từ BnInterface

