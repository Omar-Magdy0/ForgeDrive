#include "FdDev.h"
#include "Abf.h"
#include "Drv.h"
#include "FdDev.rpc.h"
static_assert(DeviceInfo_size == 72 && DeviceInfo_size + 4 <= ABF_MAX_PAYLOAD);
static_assert(static_cast<uint32_t>(CrashField_None) == FdCrashField_None);
static_assert(static_cast<uint32_t>(CrashField_CommonStatus) == FdCrashField_CommonStatus);
static_assert(static_cast<uint32_t>(CrashField_CommonKind) == FdCrashField_CommonKind);
static_assert(static_cast<uint32_t>(CrashField_CommonVersion) == FdCrashField_CommonVersion);
static_assert(static_cast<uint32_t>(CrashField_CommonNativeException) == FdCrashField_CommonNativeException);
static_assert(static_cast<uint32_t>(CrashField_CommonAddressWidth) == FdCrashField_CommonAddressWidth);
static_assert(static_cast<uint32_t>(CrashField_CommonNativeResetStatus) == FdCrashField_CommonNativeResetStatus);
static_assert(static_cast<uint32_t>(CrashField_CommonResetCause) == FdCrashField_CommonResetCause);
static_assert(static_cast<uint32_t>(CrashField_CommonPc) == FdCrashField_CommonPc);
static_assert(static_cast<uint32_t>(CrashField_CommonSp) == FdCrashField_CommonSp);
static_assert(static_cast<uint32_t>(CrashField_CommonFrameAvailable) == FdCrashField_CommonFrameAvailable);
static_assert(static_cast<uint32_t>(CrashField_CommonFrameExtended) == FdCrashField_CommonFrameExtended);
static_assert(static_cast<uint32_t>(CrashField_ArmCfsr) == FdCrashField_ArmCfsr);
static_assert(static_cast<uint32_t>(CrashField_ArmHfsr) == FdCrashField_ArmHfsr);
static_assert(static_cast<uint32_t>(CrashField_ArmExcReturn) == FdCrashField_ArmExcReturn);
static_assert(static_cast<uint32_t>(CrashField_ArmMmfar) == FdCrashField_ArmMmfar);
static_assert(static_cast<uint32_t>(CrashField_ArmBfar) == FdCrashField_ArmBfar);
static_assert(static_cast<uint32_t>(CrashField_ArmMmfarValid) == FdCrashField_ArmMmfarValid);
static_assert(static_cast<uint32_t>(CrashField_ArmBfarValid) == FdCrashField_ArmBfarValid);
static_assert(static_cast<uint32_t>(CrashField_ArmR0) == FdCrashField_ArmR0);
static_assert(static_cast<uint32_t>(CrashField_ArmR1) == FdCrashField_ArmR1);
static_assert(static_cast<uint32_t>(CrashField_ArmR2) == FdCrashField_ArmR2);
static_assert(static_cast<uint32_t>(CrashField_ArmR3) == FdCrashField_ArmR3);
static_assert(static_cast<uint32_t>(CrashField_ArmR12) == FdCrashField_ArmR12);
static_assert(static_cast<uint32_t>(CrashField_ArmLr) == FdCrashField_ArmLr);
static_assert(static_cast<uint32_t>(CrashField_ArmPc) == FdCrashField_ArmPc);
static_assert(static_cast<uint32_t>(CrashField_ArmSp) == FdCrashField_ArmSp);
static_assert(static_cast<uint32_t>(CrashField_ArmXpsr) == FdCrashField_ArmXpsr);
static_assert(static_cast<uint32_t>(CrashField_ArmNmiSource) == FdCrashField_ArmNmiSource);
static_assert(static_cast<uint32_t>(CrashField_RiscvMcause) == FdCrashField_RiscvMcause);
static_assert(static_cast<uint32_t>(CrashField_RiscvMstatus) == FdCrashField_RiscvMstatus);
static_assert(static_cast<uint32_t>(CrashField_RiscvMepc) == FdCrashField_RiscvMepc);
static_assert(static_cast<uint32_t>(CrashField_RiscvMtval) == FdCrashField_RiscvMtval);
static_assert(static_cast<uint32_t>(CrashStatus_NoRecord) == FdCrashStatus_NoRecord);
static_assert(static_cast<uint32_t>(CrashStatus_Valid) == FdCrashStatus_Valid);
static_assert(static_cast<uint32_t>(CrashStatus_Unavailable) == FdCrashStatus_Unavailable);
namespace FdDev {
static const DeviceInfo* deviceInfo;
void Init(const DeviceInfo& info) { deviceInfo = &info; }
}
FDRPC_DEF(FdDev, GetDeviceInfo, (void)arg; ret = *deviceInfo; ret.uid = FdDrv_GetUid(); return Rpc::DispatchSts_Ok;)
FDRPC_DEF(FdDev, GetCrashInfo, {
  ret = CrashFieldValue_init_default;
  FdCrashValue value{};
  if (!FdDrv_GetCrashField(static_cast<FdCrashField>(arg.field), &value)) {
    return Rpc::DispatchSts_Ok;
  }
  switch (value.type) {
  case FdCrashValueType_U64:
    ret.which_value = CrashFieldValue_u64_tag;
    ret.value.u64 = value.u64;
    break;
  case FdCrashValueType_Bool:
    ret.which_value = CrashFieldValue_boolValue_tag;
    ret.value.boolValue = value.boolean;
    break;
  case FdCrashValueType_U32:
    ret.which_value = CrashFieldValue_u32_tag;
    ret.value.u32 = value.u32;
    break;
  case FdCrashValueType_None: break;
  }
  return Rpc::DispatchSts_Ok;
})
FDRPC_DEF(FdDev, ClearCrashInfo, {
  (void)arg;
  FdDrv_ClearCrashInfo();
  ret = {};
  return Rpc::DispatchSts_Ok;
})
