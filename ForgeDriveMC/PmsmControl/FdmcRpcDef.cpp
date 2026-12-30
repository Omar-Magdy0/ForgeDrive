#include "Daq.h"
#include "Daq.npb.h"
#include "Fdmc.rpc.h"
#include "Rpc.h"
#include "RpcDef.h"
#include "Sys.h"
#include <algorithm>
#include <type_traits>
#define FDMC_RPCDEF(m, op) FDRPC_DEF(Fdmc, m, if (!Sys::ControlReady()) return Rpc::DispatchSts_InternalErr; op)
FDMC_RPCDEF(SetSetpoint, ret.err = Sys::pmsm1.SetSetpoint(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetSetpoint, (void)arg; ret = Sys::pmsm1.GetSetpoint(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetModel, ret.err = Sys::pmsm1.SetModel(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetModel, (void)arg; ret = Sys::pmsm1.GetModel(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetControlMode, ret.err = Sys::pmsm1.SetControlMode(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetControlMode, (void)arg; ret = Sys::pmsm1.GetControlMode(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetConfigPwm, ret.err = Sys::SetConfigPwm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetConfigPwm, (void)arg; ret = Sys::pmsm1.GetConfigPwm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetConfigAnalog, ret.err = Sys::pmsm1.SetConfigAnalog(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetConfigAnalog, (void)arg; ret = Sys::pmsm1.GetConfigAnalog(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetPid, ret.err = Sys::pmsm1.SetPid(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetPid, ret = Sys::pmsm1.GetPid(arg.type); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(SetConfigScomm, ret.err = Sys::pmsm1.SetConfigScomm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetConfigScomm, (void)arg; ret = Sys::pmsm1.GetConfigScomm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(ClearFault, (void)arg; ret.err = Sys::pmsm1.ClearFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetFault, (void)arg; ret.fault = Sys::pmsm1.GetFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetMechTele, (void)arg; ret = Sys::pmsm1.GetMechTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetElecTele, (void)arg; ret = Sys::pmsm1.GetElecTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDMC_RPCDEF(GetFocTele, (void)arg; ret = Sys::pmsm1.GetFocTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
static PositionSensor InspectPositionSensor() {
  PositionSensor  ret{};
  Fd::AtomicGuard guard;
  const auto&     position = *Sys::pmsm1.position;
  const auto      feedback = position.Read();
  ret.polePairs            = position.PolePairs();
  ret.mechanicalOffset_Q31 = position.MechanicalOffset_Q31();
  ret.electricalOffset_Q15 = position.ElectricalOffset_Q15();
  ret.valid                = feedback.valid;
  ret.referenced           = feedback.referenced;
  ret.aligned              = feedback.aligned;
  ret.speedReady           = feedback.speedReady;
#if defined(FDDRV_PLATFORM_HOST)
  ret.simulated = true;
#endif
  switch (position.GetSource()) {
  case PosDriver::Source::Model: ret.source = PositionSource_Model; break;
  case PosDriver::Source::OpenLoop: ret.source = PositionSource_OpenLoop; break;
#if defined(FDMC_POSITION_Hall)
  case PosDriver::Source::Hall: {
    const auto& cfg      = static_cast<const PosHall&>(position).Settings();
    ret.source           = PositionSource_Hall;
    ret.direction        = cfg.direction;
    ret.delay_us         = cfg.delay_us;
    ret.which_metadata   = PositionSensor_hall_tag;
    auto& hall           = ret.metadata.hall;
    hall.timeout_us      = cfg.timeout_us;
    hall.hallOrder_count = std::size(cfg.hallOrder);
    static_assert(std::extent_v<decltype(cfg.hallOrder)> == std::extent_v<decltype(hall.hallOrder)>);
    std::copy_n(cfg.hallOrder, hall.hallOrder_count, hall.hallOrder);
    break;
  }
#elif defined(FDMC_POSITION_Encoder)
  case PosDriver::Source::Encoder: {
    const auto& cfg             = static_cast<const PosEncoder&>(position).Settings();
    ret.source                  = PositionSource_Encoder;
    ret.direction               = cfg.direction;
    ret.delay_us                = cfg.delay_us;
    ret.which_metadata          = PositionSensor_encoder_tag;
    auto& encoder               = ret.metadata.encoder;
    encoder.countsPerTurn       = cfg.countsPerTurn;
    encoder.maxSpeed_rps        = cfg.maxSpeed_rps;
    encoder.indexReference      = cfg.indexReference;
    encoder.velocityWindowTicks = cfg.velocityWindowTicks;
    break;
  }
#endif
  default: break;
  }
  return ret;
}
FDMC_RPCDEF(GetPositionSensor, (void)arg; ret = InspectPositionSensor();
            return ret.source == PositionSource_Unspecified ? Rpc::DispatchSts_InternalErr : Rpc::DispatchSts_Ok;)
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
static constexpr Daq::StreamCodecBase* streamCodecs[] = {&pwmCodec, &xmcCodec};
static_assert(std::size(streamCodecs) == std::size(Streams));
DAQ_RPCDEF(StreamSync, {
  ret.error = DaqError_InvalidStream;
  if (Daq::DaqIsValidId(arg.daqId)) {
    const auto s = Daq::DaqGetStreamId(arg.daqId);
    if (s < std::size(Streams)) {
      streamCodecs[s]->ForceSync();
      ret.error = DaqError_None;
    }
  }
  return Rpc::DispatchSts_Ok;
})
