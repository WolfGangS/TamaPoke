// Firmware side of the flash sprite store (fork addition, see compression-plan.md
// and spritestore.h). Compiled only for boards built with HAS_SPRITE_STORE; the
// stock 1.75 build is unchanged.
#include "pin_config.h"
#if HAS_SPRITE_STORE
#include <Arduino.h>
#include "spritestore.h"
#include "sdmon.h"
#include "pet.h"  // REGIONS, regionArtProbe, gRegionArt

uint8_t *spriteStoreFetchSprite(int16_t dex, bool shiny, uint32_t *size, char *what, size_t whatCap) {
  SpriteStore &s = spriteStore();
  const SpriteStoreEntry *e = shiny ? s.find(dex, STORE_KIND_SHINY) : nullptr;
  if (!e) {  // no shiny variant packed: use the normal one, as the SD path does
    e = s.find(dex, STORE_KIND_NORMAL);
    shiny = false;
  }
  if (!e) return nullptr;
  const uint32_t t0 = micros();
  uint32_t raw = 0;
  uint8_t *blob = s.fetch(e, &raw);
  if (blob && (raw < 7 || memcmp(blob, "TPK2", 4) != 0)) {
    free(blob);
    blob = nullptr;
  }
  if (!blob) {
    Serial.printf("flash: p%s%03u unreadable\n", shiny ? "s" : "", (unsigned)dex);
    return nullptr;
  }
  *size = raw;
  snprintf(what, whatCap, "flash:p%s%03u", shiny ? "s" : "", (unsigned)dex);
  Serial.printf("flash: p%s%03u %u -> %u bytes in %lu ms\n", shiny ? "s" : "", (unsigned)dex,
                (unsigned)e->len, (unsigned)raw,
                (unsigned long)((micros() - t0) / 1000));
  return blob;
}

bool spriteStoreLoadThumbs(SdThumbs &t) {
  SpriteStore &s = spriteStore();
  uint32_t size = 0;
  uint8_t *next = s.fetch(s.find(0, STORE_KIND_THUMBS), &size);
  if (!next || size < 6 || memcmp(next, "TPTH", 4) != 0) {
    free(next);
    Serial.println("flash: no thumbnails in the sprite store");
    return false;
  }
  // Same swap as SdThumbs::load: a failed reload keeps what is on screen.
  free(t.data);
  t.data = next;
  memcpy(&t.count, t.data + 4, 2);
  t.loaded = true;
  Serial.printf("flash: thumbnails %u (%u KB)\n", t.count, (unsigned)(size / 1024));
  return true;
}

// Mirrors sdScanRegionArt: three probes per region, start, middle and end.
static uint16_t storeRegionMask() {
  uint16_t mask = 0;
  for (uint8_t r = 0; r < REGION_COUNT; r++) {
    if (r == REGION_ALL) continue;
    bool all = true;
    for (int i = 0; i < 3 && all; i++) {
      int16_t probe = regionArtProbe(r, (uint8_t)i);
      all = probe && spriteStore().find(probe, STORE_KIND_NORMAL);
    }
    if (all) mask |= (uint16_t)(1u << r);
  }
  return mask;
}

void spriteStoreScanRegionArt(bool verbose) {
  SpriteStore &s = spriteStore();
  s.ensureBegun();
  if (!s.valid) {  // no store: leave every region enabled, as with no SD card
    if (verbose) Serial.println("flash: no sprite store");
    return;
  }
  gRegionArt = storeRegionMask();
  if (!verbose) return;
  Serial.printf("flash: sprite store %u entries, %u KB\n", (unsigned)s.hdr.count,
                (unsigned)(s.hdr.imageBytes / 1024));
  for (uint8_t r = 0; r < REGION_COUNT; r++) {
    if (r == REGION_ALL) continue;
    Serial.printf("art: %-6s %s\n", REGIONS[r].name, (gRegionArt & (1u << r)) ? "si" : "NO (falta el pack)");
  }
}

// ---------------------------------------------------------------------------
// USB protocol (tools/send_flash.py):
//   STORE INFO\n                -> "STORE none" or "STORE valid <count> <crc> <bytes>",
//                                  then "REGION <r> yes|no" per region, "DONE"
//   STORE BEGIN <bytes> <crc>\n -> erases the store's header, "DONE" | "ERR"
//   STORE DATA\n + the image    -> "OK", "#" per 2 KB chunk, then "DONE" | "ERR"
//   STORE COMMIT\n              -> checks everything, writes the header, "DONE" | "ERR"
//   STORE ERASE\n               -> removes the store, "DONE" | "ERR"
// ---------------------------------------------------------------------------
bool spriteStoreCommand(const String &line) {
  if (!line.startsWith("STORE ")) return false;
  SpriteStore &s = spriteStore();
  if (line == "STORE INFO") {
    s.ensureBegun();
    if (!s.valid) {
      Serial.println("STORE none");
    } else {
      Serial.printf("STORE valid %u %08lx %u\n", (unsigned)s.hdr.count,
                    (unsigned long)s.hdr.imageCrc, (unsigned)s.hdr.imageBytes);
      const uint16_t mask = storeRegionMask();
      for (uint8_t r = 0; r < REGION_COUNT; r++)
        if (r != REGION_ALL) Serial.printf("REGION %u %s\n", (unsigned)r, (mask & (1u << r)) ? "yes" : "no");
    }
    Serial.println("DONE");
  } else if (line.startsWith("STORE BEGIN ")) {
    unsigned long bytes = 0, crc = 0;
    bool ok = sscanf(line.c_str() + 12, "%lu %lx", &bytes, &crc) == 2 && s.installBegin(bytes, crc);
    sdTransferAt = millis();
    sdTransferFiles = 0;
    Serial.println(ok ? "DONE" : "ERR");
  } else if (line == "STORE DATA") {
    if (!s.installing) {
      Serial.println("ERR");
      return true;
    }
    Serial.println("OK");
    static uint8_t buf[2048];  // static, like PUT's: loopTask has 8 KB of stack
    bool ok = true;
    Serial.setTimeout(5000);
    while (ok && s.written < s.expectBytes) {
      uint32_t left = s.expectBytes - s.written;
      size_t n = Serial.readBytes(buf, left > sizeof(buf) ? sizeof(buf) : left);
      ok = n > 0 && s.installWrite(buf, n);
      sdTransferAt = millis();
      if (ok) Serial.println("#");
    }
    Serial.setTimeout(1000);
    if (!ok) s.abortInstall();
    Serial.println(ok ? "DONE" : "ERR");
  } else if (line == "STORE COMMIT") {
    bool ok = s.installCommit();
    sdTransferAt = 0;
    if (ok) {
      sdDirty = true;        // reload the sprite on screen
      sdArtDirty = true;     // unlock the regions that arrived
      sdThumbsDirty = true;  // and the gallery
      Serial.printf("flash: sprite store installed, %u entries\n", (unsigned)s.hdr.count);
    }
    Serial.println(ok ? "DONE" : "ERR");
  } else if (line == "STORE ERASE") {
    s.abortInstall();
    Serial.println(s.invalidate() ? "DONE" : "ERR");
  } else {
    Serial.println("ERR");
  }
  return true;
}
#endif
