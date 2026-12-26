#include "Dvp.h"
#include "Drv.h"
#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
void        FdDrv_OnSysTick(uint32_t elapsed_ms) { FdDrv_IncTick(elapsed_ms); }
static void RxProcess();
static void WriteStr(const char* str);
static void WriteChar(char c);
static void WriteUint32(uint32_t val);
static void FinishLine();
int         main() {
  FdDrv_Init(&DRV);
  if (!FdDrv_SysTickInit(1) || !Io_Init()) return 1;
  PcdInit();
  while (1) {
    RxProcess();
    if (testIdx) {
      PcdLoop(testIdx);
      EEND();
    }
  }
}
Arg             arg[MaxArgs];
char            rxBuf[rxBufSz];
size_t          argc = 0;
static uint32_t reportCount;
static void     Stop() {
  testIdx     = 0;
  testIdxLast = 0;
  expectedIdx = 0;
  reportCount = 0;
  PcdDeinit();
}
void OnCommand(unsigned int cmd) {
  if (cmd <= CMD_PING && argc) return ERR("Unexpected arguments");
  switch (cmd) {
  case CMD_ABORT:
    Stop();
    WriteStr("ABORTED");
    return FinishLine();
  case CMD_STEP: ++testIdx; return;
  case CMD_STATUS: return WriteStatus();
  case CMD_RESET: {
    Stop();
    const PcdInfo info = PcdInit();
    WriteChar('N');
    WriteUint32(info.count);
    WriteChar(' ');
    WriteStr(info.id);
    return FinishLine();
  }
  case CMD_PING: WriteStr("PONG"); return FinishLine();
  default: PcdCommand(cmd); break;
  }
}
static void RxProcess() {
  static size_t rxPos   = 0;
  static bool   invalid = false;
  char          c;
  while (Io_Read(&c, 1) == 1) {
    if (c == '\r') continue;
    if (c == '\n') {
      if (invalid) ERR("Invalid command");
      else if (rxPos) {
        rxBuf[rxPos] = '\0';
        Parse(rxBuf);
      }
      rxPos   = 0;
      invalid = false;
      return; // Let the procedure observe each command before reading the next.
    } else if (c != '\0' && rxPos < rxBufSz - 1) {
      rxBuf[rxPos++] = c;
    } else {
      invalid = true;
    }
  }
}
void Parse(char* data) {
  argc = 0;
  if (!data || *data++ != 'G') return ERR("Invalid command");
  char* end;
  if (!isdigit((unsigned char)*data)) return ERR("Invalid command");
  errno             = 0;
  unsigned long num = strtoul(data, &end, 10);
  if (errno == ERANGE || num > UINT_MAX) return ERR("Invalid command");
  data = end;
  if (*data && !isspace((unsigned char)*data)) return ERR("Invalid command");
  while (*data) {
    while (isspace((unsigned char)*data)) ++data;
    if (!*data) break;
    if (argc >= MaxArgs) return ERR("Invalid command");
    Arg& a = arg[argc];
    a.p    = (*data >= 'A' && *data <= 'Z') ? *data++ : '\0';
    a.val  = data;
    while (*data && !isspace((unsigned char)*data)) ++data;
    if (*data) *data++ = '\0';
    if (!*a.val) return ERR("Invalid command");
    ++argc;
  }
  OnCommand((unsigned int)num);
}
bool ParseInt32(const char* s, int32_t& out) {
  char* end;
  errno  = 0;
  long v = strtol(s, &end, 10);
  if (end == s || *end || errno == ERANGE || v < INT32_MIN || v > INT32_MAX) return false;
  out = (int32_t)v;
  return true;
}
bool ParseUint32(const char* s, uint32_t& out) {
  if (*s < '0' || *s > '9') return false;
  char* end;
  errno           = 0;
  unsigned long v = strtoul(s, &end, 10);
  if (*end || errno == ERANGE || v > UINT32_MAX) return false;
  out = (uint32_t)v;
  return true;
}
bool ParseFloat(const char* s, float& out) {
  char* end;
  errno         = 0;
  long mantissa = strtol(s, &end, 10);
  if (end == s || errno == ERANGE || mantissa < INT32_MIN || mantissa > INT32_MAX) return false;
  long exp = 0;
  if (*end == 'e' || *end == 'E') {
    s     = end + 1;
    errno = 0;
    exp   = strtol(s, &end, 10);
    if (end == s || errno == ERANGE) return false;
  }
  if (*end || exp > 38 || exp < -38) return false;
  float v = (float)mantissa;
  while (exp > 0) {
    v *= 10.0f;
    --exp;
  }
  while (exp < 0) {
    v *= 0.1f;
    ++exp;
  }
  if (!std::isfinite(v)) return false;
  out = v;
  return true;
}
const Arg* FindArg(char p) {
  for (size_t i = 0; i < argc; ++i)
    if (arg[i].p == p) return &arg[i];
  return nullptr;
}
int32_t GetInt32(char p, int32_t def) {
  const Arg* a = FindArg(p);
  int32_t    v;
  return a && ParseInt32(a->val, v) ? v : def;
}
uint32_t GetUint32(char p, uint32_t def) {
  const Arg* a = FindArg(p);
  uint32_t   v;
  return a && ParseUint32(a->val, v) ? v : def;
}
float GetFloat(char p, float def) {
  const Arg* a = FindArg(p);
  float      v;
  return a && ParseFloat(a->val, v) ? v : def;
}
const char* GetString(char p, const char* def) {
  const Arg* a = FindArg(p);
  return a ? a->val : def;
}
static constexpr uint32_t ReportTimeout_ms = 100;
static void               WriteStr(const char* str) { Io_WriteBlk(str, strlen(str), ReportTimeout_ms); }
static void               WriteChar(char c) { Io_WriteBlk(&c, 1, ReportTimeout_ms); }
static void               WriteUint32(uint32_t val) {
  char   buf[10];
  size_t pos = sizeof(buf);
  do {
    buf[--pos]  = '0' + val % 10;
    val        /= 10;
  } while (val);
  Io_WriteBlk(buf + pos, sizeof(buf) - pos, ReportTimeout_ms);
}
static void WriteInt32(int32_t val) {
  if (val < 0) {
    WriteChar('-');
    WriteUint32(0u - (uint32_t)val);
  } else {
    WriteUint32((uint32_t)val);
  }
}
uint32_t testIdx     = 0;
uint32_t testIdxLast = 0;
uint32_t expectedIdx = 0; // Zero outside the declaration window.
bool     TEST(const char* name) {
  if (!testIdx || testIdx == testIdxLast) return false;
  WriteChar('T');
  WriteUint32(testIdx);
  WriteChar(' ');
  WriteStr(name);
  WriteChar('\n');
  testIdxLast = testIdx;
  expectedIdx = 1;
  reportCount = 0;
  Io_Flush();
  return true;
}
static void WriteValue(const char* val) { WriteStr(val); }
static void WriteValue(uint32_t val) { WriteUint32(val); }
static void WriteValue(int32_t val) { WriteInt32(val); }
static void WriteValue(int32_t mantissa, int32_t exp) {
  WriteInt32(mantissa);
  WriteChar('e');
  WriteInt32(exp);
}
static void WriteValue(float val) {
  if (val == 0.0f) {
    WriteInt32(0);
    return;
  }
  int32_t exp = 0;
  while (std::fabs(val) >= 10000000.0f) {
    val *= 0.1f;
    ++exp;
  }
  while (std::fabs(val) < 1000000.0f) {
    val *= 10.0f;
    --exp;
  }
  int32_t mantissa = (int32_t)(val + (val < 0.0f ? -0.5f : 0.5f));
  while (mantissa % 10 == 0) {
    mantissa /= 10;
    ++exp;
  }
  WriteValue(mantissa, exp);
}
static uint32_t ExpectedHeader(const char* name) {
  if (!expectedIdx) return 0;
  const uint32_t idx = expectedIdx++;
  WriteChar('E');
  WriteUint32(idx);
  WriteChar(' ');
  WriteStr(name);
  WriteChar(' ');
  return idx;
}
static void ReportHeader(uint32_t idx) {
  EEND();
  ++reportCount;
  WriteChar('R');
  WriteUint32(idx);
  WriteChar(' ');
}
static void FinishLine() {
  WriteChar('\n');
  Io_Flush();
}
static void FinishExpected(float tolerance) {
  WriteStr(" T");
  WriteValue(std::fabs(tolerance));
  FinishLine();
}
template <typename Value> static uint32_t ExpectedInteger(const char* name, Value val, uint32_t tolerance) {
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  WriteStr(" T");
  WriteUint32(tolerance);
  FinishLine();
  return idx;
}
static uint32_t Magnitude(int32_t tolerance) { return tolerance < 0 ? 0u - static_cast<uint32_t>(tolerance) : static_cast<uint32_t>(tolerance); }
uint32_t        EXPECTED(const char* name, const char* val) {
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  FinishLine();
  return idx;
}
void REPORT(uint32_t idx, const char* val) {
  ReportHeader(idx);
  WriteValue(val);
  FinishLine();
}
uint32_t EXPECTED(const char* name, int32_t val) {
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  FinishLine();
  return idx;
}
uint32_t EXPECTED(const char* name, int32_t val, int32_t tolerance) { return ExpectedInteger(name, val, Magnitude(tolerance)); }
uint32_t EXPECTED(const char* name, int32_t val, uint32_t tolerance) { return ExpectedInteger(name, val, tolerance); }
uint32_t EXPECTED(const char* name, int32_t val, float tolerance) {
  if (!std::isfinite(tolerance)) return 0;
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  FinishExpected(tolerance);
  return idx;
}
void REPORT(uint32_t idx, int32_t val) {
  ReportHeader(idx);
  WriteValue(val);
  FinishLine();
}
uint32_t EXPECTED(const char* name, uint32_t val) {
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  FinishLine();
  return idx;
}
uint32_t EXPECTED(const char* name, uint32_t val, int32_t tolerance) { return ExpectedInteger(name, val, Magnitude(tolerance)); }
uint32_t EXPECTED(const char* name, uint32_t val, uint32_t tolerance) { return ExpectedInteger(name, val, tolerance); }
uint32_t EXPECTED(const char* name, uint32_t val, float tolerance) {
  if (!std::isfinite(tolerance)) return 0;
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  FinishExpected(tolerance);
  return idx;
}
void REPORT(uint32_t idx, uint32_t val) {
  ReportHeader(idx);
  WriteValue(val);
  FinishLine();
}
uint32_t EXPECTED(const char* name, float val) {
  if (!std::isfinite(val)) return 0;
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  FinishLine();
  return idx;
}
uint32_t EXPECTED(const char* name, float val, float tolerance) {
  if (!std::isfinite(val) || !std::isfinite(tolerance)) return 0;
  const uint32_t idx = ExpectedHeader(name);
  if (!idx) return 0;
  WriteValue(val);
  FinishExpected(tolerance);
  return idx;
}
void REPORT(uint32_t idx, float val) {
  if (!std::isfinite(val)) return;
  ReportHeader(idx);
  WriteValue(val);
  FinishLine();
}
void EEND() {
  if (!expectedIdx) return;
  WriteStr("EEND ");
  WriteUint32(expectedIdx - 1);
  expectedIdx = 0;
  FinishLine();
}
void REND() {
  EEND();
  WriteStr("REND ");
  WriteUint32(reportCount);
  FinishLine();
}
void END() {
  Stop();
  WriteStr("END\n");
  Io_Flush();
}
void ERR(const char* msg) {
  WriteStr("ERR ");
  WriteStr(msg);
  WriteChar('\n');
  Io_Flush();
}
void WriteStatus() {
  WriteChar('T');
  WriteUint32(testIdx);
  WriteChar('\n');
  Io_Flush();
}
size_t Io_WriteBlk(const void* data, size_t size, uint32_t timeout_ms) {
  auto*    ptr   = static_cast<const uint8_t*>(data);
  uint32_t start = FdDrv_TickMs();
  size_t   n     = 0;
  while (n < size) {
    n += Io_Write(ptr + n, size - n);
    if (n < size) Io_Flush();
    if (FdDrv_TickMs() - start >= timeout_ms) break;
  }
  return n;
}
size_t Io_ReadBlk(void* data, size_t size, uint32_t timeout_ms) {
  auto*    ptr   = static_cast<uint8_t*>(data);
  uint32_t start = FdDrv_TickMs();
  size_t   n     = 0;
  while (n < size) {
    n += Io_Read(ptr + n, size - n);
    if (FdDrv_TickMs() - start >= timeout_ms) break;
  }
  return n;
}
size_t Io_ReadUntil(void* data, size_t size, char delim, uint32_t timeout_ms) {
  auto*    ptr   = static_cast<uint8_t*>(data);
  uint32_t start = FdDrv_TickMs();
  size_t   n     = 0;
  while (n < size) {
    if (Io_Read(ptr + n, 1)) {
      if (ptr[n++] == static_cast<uint8_t>(delim)) break;
    }
    if (FdDrv_TickMs() - start >= timeout_ms) break;
  }
  return n;
}
