#include "Session.h"
#include <stdexcept>
void Check(bool ok) {
  if (!ok) throw std::runtime_error("Session check failed");
}
int main() {
  std::string commands;
  Session     session([&](auto cmd) { commands += cmd; });
  session.Start();
  for (auto line : {"N2 Scale<&", "T1 a<&\"", "E1 count >=2", "E2 gain 1e0 T-3e-4", "EEND", "R2 10003e-4", "REND"}) session.Receive(line);
  Check(commands == "G3G1");
  session.Receive("R1 2", true);
  Check(commands == "G3G1G1");
  for (auto line : {"T2 empty", "EEND", "REND", "END"}) session.Receive(line);
  Check(session.Result() == 0 && session.Xml().contains("a&lt;&amp;&quot;"));
  Check(session.Xml().contains("testsuite name=\"Scale&lt;&amp;\""));
  Check(session.Xml().contains("classname=\"Scale&lt;&amp;\""));
  for (auto reply : {"N1", "N1 ", "N1 two names", "N0 Timer", "N01 Timer"}) {
    Session invalid([](auto) { throw std::runtime_error("Unexpected step"); });
    invalid.Receive(reply);
    Check(invalid.Done() && invalid.Result() == 2 && invalid.Xml().contains("Invalid"));
  }
  for (auto report : {"R0 2", "R2 2", "R1 1.0", "R1", "END", "R1 2\n", "R1 2"}) {
    Session invalid([](auto) {});
    for (auto line : {"N1 Fixture", "T1 test", "E1 count 2", "EEND"}) invalid.Receive(line);
    invalid.Receive(report);
    if (!invalid.Done()) {
      invalid.Receive("REND");
      invalid.Receive(report, true);
    }
    Check(invalid.Result() == 2 && invalid.Xml().contains("<error"));
  }
  for (bool external : {false, true}) {
    Session duplicate([](auto) {});
    for (auto line : {"N1 Fixture", "T1 test", "E1 count 2", "E2 other 3", "EEND", "R1 2"}) duplicate.Receive(line);
    if (external) duplicate.Receive("REND");
    duplicate.Receive("R1 2", external);
    Check(duplicate.Result() == 2 && duplicate.Xml().contains("duplicate R1"));
  }
  for (auto reason : {"Disconnected", "Missing report"}) {
    Session partial([](auto) {});
    for (auto line : {"N2 Partial", "T1 first", "E1 value 3", "EEND", "R1 4", "REND", "T2 second", "E1 value 3", "EEND", "REND"}) partial.Receive(line);
    partial.Fail(reason);
    Check(partial.Xml().contains("testsuite name=\"Partial\""));
    Check(partial.Result() == 2 && partial.Xml().contains("<failure") && partial.Xml().contains("<error"));
  }
  Session early([](auto) {});
  for (auto line : {"N1 Fixture", "T1 incomplete", "E1 count 2", "EEND", "REND"}) early.Receive(line);
  early.Receive("G1", true);
  early.Receive("END");
  Check(early.Result() == 2 && early.Xml().contains("missing"));
  Session abort([](auto) {});
  abort.Receive("N1 Fixture");
  abort.Receive("G0", true);
  abort.Receive("ABORTED");
  Check(abort.Result() == 2);
  Session failed([](auto) {});
  for (auto line : {"N1 Fixture", "T1 text", "E1 field abc", "EEND", "R1 def", "REND", "END"}) failed.Receive(line);
  Check(failed.Result() == 1 && failed.Xml().contains("testsuite name=\"Fixture\""));
}
