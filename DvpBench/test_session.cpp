#include "Session.h"
#include <stdexcept>
void Check(bool ok) {
  if (!ok) throw std::runtime_error("Session check failed");
}
int main() {
  std::string commands;
  Session mc3p([&](auto cmd) { commands += cmd; });
  mc3p.Start();
  for (auto line : {"N23 Mc3p", "T1 VoltageScale", "E1 gain 1e0 T3e-4", "E2 offset 5e-1 T5000001e-10", "EEND 2",
                    "R1 999867e-6", "R2 5003174e-7"}) mc3p.Receive(line);
  Check(!mc3p.Done() && commands == "G3G1");
  mc3p.Receive("REND 2");
  Check(!mc3p.Done() && commands == "G3G1G1");
  Check(mc3p.Xml().contains("name=\"VoltageScale\"") && mc3p.Xml().contains("failures=\"0\" errors=\"0\""));
  commands.clear();

  for (auto marker : {"EEND", "EEND -1", "EEND +1", "EEND 1x", "EEND 1 2", "EEND 4294967296", "EEND 0", "EEND 2",
                      "REND", "REND -1", "REND 1x", "REND 1 2", "REND 4294967296", "REND 1", "REND 2"}) {
    Session invalid([](auto) {});
    for (auto line : {"N1 Fixture", "T1 test", "E1 count 2"}) invalid.Receive(line);
    if (std::string_view(marker).starts_with("REND")) invalid.Receive("EEND 1");
    invalid.Receive(marker);
    Check(invalid.Done() && invalid.Result() == 2 && invalid.Xml().contains("count"));
  }
  for (auto declaration : {"E0 count 2", "E01 count 2", "Ex count 2", "E1x count 2", "E2 count 2", "E1 count", "REND 0"}) {
    Session invalid([](auto) {});
    for (auto line : {"N1 Fixture", "T1 test"}) invalid.Receive(line);
    invalid.Receive(declaration);
    Check(invalid.Done() && invalid.Result() == 2);
  }
  Session     session([&](auto cmd) { commands += cmd; });
  session.Start();
  for (auto line : {"N2 Scale<&", "T1 a<&\"", "E1 count >=2", "E2 gain 1e0 T-3e-4", "EEND 2", "R2 10003e-4", "REND 1"}) session.Receive(line);
  Check(commands == "G3G1");
  session.Receive("R1 2", true);
  Check(commands == "G3G1G1");
  for (auto line : {"T2 empty", "EEND 0", "REND 0", "END"}) session.Receive(line);
  Check(session.Result() == 0 && session.Xml().contains("a&lt;&amp;&quot;"));
  Check(session.Xml().contains("testsuite name=\"Scale&lt;&amp;\""));
  Check(session.Xml().contains("classname=\"Scale&lt;&amp;\""));
  for (auto reply : {"N1", "N1 ", "N1 two names", "N0 Timer", "N01 Timer"}) {
    Session invalid([](auto) { throw std::runtime_error("Unexpected step"); });
    invalid.Receive(reply);
    Check(invalid.Done() && invalid.Result() == 2 && invalid.Xml().contains("Invalid"));
  }
  for (auto report : {"R0 2", "R01 2", "Rx 2", "R1x 2", "EEND 1", "R2 2", "R1 1.0", "R1", "END", "R1 2\n", "R1 2"}) {
    Session invalid([](auto) {});
    for (auto line : {"N1 Fixture", "T1 test", "E1 count 2", "EEND 1"}) invalid.Receive(line);
    invalid.Receive(report);
    if (!invalid.Done()) {
      invalid.Receive("REND 1");
      invalid.Receive(report, true);
    }
    Check(invalid.Result() == 2 && invalid.Xml().contains("<error"));
  }
  for (bool external : {false, true}) {
    Session duplicate([](auto) {});
    for (auto line : {"N1 Fixture", "T1 test", "E1 count 2", "E2 other 3", "EEND 2", "R1 2"}) duplicate.Receive(line);
    if (external) duplicate.Receive("REND 1");
    duplicate.Receive("R1 2", external);
    Check(duplicate.Result() == 2 && duplicate.Xml().contains("duplicate R1"));
  }
  for (auto reason : {"Disconnected", "Missing report"}) {
    Session partial([](auto) {});
    for (auto line : {"N2 Partial", "T1 first", "E1 value 3", "EEND 1", "R1 4", "REND 1", "T2 second", "E1 value 3", "EEND 1", "REND 0"}) partial.Receive(line);
    partial.Fail(reason);
    Check(partial.Xml().contains("testsuite name=\"Partial\""));
    Check(partial.Result() == 2 && partial.Xml().contains("<failure") && partial.Xml().contains("<error"));
  }
  Session externalOnly([](auto) {});
  for (auto line : {"N1 Fixture", "T1 external", "E1 count 2", "EEND 1", "REND 0"}) externalOnly.Receive(line);
  externalOnly.Receive("R1 2", true);
  externalOnly.Receive("END");
  Check(externalOnly.Result() == 0);
  Session early([](auto) {});
  for (auto line : {"N1 Fixture", "T1 incomplete", "E1 count 2", "EEND 1", "REND 0"}) early.Receive(line);
  early.Receive("G1", true);
  early.Receive("END");
  Check(early.Result() == 2 && early.Xml().contains("missing"));
  Session abort([](auto) {});
  abort.Receive("N1 Fixture");
  abort.Receive("G0", true);
  abort.Receive("ABORTED");
  Check(abort.Result() == 2);
  Session failed([](auto) {});
  for (auto line : {"N1 Fixture", "T1 text", "E1 field abc", "EEND 1", "R1 def", "REND 1", "END"}) failed.Receive(line);
  Check(failed.Result() == 1 && failed.Xml().contains("testsuite name=\"Fixture\""));
}
