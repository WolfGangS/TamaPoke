#pragma once
// TPZ1: a compression wrapper around an UNCHANGED file (fork addition, see
// compression-plan.md). It is not a sprite format: unwrapping gives back the
// exact original bytes -- a TPK2 sprite, a TPTH thumbnail sheet, or whatever a
// future upstream format is -- and the existing parsers take it from there.
//
//   0  "TPZ1"
//   4  u32 rawSize   bytes of the original file
//   8  u32 rleSize   bytes of the run-length stream inside the zlib stream
//  12  u32 crc       CRC-32 (crc32.h) of the original file
//  16  zlib stream (with header and adler32) of the run-length stream
//
// Run-length: 0xFF followed by a count 1..255 stands for that many 0xFF bytes;
// every other byte is itself. Sprites are ~89% transparent (0xFF), so this
// shrinks them before zlib does the rest. tools/tpz.py writes the format.
//
// The ESP32-S3 ROM has the zlib decoder (miniz tinfl), so this costs no flash.
// Its state is ~11 KB and lives on the heap: loopTask has 8 KB of stack.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "crc32.h"

#define TPZ_MAGIC "TPZ1"
#define TPZ_HDR 16u
#define TPZ_MAX_RAW (3u * 1024u * 1024u)  // PmdMon::load's own ceiling

inline uint32_t tpzU32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

inline bool tpzIsWrapped(const uint8_t *p, uint32_t n) {
  return p && n >= TPZ_HDR && memcmp(p, TPZ_MAGIC, 4) == 0;
}

// Expands the run-length stream into exactly outLen bytes. False on any stream
// that would overrun, underrun or use a zero count -- never writes past `out`.
inline bool tpzExpand(const uint8_t *rle, uint32_t rleLen, uint8_t *out, uint32_t outLen) {
  uint32_t i = 0, o = 0;
  while (i < rleLen) {
    uint8_t b = rle[i++];
    if (b != 0xFF) {
      if (o >= outLen) return false;
      out[o++] = b;
      continue;
    }
    if (i >= rleLen) return false;
    uint8_t run = rle[i++];
    if (run == 0 || run > outLen - o) return false;
    memset(out + o, 0xFF, run);
    o += run;
  }
  return o == outLen;
}

#ifdef ESP32
#include <esp_heap_caps.h>
#include "miniz.h"  // esp_rom: tinfl_decompress lives in the ESP32-S3 ROM

inline void *tpzAlloc(size_t n) {
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : malloc(n);
}

// Unwraps a TPZ1 file into a fresh buffer the caller owns (free()). nullptr on
// anything malformed: bad magic, sizes out of range, a zlib stream that is
// corrupt, short or long, a bad run-length stream, or a CRC mismatch.
inline uint8_t *tpzUnwrap(const uint8_t *in, uint32_t inLen, uint32_t *outLen) {
  if (!tpzIsWrapped(in, inLen) || !outLen) return nullptr;
  const uint32_t rawSize = tpzU32(in + 4), rleSize = tpzU32(in + 8), crc = tpzU32(in + 12);
  if (rawSize == 0 || rawSize > TPZ_MAX_RAW || rleSize == 0 || rleSize > 2 * rawSize) return nullptr;

  uint8_t *rle = (uint8_t *)tpzAlloc(rleSize);
  tinfl_decompressor *z = (tinfl_decompressor *)malloc(sizeof(tinfl_decompressor));
  uint8_t *raw = (uint8_t *)tpzAlloc(rawSize);
  bool ok = rle && z && raw;
  if (ok) {
    tinfl_init(z);
    size_t inSize = inLen - TPZ_HDR, outSize = rleSize;
    tinfl_status st = tinfl_decompress(z, in + TPZ_HDR, &inSize, rle, rle, &outSize,
                                       TINFL_FLAG_PARSE_ZLIB_HEADER |
                                           TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    ok = st == TINFL_STATUS_DONE && outSize == rleSize &&
         tpzExpand(rle, rleSize, raw, rawSize) && crc32Update(0, raw, rawSize) == crc;
  }
  free(z);
  free(rle);
  if (!ok) {
    free(raw);
    return nullptr;
  }
  *outLen = rawSize;
  return raw;
}
#endif
