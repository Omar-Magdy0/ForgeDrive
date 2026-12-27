#include "SilScope.h"
#include "sil.h"
#include <cmath>
SilScope silScope;
SilScope::SilScope()
    : plot(
          [] {
            constexpr std::size_t capacity = 4096;
            constexpr const char* names[]  = {"Ia",           "Ib",    "Ic",    "I alpha", "I beta",  "Id",     "Iq",  "Va",           "Vb",
                                              "Vc",           "Vab",   "Vbc",   "Vca",     "Van",     "Vbn",    "Vcn", "Van filtered", "Vbn filtered",
                                              "Vcn filtered", "EMF A", "EMF B", "EMF C",   "V alpha", "V beta", "Vd",  "Vq",           "Te"};
            static_assert(std::size(names) == Count);
            std::vector<RtPlot::Signal> signals;
            for (std::size_t id = 0; id < Count; ++id) signals.push_back({names[id], id < Va ? "A" : id == Torque ? "N.m" : "V", capacity});
            return signals;
          }(),
          RtPlot::Delivery::Shared) {}
void SilScope::Capture(Sil& model, double dt) {
  const auto& state = model.state;
  if (!std::isfinite(state.time) || state.time < 0 || !std::isfinite(dt) || dt <= 0) return;
  const bool reset = state.time < summary.time || (summary.dt && dt != summary.dt);
  if (reset) {
    plot.Reset();
    sums  = {};
    count = 0;
  }
  double row[Count];
  for (int phase = 0; phase < 3; ++phase) {
    row[Ia + phase]          = state.ip[phase];
    row[Va + phase]          = state.vp[phase];
    row[Vab + phase]         = state.vp[phase] - state.vp[(phase + 1) % 3];
    row[Van + phase]         = state.vp[phase] - state.vn;
    row[VanFiltered + phase] = state.vp_filt[phase] - state.vn_filt;
    row[EmfA + phase]        = state.dPsim_dt[phase];
  }
  const auto transform = [&](const double* abc, SignalId alpha, SignalId d) {
    float x, y;
    model.abc_to_alpha_beta(abc[0], abc[1], abc[2], &x, &y);
    row[alpha]     = x;
    row[alpha + 1] = y;
    model.abc_to_dq(abc[0], abc[1], abc[2], &x, &y);
    row[d]     = x;
    row[d + 1] = y;
  };
  transform(state.ip, IAlpha, Id);
  transform(state.vp, VAlpha, Vd);
  row[Torque] = state.torque_sp;
  if (!plot.PushRow(std::llround(state.time * 1e6), row, Count)) return;
  // Keep the dashboard's two-wattmeter summary independent of trigger and display state.
  sums.rmsCurrent      += row[Ia] * row[Ia];
  sums.rmsVoltage      += row[Van] * row[Van];
  sums.electricalPower += row[Vab] * row[Ia] - row[Vbc] * row[Ic];
  sums.mechanicalPower += state.torque_sp * state.omega;
  sums.torque          += state.torque_sp;
  sums.omega           += state.omega;
  ++count;
  std::lock_guard lock(mutex);
  if (reset) {
    const auto epoch = summary.epoch + 1;
    summary          = {};
    summary.epoch    = epoch;
  }
  summary.time  = state.time;
  summary.dt    = dt;
  summary.theta = state.theta;
  if (count == 1000) {
    summary.rmsCurrent      = std::sqrt(sums.rmsCurrent / count);
    summary.rmsVoltage      = std::sqrt(sums.rmsVoltage / count);
    summary.electricalPower = sums.electricalPower / count;
    summary.mechanicalPower = sums.mechanicalPower / count;
    summary.torque          = sums.torque / count;
    summary.omega           = sums.omega / count;
    sums                    = {};
    count                   = 0;
  }
}
SilScope::Summary SilScope::GetSummary() const {
  std::lock_guard lock(mutex);
  return summary;
}
