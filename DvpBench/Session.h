#pragma once
#include <chrono>
#include <functional>
#include <string>
#include <vector>
class Session {
  using Clock = std::chrono::steady_clock;
  struct Check {
    std::string name, expected, actual;
    bool        passed = false;
  };
  struct Test {
    std::string        name, error;
    std::vector<Check> checks;
    Clock::time_point  start    = Clock::now();
    double             seconds  = 0;
    bool               complete = false;
  };
  enum class Phase { Count, Header, Declare, Report, Missing, Abort, Done };
  Phase                            phase = Phase::Count;
  unsigned                         count = 0;
  std::vector<Test>                tests;
  std::function<void(std::string)> send;
  std::string                      procedure = "Dvp";
  std::string                      error;
  void                             Step();
  void                             Process(const std::string& line, bool external);
public:
  explicit Session(std::function<void(std::string)> write) : send(std::move(write)) {}
  void        Start() { send("G3"); }
  void        Receive(const std::string& line, bool external = false);
  void        Fail(const std::string& reason);
  bool        Done() const { return phase == Phase::Done; }
  std::string Xml() const;
  int         Result() const;
};
