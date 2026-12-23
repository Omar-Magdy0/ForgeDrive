#pragma once
#include "Driver.h"
#include "Usbxch.h"
namespace Dvp {
using Transport = DriverTransport<Fd::Link, FdDrv_TickMs>;
}
