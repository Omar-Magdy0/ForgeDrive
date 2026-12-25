#pragma once
#include <cstddef>
#include <stddef.h>
#include <stdint.h>
void   Pcd();
bool   Io_Init();
size_t Io_Write(const void* data, size_t size);
void   Io_Flush();
size_t Io_Read(void* data, size_t size);
size_t Io_WriteBlocking(const void* data, size_t size, uint32_t timeout_ms);
size_t Io_ReadBlocking(void* data, size_t size, uint32_t timeout_ms);
size_t Io_ReadUntil(void* data, size_t size, char delim, uint32_t timeout_ms);