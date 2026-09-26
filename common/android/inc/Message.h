#ifndef __MESSAGE__
#define __MESSAGE__
#include "Handler.h"
class Message {
public: 
    Message(int);
    ~Message();

    Message* obtain();
    Message* obtain(Handler* handler, int what, void obj);
private:
    int what;
    void* obj;
    Handler* mHandler;
};

#endif // __MESSAGE__