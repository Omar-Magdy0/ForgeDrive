#include "SilLogger.h"
#include "HdfUtil.h"
#include <array>
#include <atomic>
#include <cmath>
#include <thread>
namespace SilLogger {
namespace {
constexpr size_t batchRows = 1024;
struct Field {
  const char* name;
  const char* unit;
};
constexpr Field                                      stateFields[] = {{"ip0", "A"},
                                                                      {"ip1", "A"},
                                                                      {"ip2", "A"},
                                                                      {"vp0", "V"},
                                                                      {"vp1", "V"},
                                                                      {"vp2", "V"},
                                                                      {"vn", "V"},
                                                                      {"vinv0", "V"},
                                                                      {"vinv1", "V"},
                                                                      {"vinv2", "V"},
                                                                      {"rinv0", "Ohm"},
                                                                      {"rinv1", "Ohm"},
                                                                      {"rinv2", "Ohm"},
                                                                      {"Lself0", "H"},
                                                                      {"Lself1", "H"},
                                                                      {"Lself2", "H"},
                                                                      {"Lmut0", "H"},
                                                                      {"Lmut1", "H"},
                                                                      {"Lmut2", "H"},
                                                                      {"dPsim_dTheta0", "Wb/rad"},
                                                                      {"dPsim_dTheta1", "Wb/rad"},
                                                                      {"dPsim_dTheta2", "Wb/rad"},
                                                                      {"theta", "rad"},
                                                                      {"omega", "rad/s"},
                                                                      {"alignment_torque", "N.m"},
                                                                      {"reluctance_torque", "N.m"},
                                                                      {"load_torque", "N.m"}};
constexpr Field                                      paramFields[] = {{"vcc", "V"},
                                                                      {"Rs", "Ohm"},
                                                                      {"Ls", "H"},
                                                                      {"Lm", "H"},
                                                                      {"Ms", "H"},
                                                                      {"FluxLinkage", "Wb"},
                                                                      {"PP", "1"},
                                                                      {"rotorOffset", "rad"},
                                                                      {"Motor_J", "kg.m^2"},
                                                                      {"Motor_B", "N.m.s/rad"},
                                                                      {"inv_Ron", "Ohm"},
                                                                      {"inv_Roff", "Ohm"},
                                                                      {"inv_alpha", "samples"},
                                                                      {"load_J", "kg.m^2"},
                                                                      {"load_B", "N.m.s/rad"}};
constexpr size_t                                     stateCount    = std::size(stateFields);
constexpr size_t                                     paramCount    = std::size(paramFields);
std::atomic<bool>                                    active{false}, capturing{false}, failed{false};
std::atomic<uint64_t>                                dropped{0};
std::string                                          error;
HdfUtil::Recorder                                    recorder;
std::array<int64_t, batchRows>                       times;
std::array<std::array<float, batchRows>, stateCount> samples;
size_t                                               rows  = 0;
bool                                                 first = true;
template <size_t N> HdfUtil::Group                   Group(const char* name, const Field (&fields)[N], HdfUtil::Options& options) {
  HdfUtil::Group group{name};
  std::string    order = "time_ns";
  for (const auto& field : fields) {
    group.signals.push_back({field.name, field.unit, static_cast<const float*>(nullptr)});
    order += ",";
    order += field.name;
  }
  options.metadata[std::string(name) + "_column_names"] = order;
  return group;
}
void Submit() {
  std::array<HdfUtil::Column, stateCount> columns;
  for (size_t i = 0; i < stateCount; ++i) columns[i] = samples[i].data();
  auto result = recorder.Append(0, times.data(), rows, columns.data(), columns.size());
  if (result == HdfUtil::Result::Full) dropped = recorder.Dropped(0);
  else if (result != HdfUtil::Result::Accepted) failed = true;
  rows = 0;
}
void Parameters(const Sil::Param& p, const Sil::Input& input) {
  const std::array<double, paramCount>    values = {input.vcc,           p.motor_Rs, p.motor_Ls,          p.motor_Lm, p.motor_Ms,
                                                    p.motor_fluxLinkage, p.motor_pp, p.motor_rotorOffset, p.motor_J,  p.motor_B,
                                                    p.inv_Ron,           p.inv_Roff, p.inv_alpha,         p.load_J,   p.load_B};
  std::array<float, paramCount>           snapshot;
  std::array<HdfUtil::Column, paramCount> columns;
  for (size_t i = 0; i < paramCount; ++i) {
    snapshot[i] = static_cast<float>(values[i]);
    columns[i]  = &snapshot[i];
  }
  if (recorder.Append(1, times.data(), 1, columns.data(), columns.size()) != HdfUtil::Result::Accepted) failed = true;
}
void Sample(const Sil& model, const Sil::Input& input) {
  const auto&  s  = model.state;
  const double ns = s.time * 1e9;
  if (!std::isfinite(ns) || ns < 0 || ns >= 0x1p63) {
    failed = true;
    return;
  }
  times[rows] = std::llround(ns);
  if (first) {
    Parameters(model.param, input);
    first = false;
    if (failed) return;
  }
  const std::array<double, stateCount> values = {s.ip[0],
                                                 s.ip[1],
                                                 s.ip[2],
                                                 s.vp[0],
                                                 s.vp[1],
                                                 s.vp[2],
                                                 s.vn,
                                                 s.vinv[0],
                                                 s.vinv[1],
                                                 s.vinv[2],
                                                 s.rinv[0],
                                                 s.rinv[1],
                                                 s.rinv[2],
                                                 s.Lself[0],
                                                 s.Lself[1],
                                                 s.Lself[2],
                                                 s.Lmut[0],
                                                 s.Lmut[1],
                                                 s.Lmut[2],
                                                 s.dPsim_dTheta[0],
                                                 s.dPsim_dTheta[1],
                                                 s.dPsim_dTheta[2],
                                                 s.theta,
                                                 s.omega,
                                                 s.alignment_torque,
                                                 s.reluctance_torque,
                                                 input.load_torque};
  for (size_t i = 0; i < stateCount; ++i) samples[i][rows] = static_cast<float>(values[i]);
  if (++rows == batchRows) Submit();
}
} // namespace
bool Start(const std::string& path, bool overwrite) {
  if (active) return false;
  HdfUtil::Options options;
  options.overwrite    = overwrite;
  options.batchRows    = batchRows;
  options.deflate      = 3;
  options.queueBatches = 32;
  options.metadata     = {{"application", "ForgeDriveMC SIL"}, {"clock", "simulation"}};
  if (!recorder.Open(path, {Group("sil_state", stateFields, options), Group("sil_param", paramFields, options)}, options)) {
    error = recorder.Error();
    fprintf(stderr, "SIL recording: %s\n", error.c_str());
    return false;
  }
  error.clear();
  dropped = 0;
  failed  = false;
  rows    = 0;
  first   = true;
  active  = true;
  return true;
}
void Capture(const Sil& model, const Sil::Input& input) {
  if (!active) return;
  // Stop withdraws admission before waiting. Recheck after announcing this capture.
  capturing = true;
  if (active && !failed) Sample(model, input);
  capturing = false;
}
bool Stop() {
  if (!active.exchange(false)) return error.empty();
  while (capturing) std::this_thread::yield();
  if (rows) Submit();
  if (!recorder.Close()) error = recorder.Error();
  else if (failed) error = "SIL recording rejected a sample or parameter snapshot";
  if (!error.empty()) fprintf(stderr, "SIL recording: %s\n", error.c_str());
  if (dropped) fprintf(stderr, "SIL recording dropped %llu state rows\n", static_cast<unsigned long long>(dropped.load()));
  return error.empty();
}
bool     Active() { return active && !failed; }
uint64_t Dropped() { return dropped; }
void     Poll() {
  if (failed && active) Stop();
}
const std::string& Error() { return error; }
} // namespace SilLogger
