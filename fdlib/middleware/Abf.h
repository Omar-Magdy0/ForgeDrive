#pragma once
#include <stdint.h>
/**
 * @brief ABFV0 (Asynchronous Binary Frame version 0)
 *
 * Frame format:
 * [0x00 SYNC_BYTE][1Byte ServiceID][1Byte Payload Size][1Byte MCOBS_CODE][CRC8][MCOBS_ENCODED(Payload)]
 * Total Hdr: 5 bytes (0x00 + Size + ServiceID + MCOBS_Code + CRC8)
 */
/**
 * @brief ABF (Asynchronous Binary Frame) Protocol Handler
 *
 * Handles encoding and decoding of ABF protocol frames with MCOBS encoding
 * and CRC-8 AUTOSAR error detection.
 */
// ================== CONSTANTS ==================
#define ABF_HDR_SZ 5
#ifdef __cplusplus
extern "C" {
#endif
// ================== ENUMS ==================
typedef enum {
  AbfId_Rpc       = 120,
  AbfId_DaqStream = 121,
  AbfId_DaqCodec  = 127,
} AbfId;
typedef enum { AbfErr_Ok = 0, AbfErr_PayloadIncomplete = 1, AbfErr_PayloadLarger = 2, AbfErr_HdrCrc = 3, AbfErr_RxBufSz = 4, AbfErr_Unkown = 255 } AbfErr;
typedef enum {
  AbfReadState_HuntSync    = 0, // Looking for sync byte (0x00)
  AbfReadState_ReadHdr     = 1, // Got sync, expecting length byte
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
  unsigned char hdrPos;
  AbfReadState  state;
  unsigned char bBufPos;
  unsigned char nextZero;
} AbfReader;
// Api accessible
typedef struct {
  AbfErr         err;
  unsigned char  hdr[5];
  unsigned char* bBuf;
  unsigned char  bBufSz;
  unsigned char  pos;
} AbfRead;
unsigned char Crc8CalculateAutosar(const unsigned char* data, unsigned char len);
AbfHdr        Abf_HdrDecode(unsigned char* hdr);
AbfReadEvent  Abf_Read(AbfReader* reader, const unsigned char* data, uint16_t length, AbfRead* read);
AbfErr        Abf_Write(unsigned char* hdr, unsigned char* pBuf, unsigned char pBufSz, unsigned char id);
void          Abf_InitReader(AbfReader* reader);
#ifdef __cplusplus
}
#endif