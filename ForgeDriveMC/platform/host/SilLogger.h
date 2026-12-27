#pragma once
#include "sil.h"
#include <cstdint>
#include <string>
namespace SilLogger {
// One control thread owns sessions. Capture runs on the single simulation producer.
bool               Start(const std::string& path, bool overwrite = false);
void               Capture(const Sil& model, const Sil::Input& input);
bool               Stop();
bool               Active();
uint64_t           Dropped();
void               Poll();
const std::string& Error();
} // namespace SilLogger
