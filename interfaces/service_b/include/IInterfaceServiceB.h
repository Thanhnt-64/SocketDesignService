// IServiceB.h
#pragma once
#include "BnInterface.h"
class IInterfaceServiceB : BnInterface{
public:
    virtual void callback1() = 0;
    virtual void callback2() = 0;
};