#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILDROOT_TAG="2026.02.3"
BUILDROOT_DIR="${ROOT_DIR}/buildroot"

if [ -d "${BUILDROOT_DIR}/.git" ]; then
	echo "Buildroot already present at ${BUILDROOT_DIR}"
	git -C "${BUILDROOT_DIR}" describe --tags --always
	exit 0
fi

echo "Cloning Buildroot ${BUILDROOT_TAG} into ${BUILDROOT_DIR}..."
git clone --depth 1 --branch "${BUILDROOT_TAG}" \
	https://gitlab.com/buildroot.org/buildroot.git "${BUILDROOT_DIR}"
echo "Done."

