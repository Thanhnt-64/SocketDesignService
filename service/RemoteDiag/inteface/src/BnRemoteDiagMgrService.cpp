#include "BnRemoteDiagMgrService.h"

void BnRemoteDiagMgrService::receiveSocket(vector<uint8_t> data){
    int flag = data[0];
    switch flag:
    case READ_DATA_BY_DID:
        readDID(flag, data);
        break;
    case READ_DYNAMIC_DATA:
        readDynamicDID(flag, data);
        break;
    case READ_DTC:
        readDTC(flag, data);
        break;
}