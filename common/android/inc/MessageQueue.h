#ifndef __MESSAGEQUEUE_
#define __MESSAGEQUEUE_
#include <queue>
class MessageQueue {
    std::queue<Message> mQueue;
    std::mutex mtx;
    std::condition_variable cv;

public:
    void enQueue(Message* msg);
    Message* next();
};

#endif //__MESSAGEQUEUE_