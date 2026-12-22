#!/usr/bin/env python3
"""Builds the flash sprite store image and installs it over USB (see spritestore.h).

For boards with no SD card (the ESP32-S3-Touch-AMOLED-1.75C, built with
--board 175c): every sprite and the thumbnail sheet, TPZ1-wrapped, written into
the board's `ffat` partition by the running firmware.

  python3 tools/send_flash.py                    # build from tools/sdcard/mons, send
  python3 tools/send_flash.py --port /dev/ttyACM0
  python3 tools/send_flash.py --out store.bin    # build the image only, send nothing
  python3 tools/send_flash.py --info             # what the board's store holds
  python3 tools/send_flash.py --erase            # remove the store from the board

Run python3 tools/unpack_bundle.py first: it is what fills tools/sdcard/mons.
The install is all-or-nothing: if it is interrupted the board has no store (and
shows "No sprites") until this is run again; it never holds a half-written one.
"""
import argparse
import glob
import os
import re
import struct
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tpz  # noqa: E402

SECTOR = 4096
PARTITION_BYTES = 0x940000  # ffat in partitions.csv
KIND_NORMAL, KIND_SHINY, KIND_THUMBS = 0, 1, 2
CHUNK = 2048  # the firmware's STORE DATA buffer


def build_image(directory):
    entries = []  # (dex, kind, blob)
    for path in sorted(glob.glob(os.path.join(directory, '*.bin'))):
        name = os.path.basename(path)
        m = re.fullmatch(r'p(s?)(\d{3,4})\.bin', name)
        if m:
            entries.append((int(m.group(2)), KIND_SHINY if m.group(1) else KIND_NORMAL, path))
        elif name == 'thumbs.bin':
            entries.append((0, KIND_THUMBS, path))
    if not entries:
        sys.exit(f'no sprites in {directory}: run python3 tools/unpack_bundle.py first')
    entries.sort(key=lambda e: (e[0], e[1]))

    data_start = SECTOR + 12 * len(entries)
    directory_bytes = bytearray()
    blobs = bytearray()
    for dex, kind, path in entries:
        blob = tpz.wrap(open(path, 'rb').read())
        directory_bytes += struct.pack('<hBBII', dex, kind, 0, data_start + len(blobs), len(blob))
        blobs += blob
    body = bytes(directory_bytes) + bytes(blobs)
    image_bytes = SECTOR + len(body)
    if image_bytes > PARTITION_BYTES:
        sys.exit(f'store image is {image_bytes} bytes; the partition holds {PARTITION_BYTES}')
    fields = struct.pack('<4sIIII8x', b'TPS1', image_bytes, zlib.crc32(body), len(entries), SECTOR)
    header = fields + struct.pack('<I', zlib.crc32(fields))
    image = header + b'\xff' * (SECTOR - len(header)) + body
    return image, len(entries)


def find_port():
    for pattern in ('/dev/ttyACM*', '/dev/cu.usbmodem*'):
        ports = sorted(glob.glob(pattern))
        if ports:
            return ports[0]
    sys.exit('no board found (/dev/ttyACM* or /dev/cu.usbmodem*): plug it in, or pass --port')


def open_port(port):
    import serial
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.2
    # Released BEFORE opening: on the ESP32-S3's USB port a DTR/RTS change can
    # reset the board, and a reset with DTR held lands it in download mode.
    s.dtr = False
    s.rts = False
    s.open()
    time.sleep(0.2)
    s.reset_input_buffer()
    return s


def wait_for(ser, wanted, timeout, show=True):
    """Reads lines until one in `wanted` (or ERR). Other output -- the firmware's
    own log -- is shown and skipped."""
    end = time.time() + timeout
    while time.time() < end:
        line = ser.readline().decode(errors='replace').strip()
        if not line:
            continue
        if line in wanted or line == 'ERR':
            return line
        if show and line != '#':
            print(f'  board: {line}')
    return None


def command(ser, text, timeout=10):
    ser.write((text + '\n').encode())
    return wait_for(ser, {'DONE'}, timeout)


def info(ser):
    ser.write(b'STORE INFO\n')
    end = time.time() + 10
    while time.time() < end:
        line = ser.readline().decode(errors='replace').strip()
        if line.startswith('STORE') or line.startswith('REGION'):
            print(f'  {line}')
        if line in ('DONE', 'ERR'):
            return line == 'DONE'
    return False


def send(ser, image):
    crc = zlib.crc32(image)
    print(f'Installing {len(image)} bytes (crc {crc:08x})...')
    if command(ser, f'STORE BEGIN {len(image)} {crc:08x}', timeout=30) != 'DONE':
        sys.exit('the board refused STORE BEGIN (is this firmware built with --board 175c?)')
    ser.write(b'STORE DATA\n')
    if wait_for(ser, {'OK'}, 10) != 'OK':
        sys.exit('the board did not start STORE DATA')
    start = time.time()
    for at in range(0, len(image), CHUNK):
        ser.write(image[at:at + CHUNK])
        if wait_for(ser, {'#'}, 30, show=False) != '#':
            sys.exit(f'transfer stalled at {at} bytes; run this again to retry')
        done = min(at + CHUNK, len(image))
        if (at // CHUNK) % 64 == 0 or done == len(image):
            rate = done / max(time.time() - start, 0.001) / 1024
            print(f'\r  {done * 100 // len(image):3d}%  {done // 1024} KB  {rate:.0f} KB/s', end='', flush=True)
    print()
    if wait_for(ser, {'DONE'}, 30) != 'DONE':
        sys.exit('the board reported an error at the end of the transfer; run this again')
    print('Verifying on the board...')
    if command(ser, 'STORE COMMIT', timeout=60) != 'DONE':
        sys.exit('the board rejected the image (CRC or flash check failed); run this again')
    print(f'Installed in {time.time() - start:.0f} s.')


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dir', default=os.path.join(here, 'sdcard', 'mons'))
    ap.add_argument('--port')
    ap.add_argument('--out', help='write the image to this file instead of sending it')
    ap.add_argument('--info', action='store_true')
    ap.add_argument('--erase', action='store_true')
    args = ap.parse_args()

    if args.out:
        image, count = build_image(args.dir)
        open(args.out, 'wb').write(image)
        print(f'{args.out}: {count} entries, {len(image)} bytes')
        return
    ser = open_port(args.port or find_port())
    if args.info:
        sys.exit(0 if info(ser) else 1)
    if args.erase:
        ok = command(ser, 'STORE ERASE', timeout=30) == 'DONE'
        print('store erased' if ok else 'the board did not erase the store')
        sys.exit(0 if ok else 1)
    image, count = build_image(args.dir)
    print(f'Built the store image: {count} entries, {len(image) / 1e6:.2f} MB')
    send(ser, image)
    info(ser)


if __name__ == '__main__':
    main()
