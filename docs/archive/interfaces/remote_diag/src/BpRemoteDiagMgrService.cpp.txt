#include "BpRemoteDiagMgrService.h"


int8_t BpRemoteDiagMgrService::readDID(uint8_t flag, RemoteDiagData& data){
    vector<uint8_t> reqData;
    reqData.push_back(flag);
    for(auto d : data){
        reqData.push_back(std::move(d));
    }
    socketSend(reqData);
}

int8_t BpRemoteDiagMgrService::readDynamicDID(uint8_t flag, RemoteDiagData& data){
    vector<uint8_t> reqData;
    reqData.push_back(flag);
    for(auto d : data){
        reqData.push_back(std::move(d));
    }
    socketSend(reqData);
}


int8_t BpRemoteDiagMgrService::readDTC(uint8_t flag, RemoteDiagData& data){
    vector<uint8_t> reqData;
    reqData.push_back(flag);
    for(auto d : data){
        reqData.push_back(std::move(d));
    }
    socketSend(reqData);
}
