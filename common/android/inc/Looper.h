#ifndef __LOOPER__
#define __LOOPER__

class Looper {
private:
    MessageQueue *queue;
    bool running;
    Looper* prepare();
    Looper* myLooper();
    void loop();
    void quit();
};

#endif // __LOOPER__