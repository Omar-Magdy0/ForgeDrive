#include "Abf.h"
#include <stdio.h>
#include <string.h>

#define CHECK(expr)                                                       \
  do {                                                                    \
    if (!(expr)) {                                                        \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr);          \
      return __LINE__;                                                    \
    }                                                                     \
  } while (0)

typedef unsigned char Byte;
typedef struct {
  AbfReader reader;
  AbfRead out;
  Byte storage[257]; // Guard bytes and room to observe invalid declared sizes safely.
} Rx;

static void init(Rx* rx, Byte capacity) {
  *rx = (Rx){0};
  memset(rx->storage, 0xa5, sizeof rx->storage);
  rx->out.bBuf = rx->storage + 1;
  rx->out.bBufSz = capacity;
  Abf_InitReader(&rx->reader);
}

static AbfReadEvent feed(Rx* rx, const Byte* data, uint16_t n) {
  return Abf_Read(&rx->reader, data, n, &rx->out);
}

// Bitwise reference, independent of the production lookup table.
static Byte crc8(const Byte* data, unsigned n) {
  Byte crc = 0xff;
  while (n--) {
    crc ^= *data++;
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (Byte)((crc << 1) ^ ((crc & 0x80) ? 0x2f : 0));
  }
  return crc ^ 0xff;
}

static void seal(Byte* frame) {
  Byte crc = crc8(frame + 1, 3);
  frame[4] = crc ? crc : 0xff;
}

static const Byte wire[] = {0, 120, 6, 1, 0x1f, 2, 0x80, 1, 2, 0xff, 1};
static const Byte plain[] = {0, 0x80, 0, 0, 0xff, 0};

int abf_wire(void) {
  Byte frame[sizeof wire];
  memcpy(frame + ABF_HDR_SZ, plain, sizeof plain);
  CHECK(Crc8CalculateAutosar((const Byte*)"123456789", 9) == 0xdf);
  CHECK(Abf_Write(frame, frame + ABF_HDR_SZ, sizeof plain, AbfId_Rpc) == AbfErr_Ok);
  CHECK(memcmp(frame, wire, sizeof wire) == 0);
  AbfHdr hdr = Abf_HdrDecode(frame);
  CHECK(hdr.sync == 0 && hdr.id == 120 && hdr.sz == 6 && hdr.mcobsCode == 1 && hdr.crc == 0x1f);
  Byte value = 42;
  CHECK(Abf_Write(frame, &value, 1, 243) == AbfErr_Ok);
  CHECK(crc8(frame + 1, 3) == 0 && frame[4] == 0xff);
  Rx rx;
  init(&rx, 1);
  CHECK(feed(&rx, frame, ABF_HDR_SZ) == AbfReadEvent_None);
  CHECK(feed(&rx, &value, 1) == AbfReadEvent_Frame && rx.out.bBuf[0] == 42);
  return 0;
}

int abf_limits(void) {
  Byte hdr[ABF_HDR_SZ] = {0}, data[255] = {0};
  CHECK(Abf_Write(hdr, data, 0, 1) == AbfErr_Unkown);
  CHECK(Abf_Write(hdr, data, 255, 1) == AbfErr_Unkown);
  CHECK(Abf_Write(hdr, data, 1, 0) == AbfErr_Unkown);
  CHECK(memcmp(hdr, (Byte[ABF_HDR_SZ]){0}, sizeof hdr) == 0);
  CHECK(memcmp(data, (Byte[255]){0}, sizeof data) == 0);
  return 0;
}

static uint32_t next(uint32_t* seed) {
  *seed = *seed * 1664525u + 1013904223u;
  return *seed;
}

static int roundtrip(const Byte* original, Byte n, Byte id, uint32_t* seed) {
  Byte storage[1 + ABF_HDR_SZ + 254 + 1];
  Byte* frame = storage + 1;
  const unsigned total = ABF_HDR_SZ + n;
  storage[0] = frame[total] = 0xa5;
  memcpy(frame + ABF_HDR_SZ, original, n);
  CHECK(Abf_Write(frame, frame + ABF_HDR_SZ, n, id) == AbfErr_Ok);
  CHECK(storage[0] == 0xa5 && frame[total] == 0xa5);
  CHECK(frame[0] == 0 && frame[1] == id && frame[2] == n);
  Byte crc = crc8(frame + 1, 3);
  CHECK(frame[4] == (crc ? crc : 0xff));
  CHECK(memchr(frame + 1, 0, total - 1) == NULL);
  Rx rx;
  init(&rx, n);
  for (unsigned offset = 0; offset < total;) {
    unsigned count = seed ? 1 + (next(seed) >> 24) % 47 : 1;
    if (count > total - offset) count = total - offset;
    AbfReadEvent event = feed(&rx, frame + offset, count);
    offset += count;
    CHECK(event == (offset == total ? AbfReadEvent_Frame : AbfReadEvent_None));
    CHECK(rx.storage[0] == 0xa5 && rx.out.bBuf[n] == 0xa5);
  }
  CHECK(memcmp(rx.out.hdr, frame, ABF_HDR_SZ) == 0);
  CHECK(memcmp(rx.out.bBuf, original, n) == 0);
  CHECK(rx.reader.state == AbfReadState_HuntSync && rx.reader.hdrPos == 0 && rx.reader.nextZero == 0);
  return 0;
}

int abf_roundtrip(void) {
  Byte data[254];
  for (unsigned n = 1; n <= sizeof data; ++n) {
    memset(data, 0, n);
    CHECK(roundtrip(data, n, 1, NULL) == 0);
    memset(data, 0xff, n);
    CHECK(roundtrip(data, n, 255, NULL) == 0);
    for (unsigned i = 0; i < n; ++i) data[i] = (Byte)(i + n);
    CHECK(roundtrip(data, n, n, NULL) == 0);
  }
  return 0;
}

int abf_splits(void) {
  for (unsigned split = 0; split < sizeof wire; ++split) {
    Rx rx;
    init(&rx, sizeof plain);
    CHECK(feed(&rx, wire, split) == AbfReadEvent_None && rx.out.pos == split);
    CHECK(rx.reader.state == (split == 0 ? AbfReadState_HuntSync :
                              split < ABF_HDR_SZ ? AbfReadState_ReadHdr : AbfReadState_ReadPayload));
    if (split >= ABF_HDR_SZ) CHECK(rx.reader.bBufPos == split - ABF_HDR_SZ);
    CHECK(feed(&rx, wire, 0) == AbfReadEvent_None && rx.out.pos == 0);
    CHECK(feed(&rx, wire + split, sizeof wire - split) == AbfReadEvent_Frame);
    CHECK(memcmp(rx.out.bBuf, plain, sizeof plain) == 0);
    CHECK(feed(&rx, wire, 0) == AbfReadEvent_None);
  }
  return 0;
}

// ABF returns events. The caller synchronously dispatches them, as in
// LaunchFdmc and Sys. Snapshot values here because the next read reuses out.
typedef struct {
  unsigned frames, errors;
  unsigned count;
  int order[5];
} Capture;

static int dispatch(Capture* capture, Rx* rx, AbfReadEvent event) {
  if (event == AbfReadEvent_Err && rx->out.err == AbfErr_PayloadIncomplete) {
    CHECK(rx->reader.state == AbfReadState_ReadHdr && rx->reader.hdrPos == 1);
  } else {
    CHECK(rx->reader.state == AbfReadState_HuntSync);
  }
  CHECK(capture->count < sizeof capture->order / sizeof capture->order[0]);
  if (event == AbfReadEvent_Frame) {
    AbfHdr hdr = Abf_HdrDecode(rx->out.hdr);
    CHECK(rx->out.err == AbfErr_Ok);
    CHECK(hdr.sz == sizeof plain && memcmp(rx->out.bBuf, plain, sizeof plain) == 0);
    capture->order[capture->count++] = hdr.id;
    ++capture->frames;
  } else {
    CHECK(event == AbfReadEvent_Err);
    capture->order[capture->count++] = -(int)rx->out.err;
    ++capture->errors;
  }
  return 0;
}

int abf_events(void) {
  Byte stream[64] = {0x55, 0x80};
  size_t end = 2;
  memcpy(stream + end, wire, sizeof wire);
  stream[end + 4] ^= 1;
  end += sizeof wire;
  memcpy(stream + end, wire, sizeof wire);
  end += sizeof wire;
  memcpy(stream + end, wire, sizeof wire);
  stream[end + 1] = AbfId_DaqStream;
  seal(stream + end);
  end += sizeof wire;
  memcpy(stream + end, wire, ABF_HDR_SZ + 1);
  end += ABF_HDR_SZ + 1;
  memcpy(stream + end, wire, sizeof wire);
  end += sizeof wire;
  const int expected[] = {-AbfErr_HdrCrc, AbfId_Rpc, AbfId_DaqStream, -AbfErr_PayloadIncomplete, AbfId_Rpc};
  for (size_t chunk = 1; chunk <= end; ++chunk) {
    Rx rx;
    init(&rx, sizeof plain);
    Capture capture = {0};
    size_t offset = 0;
    while (offset < end) {
      size_t limit = offset + chunk < end ? offset + chunk : end;
      while (offset < limit) {
        AbfReadEvent event = feed(&rx, stream + offset, limit - offset);
        CHECK(rx.out.pos > 0 && rx.out.pos <= limit - offset);
        offset += rx.out.pos;
        if (event == AbfReadEvent_None) CHECK(offset == limit);
        else CHECK(dispatch(&capture, &rx, event) == 0);
      }
    }
    CHECK(capture.frames == 3 && capture.errors == 2);
    for (unsigned i = 0; i < capture.count; ++i) CHECK(capture.order[i] == expected[i]);
  }
  return 0;
}

int abf_buffers(void) {
  Rx rx;
  for (unsigned capacity = 0; capacity < sizeof plain; ++capacity) {
    init(&rx, capacity);
    CHECK(feed(&rx, wire, sizeof wire) == AbfReadEvent_Err && rx.out.err == AbfErr_RxBufSz);
    CHECK(rx.reader.state == AbfReadState_HuntSync);
    for (unsigned i = 0; i < sizeof rx.storage; ++i) CHECK(rx.storage[i] == 0xa5);
  }
  rx.out.bBufSz = sizeof plain;
  Byte scratch[sizeof wire];
  memcpy(scratch, wire, sizeof wire);
  CHECK(feed(&rx, scratch, 7) == AbfReadEvent_None);
  memset(scratch, 0, sizeof scratch); // Prior input can be released between calls.
  CHECK(feed(&rx, wire + 7, sizeof wire - 7) == AbfReadEvent_Frame);
  Byte saved[sizeof plain];
  memcpy(saved, rx.out.bBuf, sizeof saved);
  CHECK(memcmp(saved, plain, sizeof saved) == 0);
  Byte value = 0x42;
  CHECK(Abf_Write(scratch, &value, 1, 1) == AbfErr_Ok);
  CHECK(feed(&rx, scratch, ABF_HDR_SZ) == AbfReadEvent_None);
  CHECK(memcmp(saved, rx.out.bBuf, sizeof saved) == 0);
  CHECK(feed(&rx, &value, 1) == AbfReadEvent_Frame);
  CHECK(rx.out.bBuf[0] == value && saved[0] == 0);
  return 0;
}

int abf_instances(void) {
  Rx a, b;
  init(&a, sizeof plain);
  init(&b, 2);
  Byte other[] = {0, 0, 0, 0, 0, 42, 0};
  CHECK(Abf_Write(other, other + ABF_HDR_SZ, 2, AbfId_DaqStream) == AbfErr_Ok);
  CHECK(feed(&a, wire, 7) == AbfReadEvent_None);
  CHECK(feed(&b, other, 2) == AbfReadEvent_None);
  CHECK(feed(&a, wire + 7, sizeof wire - 7) == AbfReadEvent_Frame);
  // A synchronous handler can drive another reader without invalidating A.
  CHECK(feed(&b, other + 2, sizeof other - 2) == AbfReadEvent_Frame);
  CHECK(b.out.bBuf[0] == 42 && b.out.bBuf[1] == 0);
  CHECK(a.out.hdr[1] == AbfId_Rpc && b.out.hdr[1] == AbfId_DaqStream);
  CHECK(memcmp(a.out.bBuf, plain, sizeof plain) == 0);
  CHECK(feed(&b, other, 6) == AbfReadEvent_None);
  Abf_InitReader(&b.reader);
  CHECK(feed(&b, other, sizeof other) == AbfReadEvent_Frame);
  return 0;
}

int abf_random(void) {
  uint32_t seed = 0xabc01234;
  Byte data[254];
  Rx rx;
  init(&rx, 254);
  for (unsigned trial = 0; trial < 1000; ++trial) {
    unsigned n = 1 + (next(&seed) >> 16) % 254;
    for (unsigned i = 0; i < n; ++i) data[i] = next(&seed) >> 24;
    Byte id = 1 + (next(&seed) >> 16) % 255;
    int failure = roundtrip(data, n, id, &seed);
    if (failure) {
      fprintf(stderr, "seed 0xabc01234, trial %u, size %u, id %u\n", trial, n, id);
      return failure;
    }
    // Single-byte feeds make every byte observable, including unexpected sync.
    for (unsigned i = 0; i < n; ++i) {
      AbfReadEvent event = feed(&rx, data + i, 1);
      CHECK(event == AbfReadEvent_None || event == AbfReadEvent_Frame || event == AbfReadEvent_Err);
      CHECK(rx.reader.state <= AbfReadState_ReadPayload);
      CHECK(rx.reader.hdrPos <= ABF_HDR_SZ);
      CHECK(rx.storage[0] == 0xa5 && rx.out.bBuf[254] == 0xa5);
      CHECK(rx.out.pos == 1);
      if (event != AbfReadEvent_None) {
        if (data[i] == 0) {
          CHECK(event == AbfReadEvent_Err && rx.reader.state == AbfReadState_ReadHdr);
          CHECK(rx.out.err == AbfErr_InvalidHdr || rx.out.err == AbfErr_PayloadIncomplete);
        } else {
          CHECK(rx.reader.state == AbfReadState_HuntSync);
        }
      }
    }
  }
  Abf_InitReader(&rx.reader);
  CHECK(feed(&rx, wire, sizeof wire) == AbfReadEvent_Frame);
  return 0;
}

int abf_integrity(void) {
  Byte frame[sizeof wire];
  Rx rx;
  init(&rx, sizeof plain);
  for (unsigned i = 1; i < ABF_HDR_SZ; ++i) {
    memcpy(frame, wire, sizeof wire);
    frame[i] ^= 0x40;
    CHECK(feed(&rx, frame, sizeof frame) == AbfReadEvent_Err && rx.out.err == AbfErr_HdrCrc);
    CHECK(feed(&rx, wire, sizeof wire) == AbfReadEvent_Frame);
  }
  memcpy(frame, wire, sizeof wire);
  frame[6] ^= 1; // Payload values have no CRC in ABFv0.
  CHECK(feed(&rx, frame, sizeof frame) == AbfReadEvent_Frame);
  CHECK(rx.out.bBuf[1] == (plain[1] ^ 1));
  return 0;
}

int abf_progress(void) {
  Rx rx;
  init(&rx, sizeof plain);
  CHECK(feed(&rx, wire, sizeof wire) == AbfReadEvent_Frame);
  CHECK(rx.out.pos == sizeof wire);
  return 0;
}

int abf_large_chunk(void) {
  Rx rx;
  init(&rx, 1);
  static Byte noise[UINT16_MAX];
  memset(noise, 1, sizeof noise);
  CHECK(feed(&rx, noise, 256) == AbfReadEvent_None && rx.out.pos == 256);
  CHECK(feed(&rx, noise, sizeof noise) == AbfReadEvent_None && rx.out.pos == sizeof noise);
  return 0;
}

int abf_zero_length(void) {
  Rx rx;
  init(&rx, 1);
  Byte frame[] = {0, 1, 0, 1, 0, 1, 1};
  seal(frame);
  AbfReadEvent event = feed(&rx, frame, sizeof frame);
  CHECK(rx.out.bBuf[0] == 0xa5 && rx.out.bBuf[1] == 0xa5);
  CHECK(event == AbfReadEvent_Err && rx.out.err == AbfErr_InvalidHdr && rx.out.pos == 3);
  return 0;
}

int abf_invalid_id(void) {
  Rx rx;
  init(&rx, 1);
  Byte frame[] = {0, 0, 1, 2, 0, 42};
  seal(frame);
  CHECK(feed(&rx, frame, sizeof frame) == AbfReadEvent_Err);
  CHECK(rx.out.err == AbfErr_InvalidHdr && rx.out.pos == 2);
  return 0;
}

int abf_invalid_size(void) {
  Rx rx;
  init(&rx, 255);
  Byte hdr[] = {0, 1, 255, 1, 0};
  seal(hdr);
  CHECK(feed(&rx, hdr, sizeof hdr) == AbfReadEvent_Err && rx.out.err == AbfErr_InvalidHdr);
  return 0;
}

int abf_bad_code(void) {
  Rx rx;
  init(&rx, 1);
  Byte frame[] = {0, 1, 1, 3, 0, 42};
  seal(frame);
  CHECK(feed(&rx, frame, ABF_HDR_SZ) == AbfReadEvent_Err);
  CHECK(rx.out.err == AbfErr_InvalidMcobs && rx.out.pos == ABF_HDR_SZ);
  CHECK(rx.out.bBuf[0] == 0xa5);

  // A later distance must also fit, even when the sum would wrap a byte.
  Byte bad[sizeof wire];
  memcpy(bad, wire, sizeof bad);
  bad[7] = 255;
  init(&rx, sizeof plain);
  CHECK(feed(&rx, bad, sizeof bad) == AbfReadEvent_Err);
  CHECK(rx.out.err == AbfErr_InvalidMcobs && rx.out.pos == 8);
  CHECK(rx.out.bBuf[2] == 0xa5);
  CHECK(feed(&rx, wire, sizeof wire) == AbfReadEvent_Frame);
  return 0;
}

int abf_resync(void) {
  for (unsigned cut = 1; cut < sizeof wire; ++cut) {
    Rx rx;
    init(&rx, sizeof plain);
    CHECK(feed(&rx, wire, cut) == AbfReadEvent_None);
    CHECK(feed(&rx, wire, sizeof wire) == AbfReadEvent_Err);
    CHECK(rx.out.err == (cut < ABF_HDR_SZ ? AbfErr_InvalidHdr : AbfErr_PayloadIncomplete));
    CHECK(rx.out.pos == 1 && rx.reader.state == AbfReadState_ReadHdr && rx.reader.hdrPos == 1);
    for (unsigned i = 1; i < sizeof wire; ++i) {
      AbfReadEvent event = feed(&rx, wire + i, 1);
      CHECK(event == (i + 1 == sizeof wire ? AbfReadEvent_Frame : AbfReadEvent_None));
      CHECK(rx.out.pos == 1);
    }
    CHECK(memcmp(rx.out.bBuf, plain, sizeof plain) == 0);
  }
  return 0;
}

int abf_words(void) {
  enum { W = sizeof(uintptr_t) };
  Byte bytes[ABF_HDR_SZ + ABF_MAX_PAYLOAD + W];
  Byte decoded[ABF_MAX_PAYLOAD + W];
  Byte original[ABF_MAX_PAYLOAD];
  Byte expected[ABF_HDR_SZ + ABF_MAX_PAYLOAD];
  for (unsigned n = 1; n <= ABF_MAX_PAYLOAD; ++n) {
    for (unsigned pattern = 0; pattern < W + 5; ++pattern) {
      for (unsigned i = 0; i < n; ++i) {
        original[i] = pattern == W || i % W == pattern ? 0 : 1;
        if (pattern == W + 1) original[i] = (Byte)(i * 37 + n);
        // A full zero word between literal runs, then between mixed words.
        if (pattern >= W + 3) {
          unsigned begin = pattern == W + 3 ? W : W - 1;
          unsigned end = pattern == W + 3 ? 2 * W : 3 * W + 1;
          original[i] = i >= begin && i < end ? 0 : 1;
        }
      }
      expected[0] = 0;
      expected[1] = 121;
      expected[2] = (Byte)n;
      Byte* code = expected + 3;
      unsigned start = 0;
      for (unsigned i = 0; i < n; ++i) {
        expected[ABF_HDR_SZ + i] = original[i];
        if (!original[i]) {
          *code = (Byte)(i + 1 - start);
          code = expected + ABF_HDR_SZ + i;
          start = i + 1;
        }
      }
      *code = (Byte)(n + 1 - start);
      seal(expected);
      for (unsigned src = 0; src < W; ++src) {
        Byte* frame = bytes + src;
        memcpy(frame + ABF_HDR_SZ, original, n);
        CHECK(Abf_Write(frame, frame + ABF_HDR_SZ, n, 121) == AbfErr_Ok);
        CHECK(memcmp(frame, expected, n + ABF_HDR_SZ) == 0);
        // The next frame's sync must remain unread after the final literal run.
        frame[n + ABF_HDR_SZ] = 0;
        for (unsigned dst = 0; dst < W; ++dst) {
          AbfReader reader;
          Abf_InitReader(&reader);
          AbfRead read = {.bBuf = decoded + dst, .bBufSz = (Byte)n};
          read.bBuf[n] = 0xa5;
          CHECK(Abf_Read(&reader, frame, n + ABF_HDR_SZ + 1, &read) == AbfReadEvent_Frame);
          CHECK(read.pos == n + ABF_HDR_SZ && read.bBuf[n] == 0xa5);
          CHECK(memcmp(read.bBuf, original, n) == 0);
        }
        AbfReader reader;
        Abf_InitReader(&reader);
        AbfRead read = {.bBuf = frame + ABF_HDR_SZ, .bBufSz = (Byte)n};
        CHECK(Abf_Read(&reader, frame, n + ABF_HDR_SZ, &read) == AbfReadEvent_Frame);
        CHECK(memcmp(read.bBuf, original, n) == 0);
      }
    }
  }
  return 0;
}
