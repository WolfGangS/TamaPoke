#pragma once
// Flash sprite store (fork addition, see compression-plan.md): TPZ1-wrapped
// sprites and the thumbnail sheet, kept in the `ffat` partition for boards with
// no SD card (HAS_SPRITE_STORE in pin_config.h). Nothing else in the firmware
// uses `ffat`, and its offset is fixed (AGENTS.md §3.4), so no partition moves.
//
// Image layout, built on the host by tools/send_flash.py:
//   0x0000  header sector (4 KB): SpriteStoreHeader, rest padding
//   0x1000  directory: `count` SpriteStoreEntry, sorted by (dex, kind)
//   ...     the TPZ1 blobs the directory points at
//
// Crash safety: installing erases the header sector FIRST and writes it LAST,
// only after the whole image has arrived with the right CRC and reads back off
// the flash with the right CRC. An interrupted install therefore leaves no
// store -- the board falls back to "No sprites" -- never a half-written one.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "crc32.h"
#include "tpz.h"

#define SPRITE_STORE_MAGIC "TPS1"
#define SPRITE_STORE_SECTOR 4096u
#define SPRITE_STORE_MAX_ENTRIES 4096u
#define SPRITE_STORE_PARTITION "ffat"

enum : uint8_t { STORE_KIND_NORMAL = 0, STORE_KIND_SHINY = 1, STORE_KIND_THUMBS = 2 };

struct SpriteStoreHeader {
  char magic[4];        // "TPS1"
  uint32_t imageBytes;  // the whole image, header sector included
  uint32_t imageCrc;    // CRC-32 of bytes [SPRITE_STORE_SECTOR, imageBytes)
  uint32_t count;       // directory entries
  uint32_t dirOff;      // always SPRITE_STORE_SECTOR
  uint32_t reserved[2];
  uint32_t hdrCrc;      // CRC-32 of the 28 bytes above
};
static_assert(sizeof(SpriteStoreHeader) == 32, "SpriteStoreHeader is a wire format");

struct SpriteStoreEntry {
  int16_t dex;    // 1..DEX_COUNT; 0 for the thumbnail sheet
  uint8_t kind;   // STORE_KIND_*
  uint8_t pad;
  uint32_t off;   // from the start of the partition
  uint32_t len;   // bytes of the TPZ1 blob
};
static_assert(sizeof(SpriteStoreEntry) == 12, "SpriteStoreEntry is a wire format");

inline uint32_t spriteStoreKey(int16_t dex, uint8_t kind) {
  return ((uint32_t)(uint16_t)dex << 8) | kind;
}

inline bool spriteStoreHeaderValid(const SpriteStoreHeader &h, uint32_t partSize) {
  if (memcmp(h.magic, SPRITE_STORE_MAGIC, 4) != 0) return false;
  if (crc32Update(0, (const uint8_t *)&h, 28) != h.hdrCrc) return false;
  if (h.dirOff != SPRITE_STORE_SECTOR || h.count == 0 || h.count > SPRITE_STORE_MAX_ENTRIES) return false;
  if (h.imageBytes > partSize || h.imageBytes < h.dirOff + h.count * sizeof(SpriteStoreEntry)) return false;
  return true;
}

// Every entry inside the image, after the directory, at least a TPZ1 header
// long, and the directory strictly sorted so lookups can binary-search it.
inline bool spriteStoreDirValid(const SpriteStoreHeader &h, const SpriteStoreEntry *dir) {
  const uint32_t dataStart = h.dirOff + h.count * sizeof(SpriteStoreEntry);
  for (uint32_t i = 0; i < h.count; i++) {
    const SpriteStoreEntry &e = dir[i];
    if (e.kind > STORE_KIND_THUMBS || e.len < TPZ_HDR || e.off < dataStart) return false;
    if (e.off > h.imageBytes || e.len > h.imageBytes - e.off) return false;
    if (i && spriteStoreKey(dir[i - 1].dex, dir[i - 1].kind) >= spriteStoreKey(e.dex, e.kind)) return false;
  }
  return true;
}

inline const SpriteStoreEntry *spriteStoreFind(const SpriteStoreEntry *dir, uint32_t count,
                                               int16_t dex, uint8_t kind) {
  const uint32_t key = spriteStoreKey(dex, kind);
  uint32_t lo = 0, hi = count;
  while (lo < hi) {
    uint32_t mid = lo + (hi - lo) / 2;
    uint32_t k = spriteStoreKey(dir[mid].dex, dir[mid].kind);
    if (k == key) return &dir[mid];
    if (k < key) lo = mid + 1; else hi = mid;
  }
  return nullptr;
}

#ifdef ESP32
#include <esp_partition.h>

struct SpriteStore {
  const esp_partition_t *part = nullptr;
  SpriteStoreHeader hdr = {};
  SpriteStoreEntry *dir = nullptr;
  bool begun = false;
  bool valid = false;

  // install in progress
  bool installing = false;
  uint8_t *pendingHdr = nullptr;  // the header sector, held back until commit
  uint32_t expectBytes = 0, expectCrc = 0, runningCrc = 0, written = 0, erasedTo = 0;

  // CRC-32 of [from, to) as stored on the flash.
  bool flashCrc(uint32_t from, uint32_t to, uint32_t *crc) {
    uint8_t *buf = (uint8_t *)tpzAlloc(SPRITE_STORE_SECTOR);
    if (!buf) return false;
    uint32_t c = 0;
    bool ok = true;
    for (uint32_t at = from; at < to && ok; at += SPRITE_STORE_SECTOR) {
      uint32_t n = to - at < SPRITE_STORE_SECTOR ? to - at : SPRITE_STORE_SECTOR;
      ok = esp_partition_read(part, at, buf, n) == ESP_OK;
      if (ok) c = crc32Update(c, buf, n);
    }
    free(buf);
    *crc = c;
    return ok;
  }

  void drop() {
    free(dir);
    dir = nullptr;
    valid = false;
  }

  // Reads and checks the header and directory. With verifyImage the whole image
  // is CRC-checked too (~0.2 s for 6 MB), which boot does once.
  bool begin(bool verifyImage = true) {
    begun = true;
    drop();
    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT,
                                    SPRITE_STORE_PARTITION);
    if (!part) return false;
    if (esp_partition_read(part, 0, &hdr, sizeof(hdr)) != ESP_OK) return false;
    if (!spriteStoreHeaderValid(hdr, part->size)) return false;
    if (verifyImage) {
      uint32_t crc = 0;
      if (!flashCrc(SPRITE_STORE_SECTOR, hdr.imageBytes, &crc) || crc != hdr.imageCrc) return false;
    }
    const uint32_t dirBytes = hdr.count * sizeof(SpriteStoreEntry);
    dir = (SpriteStoreEntry *)tpzAlloc(dirBytes);
    if (!dir || esp_partition_read(part, hdr.dirOff, dir, dirBytes) != ESP_OK ||
        !spriteStoreDirValid(hdr, dir)) {
      drop();
      return false;
    }
    valid = true;
    return true;
  }

  void ensureBegun() {
    if (!begun) begin();
  }

  const SpriteStoreEntry *find(int16_t dex, uint8_t kind) {
    ensureBegun();
    return valid ? spriteStoreFind(dir, hdr.count, dex, kind) : nullptr;
  }

  // The entry's file, unwrapped, in a buffer the caller frees. nullptr if the
  // flash read fails or the blob does not unwrap (tpzUnwrap checks its CRC).
  uint8_t *fetch(const SpriteStoreEntry *e, uint32_t *rawLen) {
    if (!valid || !e) return nullptr;
    uint8_t *packed = (uint8_t *)tpzAlloc(e->len);
    if (!packed) return nullptr;
    uint8_t *raw = nullptr;
    if (esp_partition_read(part, e->off, packed, e->len) == ESP_OK)
      raw = tpzUnwrap(packed, e->len, rawLen);
    free(packed);
    return raw;
  }

  // Erases the header sector, so the store reads as absent from here on.
  bool invalidate() {
    ensureBegun();
    drop();
    return part && esp_partition_erase_range(part, 0, SPRITE_STORE_SECTOR) == ESP_OK;
  }

  void abortInstall() {
    free(pendingHdr);
    pendingHdr = nullptr;
    installing = false;
  }

  bool installBegin(uint32_t bytes, uint32_t crc) {
    abortInstall();
    if (!invalidate()) return false;
    if (bytes < SPRITE_STORE_SECTOR + sizeof(SpriteStoreEntry) + TPZ_HDR || bytes > part->size)
      return false;
    pendingHdr = (uint8_t *)malloc(SPRITE_STORE_SECTOR);
    if (!pendingHdr) return false;
    expectBytes = bytes;
    expectCrc = crc;
    runningCrc = 0;
    written = 0;
    erasedTo = SPRITE_STORE_SECTOR;  // sector 0 was erased by invalidate()
    installing = true;
    return true;
  }

  // Accepts the next bytes of the image, in order. The header sector is held in
  // RAM; everything after it is written straight to the flash, erasing ahead in
  // 64 KB steps so a chunk never waits on a whole-partition erase.
  bool installWrite(const uint8_t *p, uint32_t n) {
    if (!installing || n > expectBytes - written) return false;
    runningCrc = crc32Update(runningCrc, p, n);
    if (written < SPRITE_STORE_SECTOR) {
      uint32_t h = SPRITE_STORE_SECTOR - written < n ? SPRITE_STORE_SECTOR - written : n;
      memcpy(pendingHdr + written, p, h);
      written += h;
      p += h;
      n -= h;
    }
    if (!n) return true;
    while (erasedTo < written + n) {
      uint32_t next = (erasedTo / 0x10000u + 1) * 0x10000u;
      if (next > part->size) next = part->size;
      if (esp_partition_erase_range(part, erasedTo, next - erasedTo) != ESP_OK) return false;
      erasedTo = next;
    }
    if (esp_partition_write(part, written, p, n) != ESP_OK) return false;
    written += n;
    return true;
  }

  // Checks the transfer, the header, and what the flash actually holds, then
  // writes the header sector. Only then does the store exist.
  bool installCommit() {
    bool ok = installing && written == expectBytes && runningCrc == expectCrc;
    SpriteStoreHeader h;
    if (ok) {
      memcpy(&h, pendingHdr, sizeof(h));
      ok = spriteStoreHeaderValid(h, part->size) && h.imageBytes == expectBytes;
    }
    uint32_t crc = 0;
    if (ok) ok = flashCrc(SPRITE_STORE_SECTOR, h.imageBytes, &crc) && crc == h.imageCrc;
    if (ok) ok = esp_partition_write(part, 0, pendingHdr, SPRITE_STORE_SECTOR) == ESP_OK;
    abortInstall();
    return ok && begin(false);
  }
};

inline SpriteStore &spriteStore() {
  static SpriteStore store;
  return store;
}
#endif

// Firmware glue (spritestore.cpp), used by sdmon.cpp's hooks.
#ifdef ARDUINO
class String;
struct SdThumbs;
// The sprite for dex (shiny falling back to normal, as the SD path does), unwrapped
// and checked to be TPK2. `what` names it for the load log.
uint8_t *spriteStoreFetchSprite(int16_t dex, bool shiny, uint32_t *size, char *what, size_t whatCap);
bool spriteStoreLoadThumbs(SdThumbs &thumbs);
// Narrows gRegionArt to the regions the store holds; no store leaves it untouched.
void spriteStoreScanRegionArt(bool verbose);
bool spriteStoreCommand(const String &line);  // STORE INFO/BEGIN/DATA/COMMIT/ERASE
#endif
