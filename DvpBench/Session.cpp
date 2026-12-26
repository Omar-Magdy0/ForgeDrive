#include "Session.h"
#include <algorithm>
#include <boost/multiprecision/cpp_dec_float.hpp>
#include <charconv>
#include <regex>
#include <sstream>
#include <stdexcept>
namespace {
using Decimal = boost::multiprecision::cpp_dec_float_100;
void Require(bool valid, const std::string& message) {
  if (!valid) throw std::runtime_error(message);
}
unsigned Index(const std::string& tag, char prefix) {
  unsigned value = 0;
  Require(tag.size() > 1 && tag[0] == prefix && tag[1] != '0', "Invalid index " + tag);
  auto end    = tag.data() + tag.size();
  auto result = std::from_chars(tag.data() + 1, end, value);
  Require(result.ec == std::errc{} && result.ptr == end && value && value < UINT32_MAX, "Invalid index " + tag);
  return value;
}
void ValidateCount(const std::string& tag, const std::string& value, size_t received) {
  unsigned count = 0;
  const auto end = value.data() + value.size();
  const auto result = std::from_chars(value.data(), end, count);
  Require(result.ec == std::errc{} && result.ptr == end, "Invalid count " + tag);
  Require(count == received, tag + " count mismatch, expected " + std::to_string(received) + ", got " + value);
}
bool Numeric(const std::string& text) {
  static const std::regex syntax("[+-]?[0-9]+([eE][+-]?[0-9]+)?");
  return std::regex_match(text, syntax);
}
Decimal Number(const std::string& text) {
  Require(Numeric(text), "Invalid number " + text);
  Decimal value(text);
  Require(isfinite(value) && (value != 0 || text.substr(0, text.find_first_of("eE")).find_first_of("123456789") == std::string::npos),
          "Number out of range " + text);
  return value;
}
bool Compare(const std::string& expected, const std::string* actual) {
  if (expected.starts_with(">=")) {
    auto bound = Number(expected.substr(2));
    return !actual || Number(*actual) >= bound;
  }
  auto space   = expected.find(' ');
  auto nominal = expected.substr(0, space);
  if (!Numeric(nominal)) return !actual || expected == *actual;
  Decimal tolerance = 0;
  if (space != std::string::npos) {
    Require(expected.substr(space).starts_with(" T"), "Invalid tolerance " + expected);
    tolerance = abs(Number(expected.substr(space + 2)));
  }
  auto target = Number(nominal);
  return !actual || abs(Number(*actual) - target) <= tolerance;
}
std::string Escape(const std::string& text) {
  std::string result;
  for (char c : text) {
    switch (c) {
    case '\n': result += c; break;
    case '&': result += "&amp;"; break;
    case '<': result += "&lt;"; break;
    case '>': result += "&gt;"; break;
    case '"': result += "&quot;"; break;
    case '\'': result += "&apos;"; break;
    default: result += c >= 32 && c < 127 ? c : '?';
    }
  }
  return result;
}
} // namespace
void Session::Fail(const std::string& reason) {
  error = reason;
  if (phase == Phase::Declare || phase == Phase::Report || phase == Phase::Missing || phase == Phase::Abort) {
    if (!tests.empty() && !tests.back().complete) {
      tests.back().error   = reason;
      tests.back().seconds = std::chrono::duration<double>(Clock::now() - tests.back().start).count();
    }
  }
  phase = Phase::Done;
}
void Session::Step() {
  auto& test    = tests.back();
  test.seconds  = std::chrono::duration<double>(Clock::now() - test.start).count();
  test.complete = true;
  phase         = Phase::Header;
  send("G1");
}
void Session::Receive(const std::string& line, bool external) {
  try {
    Require(!Done(), "Unexpected data after termination");
    Require(line.size() < 64 && !line.empty() && std::ranges::all_of(line, [](unsigned char c) { return c >= 32 && c < 127; }), "Invalid ASCII line");
    Process(line, external);
  } catch (const std::exception& ex) { Fail(ex.what()); }
}
void Session::Process(const std::string& line, bool external) {
  Require(external || !line.starts_with("ERR "), line);
  if (external && line == "G0" && phase != Phase::Abort && !Done()) {
    phase = Phase::Abort;
    send("G0");
    return;
  }
  if (external && line == "G1" && (phase == Phase::Declare || phase == Phase::Report || phase == Phase::Missing)) {
    tests.back().error = "Incomplete test after requested step";
    Step();
    return;
  }
  if (phase == Phase::Abort && !external) {
    if (line == "ABORTED") Fail("Aborted");
    return;
  }
  Require(!external || phase == Phase::Missing, "Unexpected stdin " + line);
  auto space = line.find(' ');
  auto tag   = line.substr(0, space);
  auto value = space == std::string::npos ? "" : line.substr(space + 1);
  if (phase == Phase::Count) {
    count = Index(tag, 'N');
    Require(!value.empty() && value.find(' ') == std::string::npos, "Invalid procedure identifier");
    procedure = value;
    phase     = Phase::Header;
    send("G1");
    return;
  }
  if (phase == Phase::Header && tests.size() == count) {
    Require(line == "END", "Expected END, got " + line);
    phase = Phase::Done;
    return;
  }
  if (tag == "EEND") {
    Require(phase == Phase::Declare, "Unexpected EEND");
    ValidateCount(tag, value, tests.back().checks.size());
    phase = Phase::Report;
    return;
  }
  if (tag == "REND") {
    Require(phase == Phase::Report, "Unexpected REND");
    const auto reports = std::ranges::count_if(tests.back().checks, [](const Check& check) { return !check.actual.empty(); });
    ValidateCount(tag, value, reports);
    phase = Phase::Missing;
  } else {
    Require(value.find_first_not_of(' ') != std::string::npos, "Missing value " + line);
    if (phase == Phase::Header) {
      Require(Index(tag, 'T') == tests.size() + 1, "Unexpected test " + line);
      tests.emplace_back().name = value;
      phase                     = Phase::Declare;
      return;
    }
    auto& checks = tests.back().checks;
    if (phase == Phase::Declare) {
      Require(Index(tag, 'E') == checks.size() + 1, "Unexpected declaration " + line);
      auto split = value.find(' ');
      Require(split && split != std::string::npos && value.find_first_not_of(' ', split) != std::string::npos, "Invalid declaration " + line);
      auto expected = value.substr(split + 1);
      Compare(expected, nullptr);
      checks.push_back({value.substr(0, split), expected, {}});
      return;
    }
    Require(phase == Phase::Report || (phase == Phase::Missing && external), "Unexpected report " + line);
    auto index = Index(tag, 'R');
    Require(index <= checks.size() && checks[index - 1].actual.empty(), "Invalid or duplicate " + tag);
    auto& check  = checks[index - 1];
    check.actual = value;
    check.passed = Compare(check.expected, &value);
    if (phase == Phase::Report) return;
  }
  if (std::ranges::all_of(tests.back().checks, [](const Check& check) { return !check.actual.empty(); })) Step();
}
int Session::Result() const {
  if (!Done() || !error.empty() || std::ranges::any_of(tests, [](const Test& test) { return !test.error.empty(); })) return 2;
  for (const auto& test : tests)
    for (const auto& check : test.checks)
      if (!check.passed) return 1;
  return 0;
}
std::string Session::Xml() const {
  std::ostringstream cases;
  unsigned           failures = 0, errors = 0;
  double             duration = 0;
  for (const auto& test : tests) {
    duration += test.seconds;
    cases << "<testcase classname=\"" << Escape(procedure) << "\" name=\"" << Escape(test.name) << "\" time=\"" << test.seconds << "\">";
    std::string details;
    bool        failed = false;
    unsigned    index  = 0;
    for (const auto& check : test.checks) {
      ++index;
      if (check.passed) continue;
      details += "R" + std::to_string(index) + " " + check.name + " expected " + check.expected + " reported " +
                 (check.actual.empty() ? "(missing)" : check.actual) + "\n";
      failed |= !check.passed;
    }
    if (!test.error.empty()) {
      ++errors;
      cases << "<error message=\"" << Escape(test.error) << "\">" << Escape(details) << "</error>";
    } else if (failed) {
      ++failures;
      cases << "<failure message=\"Expectation mismatch\">" << Escape(details) << "</failure>";
    }
    cases << "</testcase>\n";
  }
  bool sessionError = !error.empty() && (tests.empty() || tests.back().error != error);
  if (sessionError) {
    ++errors;
    cases << "<testcase name=\"Session\"><error message=\"" << Escape(error) << "\"/></testcase>\n";
  }
  std::ostringstream xml;
  xml << "<testsuite name=\"" << Escape(procedure) << "\" tests=\"" << tests.size() + sessionError << "\" failures=\"" << failures << "\" errors=\"" << errors
      << "\" skipped=\"0\" time=\"" << duration << "\">\n"
      << cases.str() << "</testsuite>\n";
  return xml.str();
}
