#ifndef __HANDLER__
#define __HANDLER__
#include "Looper.h"
#include "Message.h"
#include "MessageQueue.h"

class Handler{
public:
    Handler(Looper& looper) : looper(looper);
    void handleMessage();
    Meassage obtainMessage(int what, void *obj);
    void sendMessage(Message* msg);
    void dispatchMessage(Message *msg);

};

#endif // __HANDLER__