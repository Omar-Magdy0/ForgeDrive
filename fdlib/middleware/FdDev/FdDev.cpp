#include "FdDev.h"
#include "Abf.h"
#include "Drv.h"
#include "FdDev.rpc.h"
static_assert(DeviceInfo_size == 72 && DeviceInfo_size + 4 <= ABF_MAX_PAYLOAD);
namespace FdDev {
static const DeviceInfo* deviceInfo;
void Init(const DeviceInfo& info) { deviceInfo = &info; }
}
FDRPC_DEF(FdDev, GetDeviceInfo, (void)arg; ret = *deviceInfo; ret.uid = FdDrv_GetUid(); return Rpc::DispatchSts_Ok;)
