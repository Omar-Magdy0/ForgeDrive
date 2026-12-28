#pragma once
#include "FdDev.npb.h"
namespace FdDev {
// Borrow immutable static metadata for the lifetime of RPC dispatch.
void Init(const DeviceInfo& info);
void Init(const DeviceInfo&&) = delete;
}
