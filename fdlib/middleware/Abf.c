#include "Abf.h"
#include <string.h>

// Adding 0x7f to each low seven-bit field cannot carry across lanes.
// Only an all-zero byte leaves its high bit clear in all three terms.
static uintptr_t zeroMask(uintptr_t word) {
  const uintptr_t low = UINTPTR_MAX / 255 * 127;
  return ~(((word & low) + low) | word | low);
}

static unsigned firstZero(uintptr_t mask) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  return (unsigned)__builtin_ctzll(mask) / 8;
#elif defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
  return (unsigned)__builtin_clzll(mask) / 8 - (sizeof(unsigned long long) - sizeof(mask));
#else
  unsigned char bytes[sizeof mask];
  memcpy(bytes, &mask, sizeof mask);
  unsigned i = 0;
  while (!bytes[i]) ++i;
  return i;
#endif
}

static unsigned literalRun(const unsigned char* src, unsigned char* dst, unsigned count) {
  unsigned i = 0;
  while (count - i >= sizeof(uintptr_t)) {
    uintptr_t word;
    memcpy(&word, src + i, sizeof word);
    if (zeroMask(word)) break;
    if (dst) memcpy(dst + i, &word, sizeof word);
    i += sizeof word;
  }
  while (i < count && src[i]) {
    if (dst) dst[i] = src[i];
    ++i;
  }
  return i;
}

// ============================================
// CRC-8/AUTOSAR Lookup Table
// ============================================
static const unsigned char CRC8_AUTOSAR_LUT[] =
    {0x00, 0x2F, 0x5E, 0x71, 0xBC, 0x93, 0xE2, 0xCD, 0x57, 0x78, 0x09, 0x26, 0xEB, 0xC4, 0xB5, 0x9A, 0xAE, 0x81, 0xF0, 0xDF, 0x12, 0x3D, 0x4C, 0x63, 0xF9, 0xD6,
     0xA7, 0x88, 0x45, 0x6A, 0x1B, 0x34, 0x73, 0x5C, 0x2D, 0x02, 0xCF, 0xE0, 0x91, 0xBE, 0x24, 0x0B, 0x7A, 0x55, 0x98, 0xB7, 0xC6, 0xE9, 0xDD, 0xF2, 0x83, 0xAC,
     0x61, 0x4E, 0x3F, 0x10, 0x8A, 0xA5, 0xD4, 0xFB, 0x36, 0x19, 0x68, 0x47, 0xE6, 0xC9, 0xB8, 0x97, 0x5A, 0x75, 0x04, 0x2B, 0xB1, 0x9E, 0xEF, 0xC0, 0x0D, 0x22,
     0x53, 0x7C, 0x48, 0x67, 0x16, 0x39, 0xF4, 0xDB, 0xAA, 0x85, 0x1F, 0x30, 0x41, 0x6E, 0xA3, 0x8C, 0xFD, 0xD2, 0x95, 0xBA, 0xCB, 0xE4, 0x29, 0x06, 0x77, 0x58,
     0xC2, 0xED, 0x9C, 0xB3, 0x7E, 0x51, 0x20, 0x0F, 0x3B, 0x14, 0x65, 0x4A, 0x87, 0xA8, 0xD9, 0xF6, 0x6C, 0x43, 0x32, 0x1D, 0xD0, 0xFF, 0x8E, 0xA1, 0xE3, 0xCC,
     0xBD, 0x92, 0x5F, 0x70, 0x01, 0x2E, 0xB4, 0x9B, 0xEA, 0xC5, 0x08, 0x27, 0x56, 0x79, 0x4D, 0x62, 0x13, 0x3C, 0xF1, 0xDE, 0xAF, 0x80, 0x1A, 0x35, 0x44, 0x6B,
     0xA6, 0x89, 0xF8, 0xD7, 0x90, 0xBF, 0xCE, 0xE1, 0x2C, 0x03, 0x72, 0x5D, 0xC7, 0xE8, 0x99, 0xB6, 0x7B, 0x54, 0x25, 0x0A, 0x3E, 0x11, 0x60, 0x4F, 0x82, 0xAD,
     0xDC, 0xF3, 0x69, 0x46, 0x37, 0x18, 0xD5, 0xFA, 0x8B, 0xA4, 0x05, 0x2A, 0x5B, 0x74, 0xB9, 0x96, 0xE7, 0xC8, 0x52, 0x7D, 0x0C, 0x23, 0xEE, 0xC1, 0xB0, 0x9F,
     0xAB, 0x84, 0xF5, 0xDA, 0x17, 0x38, 0x49, 0x66, 0xFC, 0xD3, 0xA2, 0x8D, 0x40, 0x6F, 0x1E, 0x31, 0x76, 0x59, 0x28, 0x07, 0xCA, 0xE5, 0x94, 0xBB, 0x21, 0x0E,
     0x7F, 0x50, 0x9D, 0xB2, 0xC3, 0xEC, 0xD8, 0xF7, 0x86, 0xA9, 0x64, 0x4B, 0x3A, 0x15, 0x8F, 0xA0, 0xD1, 0xFE, 0x33, 0x1C, 0x6D, 0x42};
// ============================================
// CRC-8/AUTOSAR Calculator
// ============================================
unsigned char Crc8CalculateAutosar(const unsigned char* data, unsigned char len) {
  unsigned char crc = 0xFF; // AUTOSAR init = 0xFF
  for (unsigned char i = 0; i < len; i++) { crc = CRC8_AUTOSAR_LUT[crc ^ data[i]]; }
  return crc ^ 0xFF; // AUTOSAR xorout = 0xFF
}
static unsigned char headerCrc(const unsigned char* hdr) {
  unsigned char crc = Crc8CalculateAutosar(hdr + 1, 3);
  return crc ? crc : 0xff;
}

void Abf_InitReader(AbfReader* reader) {
  reader->state    = AbfReadState_HuntSync;
  reader->hdrPos   = 0;
  reader->bBufPos  = 0;
  reader->nextZero = 0;
}

AbfHdr Abf_HdrDecode(const unsigned char* hdr) {
  AbfHdr ret;
  ret.sync      = hdr[0];
  ret.id        = hdr[1];
  ret.sz        = hdr[2];
  ret.mcobsCode = hdr[3];
  ret.crc       = hdr[4];
  return ret;
}

AbfErr Abf_Write(unsigned char* hdr, unsigned char* pBuf, unsigned char pBufSz, unsigned char id) {
  if (!id || !pBufSz || pBufSz > ABF_MAX_PAYLOAD) return AbfErr_Unkown;
  hdr[0] = 0;
  hdr[1] = id;
  hdr[2] = pBufSz;

  // Each zero stores the distance to the next zero or the end of the payload.
  unsigned char* code = hdr + 3;
  unsigned start = 0;
  unsigned i = 0;
  while (pBufSz - i >= sizeof(uintptr_t)) {
    uintptr_t word;
    memcpy(&word, pBuf + i, sizeof word);
    if (!word) {
      // Close the previous distance. The last lane remains pending until
      // the next zero or the end of the payload determines its distance.
      *code = (unsigned char)(i + 1 - start);
      const uintptr_t ones = UINTPTR_MAX / 255;
      memcpy(pBuf + i, &ones, sizeof ones);
      i += sizeof word;
      code = pBuf + i - 1;
      start = i;
      continue;
    }
    uintptr_t mask = zeroMask(word);
    while (mask) {
      unsigned index = i + firstZero(mask);
      *code = (unsigned char)(index + 1 - start);
      code = pBuf + index;
      start = index + 1;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
      mask &= mask - 1;
#else
      ((unsigned char*)&mask)[index - i] = 0;
#endif
    }
    i += sizeof word;
  }
  for (; i < pBufSz; ++i) {
    if (!pBuf[i]) {
      *code = (unsigned char)(i + 1 - start);
      code = pBuf + i;
      start = i + 1;
    }
  }
  *code  = (unsigned char)(pBufSz + 1 - start);
  hdr[4] = headerCrc(hdr);
  return AbfErr_Ok;
}

static AbfReadEvent failRead(AbfReader* reader, AbfRead* read, AbfErr err) {
  Abf_InitReader(reader);
  read->err = err;
  return AbfReadEvent_Err;
}

static void startHeader(AbfReader* reader, AbfRead* read) {
  reader->state    = AbfReadState_ReadHdr;
  reader->hdrPos   = 1;
  reader->bBufPos  = 0;
  reader->nextZero = 0;
  read->hdr[0]     = 0;
}

AbfReadEvent Abf_Read(AbfReader* reader, const unsigned char* data, uint16_t length, AbfRead* read) {
  unsigned pos = 0;
  read->err = AbfErr_Ok;
  if (reader->state == AbfReadState_HuntSync) {
    pos = literalRun(data, NULL, length);
    if (pos == length) {
      read->pos = length;
      return AbfReadEvent_None;
    }
    ++pos;
    startHeader(reader, read);
  }

  if (reader->state == AbfReadState_ReadHdr) {
    while (reader->hdrPos < ABF_HDR_SZ && pos < length) {
      unsigned char byte = data[pos++];
      if (!byte) {
        startHeader(reader, read);
        read->pos = (uint16_t)pos;
        read->err = AbfErr_InvalidHdr;
        return AbfReadEvent_Err;
      }
      read->hdr[reader->hdrPos++] = byte;
    }
    read->pos = (uint16_t)pos;
    if (reader->hdrPos < ABF_HDR_SZ) return AbfReadEvent_None;

    const unsigned size = read->hdr[2];
    if (headerCrc(read->hdr) != read->hdr[4]) return failRead(reader, read, AbfErr_HdrCrc);
    if (size > ABF_MAX_PAYLOAD) return failRead(reader, read, AbfErr_InvalidHdr);
    if (read->hdr[3] > size + 1) return failRead(reader, read, AbfErr_InvalidMcobs);
    if (size > read->bBufSz) return failRead(reader, read, AbfErr_RxBufSz);
    reader->nextZero = read->hdr[3] - 1;
    reader->state    = AbfReadState_ReadPayload;
  }

  // Keep the cursors local so the inner loop needs no state dispatch or
  // per-byte stores to the reader. Every code must land at or before size.
  const unsigned size = read->hdr[2];
  unsigned out  = reader->bBufPos;
  unsigned next = reader->nextZero;
  while (out < size && pos < length) {
    if (out < next) {
      unsigned count = next - out;
      if (count > length - pos) count = length - pos;
      unsigned copied = 0;
      // Preserve forward byte copying when output starts inside a source word.
      uintptr_t offset = (uintptr_t)(read->bBuf + out) - (uintptr_t)(data + pos);
      if (count >= sizeof(uintptr_t) && (!offset || offset >= sizeof(uintptr_t))) {
        copied = literalRun(data + pos, read->bBuf + out, count);
      } else {
        while (copied < count && data[pos + copied]) {
          read->bBuf[out + copied] = data[pos + copied];
          ++copied;
        }
      }
      pos += copied;
      out += copied;
      if (out == size || pos == length) break;
    }
    unsigned char byte = data[pos++];
    if (!byte) {
      read->pos = (uint16_t)pos;
      read->err = AbfErr_PayloadIncomplete;
      startHeader(reader, read);
      return AbfReadEvent_Err;
    }
    next += byte;
    if (next > size) {
      read->pos = (uint16_t)pos;
      return failRead(reader, read, AbfErr_InvalidMcobs);
    }
    read->bBuf[out++] = 0;
  }
  read->pos = (uint16_t)pos;
  if (out == size) {
    Abf_InitReader(reader);
    return AbfReadEvent_Frame;
  }
  reader->bBufPos  = (unsigned char)out;
  reader->nextZero = (unsigned char)next;
  return AbfReadEvent_None;
}
