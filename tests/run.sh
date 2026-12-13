#!/usr/bin/env bash
# Builds and runs the host tests inside WSL (gcc, no libnx required).
#
#   bash tests/run.sh   (or: wsl -d devkit -- bash tests/run.sh)
#
# FIXTURES may point at a real PS5 / Switch 2 export pair; when the files are
# missing the GVAS identity tests are skipped instead of failing.
set -u

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP="${HERE}/../app/source"
OUT=/tmp/ps5savesync-test
STATUS=0

echo "== unit tests (util / json / gvas / profile) =="
gcc -O1 -Wall -Wextra -std=gnu11 -I"${APP}" \
    "${HERE}/host_test.c" \
    "${APP}/util.c" "${APP}/json.c" "${APP}/gvas.c" "${APP}/profile.c" "${APP}/pattern.c" \
    -o "${OUT}" || exit 1

FIXTURES="${FIXTURES:-${HERE}/fixtures}"
"${OUT}" \
    "${FIXTURES}/ps5_extract/PPSA13198/sdimg_sce_bu_StellarBladeSave00/ue4savegame.dpx.sav" \
    "${FIXTURES}/ns2_out/StellarBladeSave00" \
    "${FIXTURES}/ps5_extract/PPSA13198/sdimg_sce_bu_StellarBladeSetting/ue4savegame.dpx.sav" \
    "${FIXTURES}/ns2_extract/StellarBladeSetting" || STATUS=1
rm -f "${OUT}"

echo
echo "== protocol tests (Garlic SaveMgr client, stubbed sockets) =="
gcc -O1 -Wall -Wextra -std=gnu11 -I"${APP}" \
    "${HERE}/protocol_test.c" "${HERE}/host_net_stub.c" \
    "${APP}/util.c" "${APP}/json.c" "${APP}/gvas.c" "${APP}/profile.c" "${APP}/pattern.c" "${APP}/ps5.c" \
    -o "${OUT}" || exit 1
"${OUT}" || STATUS=1
rm -f "${OUT}"

exit ${STATUS}
