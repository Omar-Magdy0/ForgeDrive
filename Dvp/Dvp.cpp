#include "Dvp.h"
#include "Drv.h"
#include "Io.h"
int main() {
  FdDrv_Init(&DRV);
  Io_Init();
  Pcd();
  return 0;
}