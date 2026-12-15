#pragma once
#include <stdint.h>
// ABFv0 wire order: sync (0), service ID, payload size, first MCOBS code,
// header CRC, then the in-place encoded payload. Only sync may be zero.
// CRC-8/AUTOSAR covers ID, size and code. A zero CRC is sent as 0xff.
#define ABF_HDR_SZ 5
#define ABF_MAX_PAYLOAD 254

#ifdef __cplusplus
extern "C" {
#endif
// ================== ENUMS ==================
typedef enum {
  AbfId_Rpc       = 120,
  AbfId_DaqStream = 121,
  AbfId_DaqCodec  = 127,
} AbfId;
typedef enum {
  AbfErr_Ok                = 0,
  AbfErr_PayloadIncomplete = 1,
  AbfErr_PayloadLarger     = 2,
  AbfErr_HdrCrc            = 3,
  AbfErr_RxBufSz           = 4,
  AbfErr_InvalidHdr        = 5,
  AbfErr_InvalidMcobs      = 6,
  AbfErr_Unkown            = 255
} AbfErr;
typedef enum {
  AbfReadState_HuntSync    = 0, // Looking for sync byte (0x00)
  AbfReadState_ReadHdr     = 1, // Got sync, collecting header
  AbfReadState_ReadPayload = 2, // Reading payload data
} AbfReadState;
typedef enum { AbfReadEvent_None = 0, AbfReadEvent_Frame = 1, AbfReadEvent_Err = 2 } AbfReadEvent;
typedef struct {
  unsigned char sync;
  unsigned char sz;
  unsigned char id;
  unsigned char mcobsCode;
  unsigned char crc;
} AbfHdr;
typedef struct {
  AbfReadState  state;
  unsigned char hdrPos;
  unsigned char bBufPos;
  unsigned char nextZero; // Zero-based payload index, or payload size at end.
} AbfReader;

typedef struct {
  AbfErr         err;
  unsigned char  hdr[ABF_HDR_SZ];
  unsigned char* bBuf;
  unsigned char  bBufSz;
  uint16_t       pos;
} AbfRead;
unsigned char Crc8CalculateAutosar(const unsigned char* data, unsigned char len);
AbfHdr        Abf_HdrDecode(const unsigned char* hdr);
void          Abf_InitReader(AbfReader* reader);

// Initialize the reader once. Keep the same read object, bBuf and bBufSz
// across fragments. Each call consumes pos bytes and returns at most one
// event. Resume at data + pos, even after an error. A sync interrupting a
// header or payload starts the next header and counts as consumed.
// Frame exposes hdr and decoded bBuf until reuse. Err sets err.
AbfReadEvent  Abf_Read(AbfReader* reader, const unsigned char* data, uint16_t length, AbfRead* read);

// Encode 1..ABF_MAX_PAYLOAD bytes in place. Supply a separate ABF_HDR_SZ
// byte header and a nonzero ID. Invalid sizes and IDs leave both buffers intact.
AbfErr        Abf_Write(unsigned char* hdr, unsigned char* pBuf, unsigned char pBufSz, unsigned char id);
#ifdef __cplusplus
}
#endif
