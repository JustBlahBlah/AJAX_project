#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
IMG="${ROOT_DIR}/output/images/sdcard.img"

if [ $# -ne 1 ]; then
	echo "Usage: sudo $0 /dev/sdX  (or /dev/mmcblkN)" >&2
	exit 1
fi

DEV="$1"

if [ ! -f "${IMG}" ]; then
	echo "ERROR: ${IMG} not found. Run ./scripts/build.sh first." >&2
	exit 1
fi

if [ ! -b "${DEV}" ]; then
	echo "ERROR: ${DEV} is not a block device." >&2
	exit 1
fi

echo "Target device: ${DEV}"
lsblk "${DEV}"
echo ""
read -r -p "ALL DATA ON ${DEV} WILL BE ERASED. Type 'YES' to flash ${IMG}: " confirm
if [ "${confirm}" != "YES" ]; then
	echo "Aborted."
	exit 1
fi

# Unmount any auto-mounted partitions on the target card
for part in "${DEV}"*; do
	[ "${part}" = "${DEV}" ] && continue
	umount "${part}" 2>/dev/null || true
done

dd if="${IMG}" of="${DEV}" bs=4M status=progress conv=fsync
sync
echo "Flashing complete! Safely remove the microSD card and insert into Raspberry Pi 5."
