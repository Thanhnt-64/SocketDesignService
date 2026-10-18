#ifndef _BP_REMOTEDIAG_SERVICE_H
#define _BP_REMOTEDIAG_SERVICE_H

#include <mySocket.h>

class BpRemoteDiagMgrService {

    BpRemoteDiagMgrService();
    int8_t readDID(uint8_t flag, RemoteDiagData& data);
    int8_t readDynamicDID(uint8_t flag, RemoteDiagData& data);
    int8_t readDTC(uint8_t flag, RemoteDiagData& data);
};


#endif 