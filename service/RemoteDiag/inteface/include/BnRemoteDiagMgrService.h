#ifndef _BN_REMOTEDIAG_SERVICE_H
#define _BN_REMOTEDIAG_SERVICE_H

#include <mySocket.h>
#include "RemoteDiagData.h"
class BnRemoteDiagMgrService {

    BnRemoteDiagMgrService();
    void receiveSocket(vector<uint8_t> data); // callbackFunc
    int8_t readDID(uint8_t flag, RemoteDiagData& data);
    int8_t readDynamicDID(uint8_t flag, RemoteDiagData& data);
    int8_t readDTC(uint8_t flag, RemoteDiagData& data);
};


#endif 