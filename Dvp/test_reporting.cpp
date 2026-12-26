#include "Dvp.h"
#include <cassert>
#include <limits>
#include <string>
static std::string output;
enum : uint32_t { First = 1, Second, Empty, External, Terminal };
static unsigned cleanup;
static unsigned initialized;
static unsigned entries;
static unsigned cycles;
bool            Io_Init() { return true; }
void            Io_Flush() {}
size_t          Io_Read(void*, size_t) { return 0; }
size_t          Io_Write(const void* data, size_t size) {
  output.append(static_cast<const char*>(data), size);
  return size;
}
PcdInfo PcdInit() {
  ++initialized;
  return {"Fixture", Terminal - 1};
}
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdDeinit() { ++cleanup; }
void PcdLoop(uint32_t idx) {
  switch (idx) {
  case First:
    if (TEST("First")) {
      ++entries;
      assert(EXPECTED("skip", std::numeric_limits<float>::infinity()) == 0);
      const auto text = EXPECTED("text", "abc");
      const auto sign = EXPECTED("signed", INT32_MIN);
      const auto bits = EXPECTED("unsigned", UINT32_MAX);
      const auto pair = EXPECTED("pair", 12, -3);
      const auto real = EXPECTED("float", 0.5f);
      assert(text == 1 && sign == 2 && bits == 3 && pair == 4 && real == 5);
      assert(expectedIdx == 6);
      REPORT(real, -0.5f);
      assert(EXPECTED("late", 1) == 0);
      EEND();
      REPORT(pair, 12);
      REPORT(bits, UINT32_MAX);
      REPORT(sign, INT32_MIN);
      REPORT(text, "abc");
      REND();
    }
    ++cycles;
    break;
  case Second:
    if (TEST("Second")) {
      ++entries;
      assert(EXPECTED("zero", 0.0f) == 1);
      assert(EXPECTED("band", 1.0f, -0.5f) == 2);
      assert(EXPECTED("integer", 10, 2.0f) == 3);
      assert(EXPECTED("unsigned", 10u, 0.0f) == 4);
      assert(EXPECTED("wide", 12u, UINT32_MAX) == 5);
      assert(EXPECTED("min", 10u, INT32_MIN) == 6);
      assert(EXPECTED("count", 10, 2) == 7);
      EEND();
      REPORT(7, std::numeric_limits<float>::infinity());
      REPORT(7, 0.0f);
      REND();
    }
    break;
  case Empty:
    if (TEST("Empty")) REND();
    break;
  case External:
    if (TEST("External")) {
      EXPECTED("outside", 42);
      REND();
    }
    break;
  case Terminal: END(); break;
  }
}
static void Command(const char* command) {
  std::string line(command);
  Parse(line.data());
  if (testIdx) PcdLoop(testIdx);
}
int main() {
  assert(!TEST("Idle"));
  Command("G3");
  Command("G1 extra");
  Command("G1x");
  Command("G99");
  Command("G5 A120 B200");
  Command("I A120");
  Command("G2");
  Command("G4");
  assert(testIdx == 0 && initialized == 1 && cleanup == 1);
  assert(output == "N4 Fixture\nERR Unexpected arguments\nERR Invalid command\nERR Unknown command\nERR Unknown command\nERR Invalid command\nT0\nPONG\n");
  output.clear();
  Command("G1");
  PcdLoop(testIdx);
  assert(entries == 1 && cycles == 2);
  Command("G1");
  PcdLoop(testIdx);
  assert(entries == 2);
  Command("G1");
  Command("G1");
  Command("G1");
  assert(testIdx == 0 && cleanup == 2 && !TEST("Idle"));
  assert(output == "T1 First\nE1 text abc\nE2 signed -2147483648\nE3 unsigned 4294967295\n"
                   "E4 pair 12 T3\nE5 float 5e-1\nEEND 5\nR5 -5e-1\nR4 12\nR3 4294967295\n"
                   "R2 -2147483648\nR1 abc\nREND 5\nT2 Second\nE1 zero 0\nE2 band 1e0 T5e-1\nE3 integer 10 T2e0\n"
                   "E4 unsigned 10 T0\nE5 wide 12 T4294967295\nE6 min 10 T2147483648\nE7 count 10 T2\n"
                   "EEND 7\nR7 0\nREND 1\nT3 Empty\nEEND 0\nREND 0\n"
                   "T4 External\nE1 outside 42\nEEND 1\nREND 0\nEND\n");
  Command("G1");
  output.clear();
  Command("G0");
  assert(testIdx == 0 && cleanup == 3 && initialized == 1);
  Command("G2");
  assert(output == "ABORTED\nT0\n");
  Command("G1");
  output.clear();
  Command("G3");
  assert(testIdx == 0 && cleanup == 4 && initialized == 2);
  assert(output == "N4 Fixture\n");
}
