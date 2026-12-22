// The flash sprite store, on the real ESP32-S3 (fork addition, compression-plan.md).
//
// Native on purpose: the decoder is the ROM's own zlib (tinfl), and the store is
// written into the real `ffat` partition of the real partition table, so what
// passes here is what the 1.75C runs. tools/tpz.py check is the host half: every
// real sprite round-trips byte-identical through the Python writer.
//
// The embedded blob was written by tools/tpz.py from synthetic() below, so this
// also pins the Python writer and the C reader to the same format.
#include "tpz.h"
#include "spritestore.h"
#include <cstdio>
#include <vector>

static int bad = 0;
static void ck(bool ok, const char *w) { printf("%s  %s\n", ok ? "PASS" : "FAIL", w); if (!ok) bad++; }

static std::vector<uint8_t> synthetic() {
  std::vector<uint8_t> raw = {'T', 'P', 'K', '2'};
  for (int i = 4; i < 3000; i++) raw.push_back((i % 7 == 0 || (i / 50) % 3 == 0) ? 0xFF : (uint8_t)((i * 13) & 0x7F));
  return raw;
}

static const uint8_t BLOB[] = {
0x54, 0x50, 0x5a, 0x31, 0xb8, 0x0b, 0x00, 0x00, 0x0e, 0x09, 0x00, 0x00, 0x0b, 0x37, 0x79, 0x3f,
0x78, 0xda, 0xbd, 0x92, 0x0b, 0x5b, 0x8c, 0x51, 0x18, 0x45, 0xed, 0x34, 0x21, 0x4c, 0x2a, 0xf7,
0x62, 0x54, 0xae, 0x53, 0x4a, 0xe7, 0x8b, 0x42, 0x52, 0x24, 0x5d, 0xa4, 0x22, 0xa6, 0x28, 0x84,
0xa2, 0x68, 0x48, 0xa9, 0x50, 0xf9, 0xe9, 0xcb, 0x7b, 0x5e, 0xff, 0xe1, 0xfc, 0x81, 0xf5, 0xec,
0x67, 0xed, 0x35, 0x3d, 0x39, 0x16, 0x68, 0xaf, 0x3e, 0x75, 0xb1, 0xb3, 0x6f, 0x0c, 0x2d, 0xfe,
0xf8, 0x7b, 0xe4, 0xcc, 0x65, 0xd4, 0x3f, 0xfe, 0xea, 0xd3, 0x86, 0x50, 0xc3, 0xd5, 0x9b, 0x0f,
0x26, 0xe6, 0xd0, 0xe6, 0xfe, 0x63, 0xe7, 0x8a, 0xdd, 0x68, 0xea, 0xcd, 0x97, 0xed, 0x5c, 0x1d,
0x6a, 0xbb, 0x3d, 0xf4, 0xfc, 0xdd, 0x2a, 0x3a, 0x70, 0xbc, 0xa9, 0xfd, 0xee, 0x30, 0x7a, 0xff,
0x6d, 0xe7, 0xd0, 0xc9, 0x16, 0x74, 0x6f, 0xb4, 0xf4, 0x71, 0x6d, 0x0f, 0x9d, 0xbe, 0x14, 0xee,
0x3f, 0x99, 0x45, 0xeb, 0xfb, 0x8e, 0x9e, 0xbd, 0xd2, 0x85, 0x9e, 0xbe, 0xfe, 0xfc, 0xb3, 0xa2,
0x06, 0x5d, 0xbb, 0xf5, 0x70, 0x72, 0x7e, 0x05, 0x55, 0xd6, 0x12, 0x0c, 0x8d, 0xe6, 0x96, 0x23,
0x1a, 0x75, 0x0f, 0x46, 0x34, 0xaa, 0x2b, 0x44, 0x34, 0x5a, 0xfd, 0x1d, 0xd1, 0x68, 0xf8, 0x45,
0x44, 0xa3, 0x96, 0x1b, 0x11, 0x8d, 0xf6, 0x0e, 0x47, 0x34, 0x9a, 0x5d, 0x8a, 0x68, 0xd4, 0x35,
0x10, 0xd1, 0xa8, 0xa6, 0x31, 0xa2, 0xd1, 0xca, 0x56, 0x65, 0xed, 0xf9, 0x56, 0xf4, 0xe8, 0xd9,
0xdb, 0xaf, 0xbf, 0xaa, 0xd0, 0x85, 0xeb, 0x77, 0x1e, 0x4f, 0x2f, 0xa0, 0x3f, 0x07, 0x4f, 0x34,
0x77, 0x90, 0xd9, 0x68, 0x03, 0x23, 0x1b, 0x6d, 0x60, 0x64, 0xa3, 0x0d, 0x8c, 0x6c, 0xb4, 0x81,
0x91, 0x8d, 0x36, 0x30, 0xb2, 0xd1, 0x06, 0x46, 0x36, 0xda, 0xc0, 0xc8, 0x46, 0x1b, 0x18, 0xb5,
0xf6, 0x44, 0x30, 0xaa, 0xaa, 0x8f, 0x60, 0xb4, 0x50, 0x8e, 0x60, 0xd4, 0x3b, 0xf2, 0xf2, 0xc3,
0xf7, 0x5d, 0xe4, 0x1a, 0x67, 0x90, 0x6b, 0xcc, 0xd0, 0x38, 0x21, 0xa2, 0x91, 0xfb, 0x58, 0x42,
0xee, 0x63, 0x00, 0xb9, 0x8f, 0x46, 0xe4, 0x3e, 0xb6, 0x90, 0x8d, 0x36, 0x34, 0xb2, 0xd1, 0x86,
0x46, 0x36, 0xda, 0xd0, 0xa8, 0xb9, 0x23, 0xa2, 0xd1, 0xae, 0x3f, 0x84, 0x66, 0xfc, 0x21, 0x94,
0xf9, 0x43, 0x28, 0xef, 0x0f, 0x21, 0xd7, 0x58, 0x44, 0x51, 0x23, 0xa1, 0x02, 0xb9, 0x8f, 0x79,
0xe4, 0x3e, 0x7a, 0x90, 0xfb, 0xa8, 0x47, 0xee, 0xa3, 0x8c, 0xa2, 0x8f, 0xde, 0x11, 0x64, 0xb3,
0x0d, 0x8d, 0x6c, 0xb6, 0xa1, 0x91, 0xcd, 0x36, 0x34, 0xda, 0x70, 0x34, 0x9a, 0xf0, 0x87, 0x50,
0xd1, 0x1f, 0x42, 0x39, 0x7f, 0x08, 0xb9, 0xc8, 0x26, 0xe4, 0x22, 0x77, 0xc8, 0x5c, 0x34, 0x2a,
0xff, 0x17, 0x2d, 0xf7, 0x51, 0x8d, 0xdc, 0xc7, 0x22, 0x72, 0x1f, 0xfd, 0x28, 0x66, 0x95, 0x6f,
0x40, 0x31, 0xab, 0xe5, 0x4d, 0x14, 0xb3, 0x1a, 0x9c, 0x42, 0x31, 0xab, 0x42, 0x1b, 0x1a, 0xf2,
0x87, 0x50, 0x93, 0x3f, 0x84, 0x76, 0xfc, 0x21, 0x54, 0xf2, 0x87, 0x90, 0x6b, 0x5c, 0x47, 0xa6,
0x91, 0x90, 0xb6, 0xd8, 0xf8, 0x10, 0x21, 0x69, 0xb0, 0xbd, 0xc8, 0xce, 0x0f, 0x69, 0x93, 0x75,
0x8f, 0x59, 0xca, 0x60, 0xb7, 0x73, 0xa8, 0x40, 0x48, 0x1a, 0xac, 0xbc, 0xab, 0x90, 0x36, 0x59,
0x7b, 0x88, 0x2c, 0x6d, 0xb0, 0x32, 0x8d, 0x84, 0xb4, 0xc5, 0xc6, 0x87, 0x08, 0x49, 0x83, 0xcd,
0x23, 0x3b, 0x3f, 0xa4, 0x4d, 0xd6, 0x3d, 0x66, 0x29, 0x83, 0x1d, 0x2d, 0xa1, 0x35, 0x42, 0xd2,
0x60, 0xe5, 0x5d, 0x85, 0xb4, 0xc9, 0xda, 0x43, 0x64, 0x69, 0x83, 0x55, 0x67, 0xdf, 0xd8, 0x3f,
0x44, 0xdc, 0xda, 0xdd};

static bool unwrapsTo(const std::vector<uint8_t> &packed, const std::vector<uint8_t> &want) {
  uint32_t n = 0;
  uint8_t *raw = tpzUnwrap(packed.data(), packed.size(), &n);
  bool same = raw && n == want.size() && memcmp(raw, want.data(), n) == 0;
  free(raw);
  return same;
}

static bool rejected(std::vector<uint8_t> packed) {
  uint32_t n = 0;
  uint8_t *raw = tpzUnwrap(packed.data(), packed.size(), &n);
  free(raw);
  return raw == nullptr;
}

static void put32(std::vector<uint8_t> &v, size_t at, uint32_t x) {
  for (int i = 0; i < 4; i++) v[at + i] = (uint8_t)(x >> (8 * i));
}

// A store image with the blob under dex 1 (normal and shiny) and dex 25.
static std::vector<uint8_t> image() {
  const SpriteStoreEntry keys[] = {{1, STORE_KIND_NORMAL, 0, 0, 0}, {1, STORE_KIND_SHINY, 0, 0, 0},
                                   {25, STORE_KIND_NORMAL, 0, 0, 0}};
  const uint32_t count = 3, dataStart = SPRITE_STORE_SECTOR + count * sizeof(SpriteStoreEntry);
  std::vector<uint8_t> img(dataStart + count * sizeof(BLOB), 0xFF);
  for (uint32_t i = 0; i < count; i++) {
    SpriteStoreEntry e = keys[i];
    e.off = dataStart + i * sizeof(BLOB);
    e.len = sizeof(BLOB);
    memcpy(&img[SPRITE_STORE_SECTOR + i * sizeof(e)], &e, sizeof(e));
    memcpy(&img[e.off], BLOB, sizeof(BLOB));
  }
  SpriteStoreHeader h = {};
  memcpy(h.magic, SPRITE_STORE_MAGIC, 4);
  h.imageBytes = img.size();
  h.imageCrc = crc32Update(0, &img[SPRITE_STORE_SECTOR], img.size() - SPRITE_STORE_SECTOR);
  h.count = count;
  h.dirOff = SPRITE_STORE_SECTOR;
  h.hdrCrc = crc32Update(0, (const uint8_t *)&h, 28);
  memcpy(&img[0], &h, sizeof(h));
  return img;
}

// Sends the image in deliberately awkward 777-byte pieces, as the serial link would.
static bool install(SpriteStore &s, const std::vector<uint8_t> &img, uint32_t crc, size_t stopAt) {
  if (!s.installBegin(img.size(), crc)) return false;
  for (size_t at = 0; at < img.size() && at < stopAt; at += 777) {
    size_t n = img.size() - at < 777 ? img.size() - at : 777;
    if (!s.installWrite(&img[at], n)) return false;
  }
  return stopAt >= img.size() ? s.installCommit() : true;
}

static bool fetchesSynthetic(SpriteStore &s, int16_t dex, uint8_t kind) {
  uint32_t n = 0;
  uint8_t *raw = s.fetch(s.find(dex, kind), &n);
  const std::vector<uint8_t> want = synthetic();
  bool same = raw && n == want.size() && memcmp(raw, want.data(), n) == 0;
  free(raw);
  return same;
}

int main() {
  const std::vector<uint8_t> want = synthetic();
  const std::vector<uint8_t> blob(BLOB, BLOB + sizeof(BLOB));

  // --- the run-length stream
  uint8_t out[8];
  const uint8_t lit[] = {1, 2, 3}, run[] = {7, 0xFF, 3, 9};
  ck(tpzExpand(lit, 3, out, 3) && out[2] == 3, "literals expand as themselves");
  ck(tpzExpand(run, 4, out, 5) && out[0] == 7 && out[1] == 0xFF && out[3] == 0xFF && out[4] == 9,
     "0xFF, count expands to that many 0xFF");
  const uint8_t zero[] = {0xFF, 0}, dangling[] = {1, 0xFF}, big[] = {0xFF, 9};
  ck(!tpzExpand(zero, 2, out, 0), "a zero count is refused");
  ck(!tpzExpand(dangling, 2, out, 1), "a 0xFF with no count is refused");
  ck(!tpzExpand(big, 2, out, 8), "a run past the end of the output is refused, not written");
  ck(!tpzExpand(lit, 3, out, 4), "a stream that ends short of the declared size is refused");

  // --- TPZ1, decoded by the ROM's tinfl
  ck(unwrapsTo(blob, want), "tools/tpz.py's output unwraps byte-identical with the ROM decoder");
  std::vector<uint8_t> v;
  v = blob; v[0] = 'X';                     ck(rejected(v), "bad magic is refused");
  v = blob; put32(v, 4, want.size() + 1);   ck(rejected(v), "a wrong original size is refused");
  v = blob; put32(v, 8, tpzU32(&blob[8]) + 1); ck(rejected(v), "a wrong run-length size is refused");
  v = blob; v[12] ^= 1;                     ck(rejected(v), "a wrong CRC is refused");
  v = blob; v[v.size() / 2] ^= 0x55;        ck(rejected(v), "a corrupted zlib stream is refused");
  v = blob; v.resize(v.size() - 5);         ck(rejected(v), "a cut-off zlib stream is refused");
  v = blob; v.resize(TPZ_HDR - 1);          ck(rejected(v), "a file shorter than the header is refused");

  // --- header and directory checks
  const std::vector<uint8_t> img = image();
  SpriteStoreHeader h;
  memcpy(&h, img.data(), sizeof(h));
  ck(spriteStoreHeaderValid(h, 0x940000), "a well-formed header is accepted");
  ck(!spriteStoreHeaderValid(h, img.size() - 1), "an image larger than the partition is refused");
  SpriteStoreHeader hb = h; hb.count++;
  ck(!spriteStoreHeaderValid(hb, 0x940000), "a header whose CRC does not match is refused");
  SpriteStoreEntry dir[3];
  memcpy(dir, &img[SPRITE_STORE_SECTOR], sizeof(dir));
  ck(spriteStoreDirValid(h, dir), "a sorted directory inside the image is accepted");
  std::swap(dir[0], dir[2]);
  ck(!spriteStoreDirValid(h, dir), "an unsorted directory is refused");
  std::swap(dir[0], dir[2]);
  dir[1].len = img.size();
  ck(!spriteStoreDirValid(h, dir), "an entry running past the image is refused");

  // --- the real ffat partition
  SpriteStore s;
  ck(install(s, img, crc32Update(0, img.data(), img.size()), img.size()), "an image installs and commits");
  ck(s.valid && s.hdr.count == 3, "and the store is live straight away");
  ck(fetchesSynthetic(s, 25, STORE_KIND_NORMAL), "a sprite comes back byte-identical off the flash");
  ck(fetchesSynthetic(s, 1, STORE_KIND_SHINY), "so does a shiny one");
  ck(!s.find(2, STORE_KIND_NORMAL) && !s.find(25, STORE_KIND_SHINY), "a sprite that is not there is not found");
  SpriteStore cold;
  ck(cold.begin() && fetchesSynthetic(cold, 1, STORE_KIND_NORMAL), "a fresh boot finds the store, CRC-checked");

  SpriteStore cut;
  ck(install(cut, img, crc32Update(0, img.data(), img.size()), img.size() / 2), "an install can start");
  SpriteStore afterCut;
  ck(!afterCut.begin(), "an install cut off halfway leaves no store, not a half-written one");

  SpriteStore wrong;
  ck(!install(wrong, img, 0x12345678, img.size()), "an image that does not match its CRC is not committed");
  SpriteStore afterWrong;
  ck(!afterWrong.begin(), "and leaves no store behind");

  SpriteStore again;
  ck(install(again, img, crc32Update(0, img.data(), img.size()), img.size()), "a good install after that works");
  const uint32_t at = SPRITE_STORE_SECTOR + 3 * sizeof(SpriteStoreEntry) + 40;  // inside the first blob
  const uint8_t zeroByte = 0;  // NOR flash: writing can only clear bits, which still corrupts
  ck(img[at] != 0 && esp_partition_write(again.part, at, &zeroByte, 1) == ESP_OK, "flash damaged by hand");
  SpriteStore damaged;
  ck(!damaged.begin(), "a store whose data no longer matches its CRC is refused at boot");

  ck(again.invalidate(), "the store can be erased");
  SpriteStore erased;
  ck(!erased.begin(), "and an erased store is absent");

  printf("%s\n", bad ? "FAILURES" : "the flash sprite store round-trips on the ESP32-S3");
  return bad ? 1 : 0;
}
