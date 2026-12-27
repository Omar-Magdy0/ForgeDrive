#pragma once
#include "util/rtplot/RtPlot.h"
struct Sil;
class SilScope {
public:
  enum SignalId {
    Ia,
    Ib,
    Ic,
    IAlpha,
    IBeta,
    Id,
    Iq,
    Va,
    Vb,
    Vc,
    Vab,
    Vbc,
    Vca,
    Van,
    Vbn,
    Vcn,
    VanFiltered,
    VbnFiltered,
    VcnFiltered,
    EmfA,
    EmfB,
    EmfC,
    VAlpha,
    VBeta,
    Vd,
    Vq,
    Torque,
    Count
  };
  struct Summary {
    double      time            = 0;
    double      dt              = 0;
    double      theta           = 0;
    double      omega           = 0;
    double      rmsCurrent      = 0;
    double      rmsVoltage      = 0;
    double      electricalPower = 0;
    double      mechanicalPower = 0;
    double      torque          = 0;
    std::size_t epoch           = 0;
  };
  SilScope();
  void         Capture(Sil& model, double dt);
  Summary      GetSummary() const;
  RtPlot::Plot plot;
private:
  mutable std::mutex mutex;
  Summary            summary;
  Summary            sums;
  std::size_t        count = 0;
};
extern SilScope silScope;
