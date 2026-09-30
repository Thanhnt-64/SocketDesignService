#pragma once

class IBnServiceB : public IInterfaceServiceB{
public:
    // Đoạn này vì A sử dụng IBnB để call và A là socket client lúc này -> nên sử dụng CSocket -> Sửa lại đoạn này xem nhé
    IBnServiceB(std::shared_ptr<IService> mService) {
        mService_ = std::move(mService);
    }
    void doTask1()
    {
        // protocol implement
        mService_.transact();
    }

    void doTask2() {
        // protocol implement
        mService_.transact();
    }
private:
    std::shared_ptr<IService> mService_;
};


