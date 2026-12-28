#include "Drv.h"
#include "FdDev/FdDev.h"
#include "Fdmc.rpc.h"
#include "Sys.h"
#include "platform.h"
int main() {
  FdDrv_Init(&DRV);
  platform_init();
  static constexpr DeviceInfo deviceInfo{.uid = 0,
                                         .schemaFingerprint = Fdmc::SchemaFingerprint,
                                         .hardwareRevision = 0,
                                         .product = "ForgeDriveMC",
                                         .firmwareVersion = "0.1.0",
                                         .target = FDMC_TARGET};
  FdDev::Init(deviceInfo);
  Sys::init();
  platform_run();
  return 0;
}
