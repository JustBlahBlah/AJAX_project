#!/bin/sh

set -eu

TARGET_DIR="$1"

# Add 40-pin header UART0 (GPIO14/15 -> ttyAMA0) alongside RPi5 JST-SH Debug UART (ttyAMA10)
if [ -e "${TARGET_DIR}/etc/inittab" ]; then
	grep -qE '^ttyAMA0::' "${TARGET_DIR}/etc/inittab" || \
		sed -i '/GENERIC_SERIAL/a\
ttyAMA0::respawn:/sbin/getty -L ttyAMA0 115200 vt100 # Header UART0 (GPIO14/15)' "${TARGET_DIR}/etc/inittab"
fi

# Ensure init script is executable and persistent CSV directory exists on ext4 rootfs
if [ -f "${TARGET_DIR}/etc/init.d/S80envhub" ]; then
	chmod 0755 "${TARGET_DIR}/etc/init.d/S80envhub"
fi
mkdir -p "${TARGET_DIR}/var/lib/envhub"

