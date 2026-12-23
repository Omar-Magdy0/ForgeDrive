#pragma once
#include <stddef.h>
#include <stdint.h>
namespace Dvp {
enum class Result { Next, Abort, Error };
bool   Send(const char* message);
bool   Sample(const char* range, uint32_t value);
Result WaitNext();
Result Run();
} // namespace Dvp
