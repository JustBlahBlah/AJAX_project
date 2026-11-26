#!/bin/bash

set -euo pipefail

BOARD_DIR="$(dirname "$0")"
GENIMAGE_CFG="${BINARIES_DIR}/genimage.cfg"
GENIMAGE_TMP="${BUILD_DIR}/genimage.tmp"

FILES=()

# Device tree blobs (bcm2712-rpi-5-b.dtb, bcm2712d0-rpi-5-b.dtb, and custom DTBs)
for i in "${BINARIES_DIR}"/*.dtb; do
	[ -e "$i" ] && FILES+=( "${i#${BINARIES_DIR}/}" )
done

# Raspberry Pi config.txt and cmdline.txt (RPi5 boot firmware lives in SPI EEPROM)
for i in "${BINARIES_DIR}"/rpi-firmware/*; do
	[ -e "$i" ] && FILES+=( "${i#${BINARIES_DIR}/}" )
done

# U-Boot binary, compiled U-Boot boot script, and Linux ARM64 kernel Image
for artifact in u-boot.bin boot.scr Image; do
	if [ ! -e "${BINARIES_DIR}/${artifact}" ]; then
		echo "ERROR: Missing required boot artifact: ${BINARIES_DIR}/${artifact}" >&2
		exit 1
	fi
	FILES+=( "${artifact}" )
done

BOOT_FILES=$(printf '\t\t\t"%s",\n' "${FILES[@]}")
awk -v files="${BOOT_FILES}" '{
	if ($0 == "#BOOT_FILES#") {
		printf "%s", files
	} else {
		print
	}
}' "${BOARD_DIR}/genimage.cfg.in" > "${GENIMAGE_CFG}"

trap 'rm -rf "${ROOTPATH_TMP}"' EXIT
ROOTPATH_TMP="$(mktemp -d)"

rm -rf "${GENIMAGE_TMP}"

genimage \
	--rootpath "${ROOTPATH_TMP}" \
	--tmppath "${GENIMAGE_TMP}" \
	--inputpath "${BINARIES_DIR}" \
	--outputpath "${BINARIES_DIR}" \
	--config "${GENIMAGE_CFG}"

