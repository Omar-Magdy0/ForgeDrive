#include "Dvp.h"
#include <cassert>
#include <limits>
#include <string>

static std::string output;
static unsigned cleanup;
static unsigned entries;
static unsigned cycles;

bool Io_Init() { return true; }
void Io_Flush() {}
size_t Io_Read(void*, size_t) { return 0; }
size_t Io_Write(const void* data, size_t size) {
  output.append(static_cast<const char*>(data), size);
  return size;
}
void PcdInit() {}
void PcdCommand(uint32_t) {}
void PcdDeinit() { ++cleanup; }
void PcdLoop(uint32_t idx) {
  switch (idx) {
  case 1:
    if (TEST("First")) {
      ++entries;
      assert(EXPECTED("skip", std::numeric_limits<float>::infinity()) == 0);
      const auto text = EXPECTED("text", "abc");
      const auto sign = EXPECTED("signed", INT32_MIN);
      const auto bits = EXPECTED("unsigned", UINT32_MAX);
      const auto pair = EXPECTED("pair", 12, -3);
      const auto real = EXPECTED("float", 0.5f);
      assert(text == 1 && sign == 2 && bits == 3 && pair == 4 && real == 5);
      REPORT(real, -0.5f);
      REPORT(pair, 12, -3);
      REPORT(bits, UINT32_MAX);
      REPORT(sign, INT32_MIN);
      REPORT(text, "abc");
      assert(expectedIdx == 6);
      OK();
    }
    ++cycles;
    break;
  case 2:
    if (TEST("Second")) {
      ++entries;
      assert(EXPECTED("zero", 0.0f) == 1);
      REPORT(1, 0.0f);
      OK();
    }
    break;
  default: END(); break;
  }
}

int main() {
  assert(!TEST("Idle"));
  OnCommand(CMD_STEP);
  PcdLoop(testIdx);
  PcdLoop(testIdx);
  assert(entries == 1 && cycles == 2);
  OnCommand(CMD_STEP);
  PcdLoop(testIdx);
  PcdLoop(testIdx);
  assert(entries == 2);
  OnCommand(CMD_ABORT);
  assert(testIdx == 0 && cleanup == 1 && !TEST("Idle"));
  assert(output == "OK\nT1 First\nE1 text abc\nE2 signed -2147483648\nE3 unsigned 4294967295\n"
                   "E4 pair 12e-3\nE5 float 5e-1\nR5 -5e-1\nR4 12e-3\nR3 4294967295\n"
                   "R2 -2147483648\nR1 abc\nOK\nOK\nT2 Second\nE1 zero 0\nR1 0\nOK\nOK\n");
}
