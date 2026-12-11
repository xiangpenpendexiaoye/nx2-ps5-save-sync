#!/usr/bin/env bash
# Field-level JSON merge check, on the real It Takes Two saves in tests/fixtures.
#
#   wsl -d devkit -- bash /mnt/c/.../tests/jsonsave.sh
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP="${HERE}/../app/source"
OUT=/tmp/ps5savesync-jsontest

gcc -O1 -Wall -Wextra -std=gnu11 -I"${APP}" \
    "${HERE}/jsonsave_test.c" "${APP}/jsonsave.c" "${APP}/util.c" -o "${OUT}" || exit 1

"${OUT}" "${HERE}/fixtures/it2_ns2.json" "${HERE}/fixtures/it2_ps5.json"
status=$?
rm -f "${OUT}"
exit ${status}
