#include "Drv.h"
#include "Sys.h"
#include "platform.h"
int main() {
  FdDrv_Init(&DRV);
  platform_init();
  Sys::init();
  platform_run();
  return 0;
}
