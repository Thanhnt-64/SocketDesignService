#ifndef _IADADIAGMGRSERVICE_H
#define _IADADIAGMGRSERVICE_H

#include <vector>


class IADADiagManagerService {
public:
    virtual void requestADA(uint8_t* data) = 0;
    virtual ~IADADiagManagerService() {}
};

class BnIADADiagManagerService : public BnInterface<IADADiagManagerService> {
public:
    void requestADA(uint8_t* data) override;
    virtual transact();
};

class BpIADADiagManagerService : public BpInterface<MIADADiagManagerService> {
public:
    void requestADA(uint8_t* data) override;
};
#endif