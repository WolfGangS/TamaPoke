#!/usr/bin/env python3
"""TPZ1: the compression wrapper the flash sprite store uses (see tpz.h).

A TPZ1 file is an unchanged original file -- a TPK2 sprite, the TPTH thumbnail
sheet -- run-length coded for its 0xFF runs and then zlib-compressed. Unwrapping
gives back the exact original bytes.

  python3 tools/tpz.py check                # round-trip every tools/sdcard/mons/*.bin
  python3 tools/tpz.py check DIR            # ...or every *.bin in DIR
  python3 tools/tpz.py wrap IN OUT          # wrap one file
  python3 tools/tpz.py unwrap IN OUT        # unwrap one file

`check` is the host half of the format's tests: every real sprite must come back
byte-identical. The device half (ROM tinfl) is tools/emu/tests/tpz_test.cpp.
"""
import glob
import os
import struct
import sys
import zlib

MAGIC = b'TPZ1'
HDR = 16
MAX_RAW = 3 * 1024 * 1024  # tpz.h TPZ_MAX_RAW


def rle(data: bytes) -> bytes:
    """0xFF runs become 0xFF, count (1..255); every other byte is itself."""
    out = bytearray()
    i, n = 0, len(data)
    while i < n:
        if data[i] == 0xFF:
            j = i
            while j < n and data[j] == 0xFF and j - i < 255:
                j += 1
            out += bytes((0xFF, j - i))
            i = j
        else:
            out.append(data[i])
            i += 1
    return bytes(out)


def unrle(data: bytes, raw_size: int) -> bytes:
    out = bytearray()
    i = 0
    while i < len(data):
        b = data[i]
        i += 1
        if b != 0xFF:
            out.append(b)
            continue
        if i >= len(data) or data[i] == 0:
            raise ValueError('bad run-length stream')
        out += b'\xff' * data[i]
        i += 1
        if len(out) > raw_size:
            raise ValueError('run-length stream overruns')
    if len(out) != raw_size:
        raise ValueError('run-length stream is short')
    return bytes(out)


def wrap(raw: bytes) -> bytes:
    if not raw or len(raw) > MAX_RAW:
        raise ValueError(f'cannot wrap {len(raw)} bytes')
    r = rle(raw)
    return MAGIC + struct.pack('<III', len(raw), len(r), zlib.crc32(raw)) + zlib.compress(r, 9)


def unwrap(blob: bytes) -> bytes:
    if len(blob) < HDR or blob[:4] != MAGIC:
        raise ValueError('not a TPZ1 file')
    raw_size, rle_size, crc = struct.unpack_from('<III', blob, 4)
    r = zlib.decompress(blob[HDR:])
    if len(r) != rle_size:
        raise ValueError('zlib stream has the wrong length')
    raw = unrle(r, raw_size)
    if zlib.crc32(raw) != crc:
        raise ValueError('CRC mismatch')
    return raw


def check(directory: str) -> int:
    files = sorted(glob.glob(os.path.join(directory, '*.bin')))
    if not files:
        print(f'FAIL  no *.bin in {directory} (run python3 tools/unpack_bundle.py)')
        return 1
    raw_total = packed_total = bad = 0
    for path in files:
        raw = open(path, 'rb').read()
        packed = wrap(raw)
        if unwrap(packed) != raw:
            print(f'FAIL  {os.path.basename(path)} does not round-trip')
            bad += 1
        raw_total += len(raw)
        packed_total += len(packed)
    print(f'{"FAIL" if bad else "PASS"}  {len(files) - bad}/{len(files)} files round-trip '
          f'byte-identical, {raw_total / 1e6:.1f} MB -> {packed_total / 1e6:.2f} MB')
    return 1 if bad else 0


def main(argv):
    here = os.path.dirname(os.path.abspath(__file__))
    if len(argv) >= 1 and argv[0] == 'check':
        return check(argv[1] if len(argv) > 1 else os.path.join(here, 'sdcard', 'mons'))
    if len(argv) == 3 and argv[0] in ('wrap', 'unwrap'):
        data = open(argv[1], 'rb').read()
        out = wrap(data) if argv[0] == 'wrap' else unwrap(data)
        open(argv[2], 'wb').write(out)
        print(f'{argv[0]}: {len(data)} -> {len(out)} bytes')
        return 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
