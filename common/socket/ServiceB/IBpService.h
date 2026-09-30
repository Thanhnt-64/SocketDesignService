#pragma once
class IBpServiceB : IBpInterface{
    IBpServiceB(ServiceB mServiceB) {
        mServiceB_ = std::move(mServiceB); 
    }
public:
    void onTransact() {
        switch a:
        case 1:
            mServiceB_.doTask1();
        case 2:
            mServiceB_.doTask2();
    }
private:
    ServiceB mServiceB_;
};