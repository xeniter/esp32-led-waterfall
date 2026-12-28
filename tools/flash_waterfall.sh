#!/bin/sh
# Flash a firmware built as described in WATERFALL.md: tools/flash_waterfall.sh [port]
# BUILD=build-ring selects the version for the LED ring.
cd "$(dirname "$0")/../${BUILD:-build-waterfall}" && esptool --chip esp32c3 --port "${1:-/dev/ttyACM0}" -b 460800 write-flash --flash-mode dio --flash-size 2MB --flash-freq 80m 0x0 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x10000 esp_sdr.bin
