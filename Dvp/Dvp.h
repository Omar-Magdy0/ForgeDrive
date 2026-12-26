#pragma once
#include <cstddef>
#include <cstdint>
typedef enum { FdType_None = 0, FdType_Int32, FdType_Uint32, FdType_Float32, FdType_String } DType;
struct Arg {
  char        p;
  const char* val;
};
enum Command {
  CMD_ABORT  = 0,
  CMD_STEP   = 1,
  CMD_STATUS = 2,
  CMD_RESET  = 3,
  CMD_PING   = 4,
};
struct PcdInfo {
  const char* id;
  uint32_t    count;
};
constexpr size_t rxBufSz = 64;
constexpr size_t MaxArgs = 16;
extern Arg       arg[MaxArgs];
extern char      rxBuf[rxBufSz];
extern size_t    argc;
PcdInfo          PcdInit();
void             PcdCommand(uint32_t num);
void             PcdLoop(uint32_t idx);
void             PcdDeinit();
void             Parse(char* data);
void             OnCommand(unsigned int num);
bool             ParseInt32(const char* s, int32_t& out);
bool             ParseUint32(const char* s, uint32_t& out);
bool             ParseFloat(const char* s, float& out);
int32_t          GetInt32(char p, int32_t def = 0);
uint32_t         GetUint32(char p, uint32_t def = 0);
float            GetFloat(char p, float def = 0.0f);
const char*      GetString(char p, const char* def = nullptr);
void             WriteStatus();
extern uint32_t  testIdx;
extern uint32_t  testIdxLast;
extern uint32_t  expectedIdx;
bool             TEST(const char* name);
uint32_t         EXPECTED(const char* name, const char* val);
uint32_t         EXPECTED(const char* name, int32_t val);
uint32_t         EXPECTED(const char* name, int32_t val, int32_t tolerance);
uint32_t         EXPECTED(const char* name, int32_t val, uint32_t tolerance);
uint32_t         EXPECTED(const char* name, int32_t val, float tolerance);
uint32_t         EXPECTED(const char* name, uint32_t val);
uint32_t         EXPECTED(const char* name, uint32_t val, int32_t tolerance);
uint32_t         EXPECTED(const char* name, uint32_t val, uint32_t tolerance);
uint32_t         EXPECTED(const char* name, uint32_t val, float tolerance);
uint32_t         EXPECTED(const char* name, float val);
uint32_t         EXPECTED(const char* name, float val, float tolerance);
void             REPORT(uint32_t idx, const char* val);
void             REPORT(uint32_t idx, int32_t val);
void             REPORT(uint32_t idx, uint32_t val);
void             REPORT(uint32_t idx, float val);
void             EEND();
void             REND();
void             END();
void             ERR(const char* msg);
void             Io_Flush();
bool             Io_Init();
size_t           Io_Available();
size_t           Io_Write(const void* data, size_t size);
size_t           Io_Read(void* data, size_t size);
size_t           Io_WriteBlk(const void* data, size_t size, uint32_t timeout_ms);
size_t           Io_ReadBlk(void* data, size_t size, uint32_t timeout_ms);
size_t           Io_ReadUntil(void* data, size_t size, char delim, uint32_t timeout_ms);
