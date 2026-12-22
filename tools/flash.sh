#!/bin/bash
# Compile and flash TamaPoke to a connected board.
#
#   bash tools/flash.sh            # find the port, compile, upload
#   bash tools/flash.sh --monitor  # ...then open the serial console
#   bash tools/flash.sh -p /dev/cu.usbmodem1101
#   bash tools/flash.sh --board 175c  # the ESP32-S3-Touch-AMOLED-1.75C (no TF slot)
#
# The port is found rather than hardcoded: the ESP32-S3 shows up as
# /dev/cu.usbmodem* on macOS and the number changes between plug-ins. The Mac's
# own Bluetooth and debug consoles are also /dev/cu.*, so they are excluded by
# name -- matching them and trying to flash a debug console is the obvious trap.
set -e
cd "$(dirname "$0")/.."

FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB"
PORT=""
MONITOR=0
BOARD=175
while [ $# -gt 0 ]; do
  case "$1" in
    -p|--port) PORT="$2"; shift 2;;
    -b|--board) BOARD="$2"; shift 2;;
    --monitor|-m) MONITOR=1; shift;;
    *) echo "unknown option: $1"; exit 2;;
  esac
done

# The board variant is a compile-time define (see pin_config.h). Each variant
# builds in its own folder so an upload can never pick up the other board's
# binary from a shared cache.
case "$BOARD" in
  175)  DEFINES="" ;;
  175c|175C) BOARD=175c; DEFINES="-DBOARD_175C" ;;
  *) echo "unknown board: $BOARD (expected 175 or 175c)"; exit 2;;
esac
BUILD="build/$BOARD"

if [ -z "$PORT" ]; then
  # usbmodem/wchusbserial/SLAB are the real adapters; the rest are the Mac's own
  PORT=$(ls /dev/cu.usbmodem* /dev/cu.wchusbserial* /dev/cu.SLAB* /dev/ttyACM* 2>/dev/null | head -1 || true)
fi

if [ -z "$PORT" ]; then
  cat <<'EOF'
No board found.

  1. Plug the board in with a USB-C cable that carries DATA. A charge-only
     cable is the single most common reason nothing appears.
  2. Re-run this script.

If it still does not appear, put the board in download mode by hand:
  hold BOOT, tap RESET, release BOOT -- then re-run.

To see what the Mac can see:  arduino-cli board list
EOF
  exit 1
fi

echo "Board on $PORT ($BOARD build)"
echo
echo "NOTE: flashing replaces the app partition and leaves NVS alone, so the pet"
echo "      normally survives. If this board has a run you care about, EXPORT it"
echo "      first over the serial console and keep the block -- it is the only"
echo "      way back if anything goes wrong."
echo

echo "Compiling..."
arduino-cli compile --fqbn "$FQBN" --build-path "$BUILD" \
  --build-property "compiler.cpp.extra_flags=$DEFINES" \
  --build-property "compiler.c.extra_flags=$DEFINES" .

echo "Uploading..."
arduino-cli upload -p "$PORT" --fqbn "$FQBN" --input-dir "$BUILD" .

echo
echo "Done. Firmware v$(grep -o '"[0-9.]*"' TamaPoke.ino | head -1 | tr -d '"') on $PORT"

if [ "$MONITOR" = "1" ]; then
  echo "Opening the console at 115200 -- ctrl-C to leave."
  arduino-cli monitor -p "$PORT" --config baudrate=115200
else
  echo "Serial console:  arduino-cli monitor -p $PORT --config baudrate=115200"
fi
