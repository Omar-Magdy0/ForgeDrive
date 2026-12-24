#include "Dvp.h"
#include "Mc3p.h"
Dvp::Result CheckScaling();
namespace {
using namespace Dvp;
Result Commands(FdMc3pHandle& h) {
  Fd::Bridge::WriteTrap(FdMc3pSector_Trap1, 8192);
  if (!Send("CASE Trapezoidal") || !Sample("RANGE Sector 1 1 id", h.sectorLast) || !Sample("RANGE DutyU 8192 8192 Q15", h.dutyU)) return Result::Error;
  Result result = WaitNext();
  if (result != Result::Next) return result;
  Fd::Bridge::WriteSvm(8192, 0);
  if (!Send("CASE Space vector") || !Sample("RANGE Sector 7 7 id", h.sectorLast) || !Sample("RANGE DutyU 22527 22527 Q15", h.dutyU) ||
      !Sample("RANGE DutyV 10239 10239 Q15", h.dutyV) || !Sample("RANGE DutyW 10239 10239 Q15", h.dutyW))
    return Result::Error;
  return WaitNext();
}
} // namespace
Dvp::Result Dvp::Run() {
  auto& h          = Fd::Bridge::Handle();
  h.config.pwm_hz  = 20000;
  h.config.maxDuty = 1.0F;
  Fd::Bridge::Init();
  const Result result = Commands(h);
  Fd::Bridge::WriteFloat();
  if (result != Result::Next) return result;
  if (!Send("CASE Float") || !Sample("RANGE Mode 0 0 id", h.mode)) return Result::Error;
  const Result floated = WaitNext();
  return floated == Result::Next ? CheckScaling() : floated;
}
