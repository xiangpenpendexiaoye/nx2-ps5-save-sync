#!/usr/bin/env bash
# Decoder checks: a PNG, a JPEG, and the two embedded console badges.
#
#   bash tests/image.sh
#
# The PS5 icon is optional: point FIXTURES at an exported save directory that
# contains sce_sys/icon0.png; without it only the shipped JPEG is checked.
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP="${HERE}/../app/source"
OUT=/tmp/ps5savesync-imgtest

gcc -O1 -Wall -Wextra -std=gnu11 -I"${APP}" \
    "${HERE}/image_test.c" "${APP}/image.c" "${APP}/util.c" -lz -ljpeg -o "${OUT}" || exit 1

FIXTURES="${FIXTURES:-${HERE}/fixtures}"
PNG="${FIXTURES}/ps5_extract/PPSA13198/sdimg_sce_bu_StellarBladeSave00/sce_sys/icon0.png"
ARGS=("${HERE}/../app/icon.jpg")
if [ -f "${PNG}" ]; then
    ARGS=("${PNG}" "${ARGS[@]}")
else
    echo "(optional PS5 icon fixture not found; skipping that check)"
fi
"${OUT}" "${ARGS[@]}" | tail -4
status=${PIPESTATUS[0]}
rm -f "${OUT}"

echo
echo "== embedded artwork (PS5 / Switch 2 badges) =="
gcc -O1 -Wall -Wextra -std=gnu11 -I"${APP}" \
    "${HERE}/assets_test.c" "${APP}/assets.c" "${APP}/assets_data.c" \
    "${APP}/image.c" "${APP}/util.c" -lz -ljpeg -o "${OUT}" || exit 1
"${OUT}" || status=1
rm -f "${OUT}"

exit ${status}
