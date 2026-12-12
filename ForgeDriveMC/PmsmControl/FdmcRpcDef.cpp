#include "Fdmc.rpc.h"
#include "Rpc.h"
#include "RpcDef.h"
#include "Sys.h"
using namespace Fdmc;
FDRPC_DEF(SetSetpoint, ret.err = Sys::pmsm1.SetSetpoint(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetSetpoint, (void)arg; ret = Sys::pmsm1.GetSetpoint(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(SetModel, ret.err = Sys::pmsm1.SetModel(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetModel, (void)arg; ret = Sys::pmsm1.GetModel(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(SetControlMode, ret.err = Sys::pmsm1.SetControlMode(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetControlMode, (void)arg; ret = Sys::pmsm1.GetControlMode(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(SetConfigPwm, ret.err = Sys::pmsm1.SetConfigPwm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetConfigPwm, (void)arg; ret = Sys::pmsm1.GetConfigPwm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(SetConfigAnalog, ret.err = Sys::pmsm1.SetConfigAnalog(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetConfigAnalog, (void)arg; ret = Sys::pmsm1.GetConfigAnalog(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(SetPid, ret.err = Sys::pmsm1.SetPid(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetPid, ret = Sys::pmsm1.GetPid(arg.n); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(SetConfigScomm, ret.err = Sys::pmsm1.SetConfigScomm(arg); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetConfigScomm, (void)arg; ret = Sys::pmsm1.GetConfigScomm(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(ClearFault, (void)arg; ret.err = Sys::pmsm1.ClearFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetFault, (void)arg; ret.fault = Sys::pmsm1.GetFault(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetMechTele, (void)arg; ret = Sys::pmsm1.GetMechTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetElecTele, (void)arg; ret = Sys::pmsm1.GetElecTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
FDRPC_DEF(GetFocTele, (void)arg; ret = Sys::pmsm1.GetFocTele(); return Rpc::DispatchSts::DispatchSts_Ok;)
