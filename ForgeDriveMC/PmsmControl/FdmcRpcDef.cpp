#include "Daq.h"
#include "Fdmc.rpc.h"
#include "Rpc.h"
#include "RpcDef.h"
#include "Sys.h"
#define FDMC_DEF(m, op) FDRPC_DEF(Fdmc, m, op)
static constexpr Daq::DaqEntry daqRegistry[] = {
    {Daq::DaqMakeId(DaqStreamId_Pwm, 0), &pwmStream},
    {Daq::DaqMakeId(DaqStreamId_Pwm, DaqPwmId_Cd), &chCd},
    {Daq::DaqMakeId(DaqStreamId_Pwm, DaqPwmId_Cq), &chCq},
    {Daq::DaqMakeId(DaqStreamId_Pwm, DaqPwmId_Vd), &chVd},
    {Daq::DaqMakeId(DaqStreamId_Pwm, DaqPwmId_Vq), &chVq},
    {Daq::DaqMakeId(DaqStreamId_Xmc, 0), &xmcStream},
    {Daq::DaqMakeId(DaqStreamId_Xmc, DaqXmcId_Vbus), &chVbus},
    {Daq::DaqMakeId(DaqStreamId_Xmc, DaqXmcId_Theta), &chTheta},
    {Daq::DaqMakeId(DaqStreamId_Xmc, DaqXmcId_Omega), &chOmega},
};
static const size_t         registrySize = sizeof(daqRegistry) / sizeof(daqRegistry[0]);
static const Daq::DaqEntry* DaqFindEntry(uint16_t id) {
  size_t lo = 0;
  size_t hi = registrySize;
  while (lo < hi) {
    size_t mid = lo + (hi - lo) / 2;
    if (daqRegistry[mid].id == id) return &daqRegistry[mid];
    if (daqRegistry[mid].id < id) lo = mid + 1;
    else hi = mid;
  }
  return nullptr;
}
static_assert(Daq::DaqValidateRegistry(daqRegistry), "Invalid DAQ registry");
FDMC_DEF(SetSetpoint, ret.err = Sys::pmsm1.SetSetpoint(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetSetpoint, (void)arg; ret = Sys::pmsm1.GetSetpoint(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(SetModel, ret.err = Sys::pmsm1.SetModel(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetModel, (void)arg; ret = Sys::pmsm1.GetModel(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(SetControlMode, ret.err = Sys::pmsm1.SetControlMode(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetControlMode, (void)arg; ret = Sys::pmsm1.GetControlMode(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(SetConfigPwm, ret.err = Sys::pmsm1.SetConfigPwm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetConfigPwm, (void)arg; ret = Sys::pmsm1.GetConfigPwm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(SetConfigAnalog, ret.err = Sys::pmsm1.SetConfigAnalog(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetConfigAnalog, (void)arg; ret = Sys::pmsm1.GetConfigAnalog(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(SetPid, ret.err = Sys::pmsm1.SetPid(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetPid, ret = Sys::pmsm1.GetPid(arg.n); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(SetConfigScomm, ret.err = Sys::pmsm1.SetConfigScomm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetConfigScomm, (void)arg; ret = Sys::pmsm1.GetConfigScomm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(ClearFault, (void)arg; ret.err = Sys::pmsm1.ClearFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetFault, (void)arg; ret.fault = Sys::pmsm1.GetFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetMechTele, (void)arg; ret = Sys::pmsm1.GetMechTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetElecTele, (void)arg; ret = Sys::pmsm1.GetElecTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_DEF(GetFocTele, (void)arg; ret = Sys::pmsm1.GetFocTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
DAQ_DEF(GetRegistry, {
  const size_t maxCount = sizeof(ret.daqIds) / sizeof(ret.daqIds[0]);
  ret.daqIds_count      = 0;
  for (size_t i = arg.offset; i < registrySize && ret.daqIds_count < maxCount; ++i) ret.daqIds[ret.daqIds_count++] = daqRegistry[i].id;
  return Rpc::DispatchSts::DispatchSts_Ok;
})
DAQ_DEF(GetStream, {
  const auto* entry = DaqFindEntry(arg.daqId & 0xFF00u);
  if (!entry || !Daq::DaqIsStreamId(entry->id)) {
    ret = {};
    return Rpc::DispatchSts::DispatchSts_Ok;
  }
  ret = *static_cast<const DaqStream*>(entry->desc);
  return Rpc::DispatchSts::DispatchSts_Ok;
})
DAQ_DEF(GetChannel, {
  const auto* entry = DaqFindEntry(arg.daqId);
  if (!entry || !Daq::DaqIsChannelId(entry->id)) {
    ret = {};
    return Rpc::DispatchSts::DispatchSts_Ok;
  }
  ret = *static_cast<const DaqChannel*>(entry->desc);
  return Rpc::DispatchSts::DispatchSts_Ok;
})