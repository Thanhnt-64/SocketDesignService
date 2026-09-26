#include<vector>
using namespace std;

enum {
    READ_DATA_BY_DID,
    READ_DYNAMIC_DATA,
    READ_DTC
}
class RemoteDiagData {
    uint8_t cmd;
    uint8_t timerValue;
    uint8_t* data;
};