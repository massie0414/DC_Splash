#!/usr/bin/env bash
set -eo pipefail
# These paths resolve inside the DreamSDK installation that runs this script.
export PATH="/usr/bin:/bin:/mingw64/bin:/opt/toolchains/dc/kos/utils/build_wrappers:/opt/dreamsdk/addons:$PATH"
source /opt/toolchains/dc/kos/environ.sh
cd -- "$(dirname -- "$0")/.."
if [ "$#" -eq 0 ]; then
    set -- all
fi
exec make "$@"

