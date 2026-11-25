#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILDROOT_DIR="${ROOT_DIR}/buildroot"
BR2_EXTERNAL_DIR="${ROOT_DIR}/br2-external"
OUT_DIR="${ROOT_DIR}/output"
DL_DIR="${BR2_DL_DIR:-${ROOT_DIR}/dl}"

if [ ! -d "${BUILDROOT_DIR}" ]; then
	"${ROOT_DIR}/scripts/setup-buildroot.sh"
fi

mkdir -p "${OUT_DIR}" "${DL_DIR}"

export BR2_EXTERNAL="${BR2_EXTERNAL_DIR}"
export BR2_DL_DIR="${DL_DIR}"

if [ ! -f "${OUT_DIR}/.config" ] || [ "${1:-}" = "defconfig" ]; then
	echo "Configuring Buildroot with envhub_rpi5_defconfig..."
	make -C "${BUILDROOT_DIR}" O="${OUT_DIR}" envhub_rpi5_defconfig
	[ "${1:-}" = "defconfig" ] && exit 0
fi

if [ $# -gt 0 ]; then
	exec make -C "${BUILDROOT_DIR}" O="${OUT_DIR}" "$@"
fi

echo "Building firmware image for Raspberry Pi 5 in ${OUT_DIR}..."
make -C "${BUILDROOT_DIR}" O="${OUT_DIR}"

echo ""
echo "Build complete! Generated artifacts in ${OUT_DIR}/images/:"
ls -lh "${OUT_DIR}/images/"
