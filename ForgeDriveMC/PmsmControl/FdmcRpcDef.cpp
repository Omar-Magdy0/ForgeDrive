#include "Daq.h"
#include "Daq.npb.h"
#include "Fdmc.rpc.h"
#include "Rpc.h"
#include "RpcDef.h"
#include "Sys.h"
#define FDMC_RPCDEF(m, op) FDRPC_DEF(Fdmc, m, op)
constexpr DaqChannel PwmChannels[] = {
    {"Cd", "A", 0.001f, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"Cq", "A", 0.001f, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"Vd", "V", 0.001f, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"Vq", "V", 0.001f, 0.0f, DaqComp_Delta, DaqFormat_Int16},
};
constexpr DaqChannel XmcChannels[] = {
    {"Vbus", "V", 1.0f, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"Theta", "rad", 1.0f, 0.0f, DaqComp_Delta, DaqFormat_Int16},
};
constexpr Daq::StreamInfo Streams[] = {
    {{"PWM"}, PwmChannels},
    {{"XMC"}, XmcChannels},
};
Daq::StreamCodec<Streams, 0, 64> PwmCodec;
Daq::StreamCodec<Streams, 1, 16> XmcCodec;
FDMC_RPCDEF(SetSetpoint, ret.err = Sys::pmsm1.SetSetpoint(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetSetpoint, (void)arg; ret = Sys::pmsm1.GetSetpoint(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetModel, ret.err = Sys::pmsm1.SetModel(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetModel, (void)arg; ret = Sys::pmsm1.GetModel(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetControlMode, ret.err = Sys::pmsm1.SetControlMode(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetControlMode, (void)arg; ret = Sys::pmsm1.GetControlMode(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetConfigPwm, ret.err = Sys::pmsm1.SetConfigPwm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetConfigPwm, (void)arg; ret = Sys::pmsm1.GetConfigPwm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetConfigAnalog, ret.err = Sys::pmsm1.SetConfigAnalog(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetConfigAnalog, (void)arg; ret = Sys::pmsm1.GetConfigAnalog(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetPid, ret.err = Sys::pmsm1.SetPid(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetPid, ret = Sys::pmsm1.GetPid(arg.n); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetConfigScomm, ret.err = Sys::pmsm1.SetConfigScomm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetConfigScomm, (void)arg; ret = Sys::pmsm1.GetConfigScomm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(ClearFault, (void)arg; ret.err = Sys::pmsm1.ClearFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetFault, (void)arg; ret.fault = Sys::pmsm1.GetFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetMechTele, (void)arg; ret = Sys::pmsm1.GetMechTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetElecTele, (void)arg; ret = Sys::pmsm1.GetElecTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetFocTele, (void)arg; ret = Sys::pmsm1.GetFocTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
DAQ_RPCDEF(GetRegistry, (void)arg; ret.streamCount = std::size(Streams); return Rpc::DispatchSts::DispatchSts_Ok;)
DAQ_RPCDEF(GetStream, {
  ret.error      = DaqError_InvalidStream;
  ret.has_stream = false;
  if (Daq::DaqIsValidId(arg.daqId)) {
    const auto s = Daq::DaqGetStreamId(arg.daqId);
    if (s < std::size(Streams)) {
      ret.stream     = Streams[s].desc;
      ret.has_stream = true;
      ret.error      = DaqError_None;
    }
  }
  return Rpc::DispatchSts::DispatchSts_Ok;
})
DAQ_RPCDEF(GetChannel, {
  ret.error       = DaqError_InvalidChannel;
  ret.has_channel = false;
  if (Daq::DaqIsValidId(arg.daqId)) {
    const auto s = Daq::DaqGetStreamId(arg.daqId);
    const auto c = Daq::DaqGetChannelId(arg.daqId);
    if (s < std::size(Streams) && c < Streams[s].desc.channelCount) {
      ret.channel     = Streams[s].channels[c];
      ret.has_channel = true;
      ret.error       = DaqError_None;
    }
  }
  return Rpc::DispatchSts::DispatchSts_Ok;
})