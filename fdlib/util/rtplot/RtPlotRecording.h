#pragma once
#include "RtPlot.h"
#include <memory>
namespace RtPlot {
// One control thread owns the recording. The plot must outlive this object.
class Recording {
public:
  explicit Recording(Plot& source);
  ~Recording();
  Plot&              Source() const { return plot; }
  bool               Start(const std::string& path, const std::vector<bool>& selected, bool overwrite = false);
  bool               Stop();
  bool               Export(const std::string& path, const std::vector<bool>& selected, const Frame& frame, Range window, bool overwrite = false);
  bool               Active() const;
  double             Duration() const;
  uint64_t           Dropped() const;
  const std::string& Error() const { return error; }
  void               Poll();
private:
  struct Session;
  Plot&                                 plot;
  std::unique_ptr<Session>              session;
  std::string                           error;
  std::chrono::steady_clock::time_point started;
  double                                elapsed = 0;
  uint64_t                              dropped = 0;
};
} // namespace RtPlot
