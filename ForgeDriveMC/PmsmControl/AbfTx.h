#pragma once
#include "Abf.h"
#include <stddef.h>
// Single lcom-owned frame. Abf_Write mutates the payload, so retries must
// continue from the first unsent byte without framing or encoding again.
struct AbfTx {
  unsigned char  bytes[ABF_HDR_SZ + ABF_MAX_PAYLOAD];
  size_t         offset = 0, length = 0;
  unsigned char* Payload() { return bytes + ABF_HDR_SZ; }
  bool           Prepare(AbfId id, size_t size) {
    if (length || size > ABF_MAX_PAYLOAD || Abf_Write(bytes, Payload(), size, id) != AbfErr_Ok) return false;
    length = ABF_HDR_SZ + size;
    return true;
  }
  template <typename Usb> bool Send() {
    if (!length) return true;
    offset += Usb::Write(bytes + offset, length - offset);
    Usb::Flush();
    if (offset < length) return false;
    offset = length = 0;
    return true;
  }
};
