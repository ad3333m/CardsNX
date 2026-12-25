#!/usr/bin/env bash
# Checks that an update zip can be installed by every NXToggle/HomeNX updater
# out there. Each one refuses a zip without its own list of files ("Release
# archive does not contain a complete SwitchU installation"). The builds from
# before the folder move (sdmc:/switch/SwitchU -> sdmc:/switch/CardsNX, build
# 212 and older) look for HOME under switch/SwitchU/: without a copy there, they
# could never update again (CardsNX#104).
# Usage: tools/check_update_zip.sh HomeNX-frontend.zip
set -euo pipefail
zip_file="$1"
entries="$(unzip -Z1 "$zip_file")"
status=0
check() { # $1: which updaters, then the files they need
    local who="$1"; shift
    for file in "$@"; do
        if ! grep -qxF "$file" <<<"$entries"; then
            echo "missing for $who: $file" >&2
            status=1
        fi
    done
}
check "current updaters" atmosphere/contents/0100000000001000/exefs.nsp \
    switch/CardsNX/bin/menu/main switch/CardsNX/bin/menu/main.npdm
check "updaters from before the folder move (build 212 and older)" atmosphere/contents/0100000000001000/exefs.nsp \
    switch/SwitchU/bin/menu/main switch/SwitchU/bin/menu/main.npdm
if [[ $status -eq 0 ]]; then echo "$zip_file: installable by current and older updaters."; fi
exit $status
