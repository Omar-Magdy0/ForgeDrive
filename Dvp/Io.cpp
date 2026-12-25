#include "Io.h"
bool   Io_Init() { return false; }
void   Io_Flush() {}
size_t Io_Write(const void* data, size_t size) { return 0; }
size_t Io_Read(void* data, size_t size) { return 0; }
size_t Io_WriteBlocking(const void* data, size_t size, uint32_t timeout_ms) { return 0; }
size_t Io_ReadBlocking(void* data, size_t size, uint32_t timeout_ms) { return 0; }
size_t Io_ReadUntil(void* data, size_t size, char delim, uint32_t timeout_ms) { return 0; }