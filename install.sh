#!/bin/sh
set -eu
winixcopy_root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
winixcopy_prefix=${WINIXCOPY_PREFIX:-"$HOME/.local"}
python3 "$winixcopy_root/tools/build-log-capture"
python3 "$winixcopy_root/tools/build-job-binding"
cmake -S "$winixcopy_root" -B "$winixcopy_root/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$winixcopy_prefix" \
    -DWINIXCOPY_CAPTURE_LIBRARY="$(python3 "$winixcopy_root/tools/build-log-capture" --print-library)" \
    -DWINIXCOPY_JOB_BINDING_LIBRARY="$(python3 "$winixcopy_root/tools/build-job-binding" --print-library)"
cmake --build "$winixcopy_root/build" --parallel 2
cmake --install "$winixcopy_root/build"
"$winixcopy_prefix/bin/winix-copy-integration" install
printf '%s\n' "Installed Winix Copy. Run $winixcopy_prefix/bin/winix-copy --enable to enable it."
