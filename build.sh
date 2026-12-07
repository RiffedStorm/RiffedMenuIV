#!/usr/bin/env bash
# RiffedMenu IV: build -> deploy to the game folder -> optionally launch GTA IV through Steam.
#
#   ./build.sh           build and deploy RiffedMenuIV.asi next to GTAIV.exe
#   ./build.sh --run     also start the game through Steam and follow RiffedMenuIV.log
#   ./build.sh --clean   wipe the build dir first
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAME_DIR="$(cd "$HERE/.." && pwd)"
BUILD_DIR="$HERE/build"
RUN=0
for a in "$@"; do
    case "$a" in
        --run)   RUN=1 ;;
        --clean) rm -rf "$BUILD_DIR" ;;
        -h|--help) sed -n '2,7p' "$0"; exit 0 ;;
        *) echo "unknown option: $a" >&2; exit 2 ;;
    esac
done

info() { printf '\e[1;36m[RiffedMenuIV]\e[0m %s\n' "$*"; }
ok()   { printf '\e[1;32m[RiffedMenuIV]\e[0m %s\n' "$*"; }
err()  { printf '\e[1;31m[RiffedMenuIV]\e[0m %s\n' "$*" >&2; }

if [ -f /run/.containerenv ] || [ -n "${CONTAINER_ID:-}" ]; then host() { distrobox-host-exec "$@"; }; else host() { "$@"; }; fi

if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    cmake -S "$HERE" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
          -DCMAKE_TOOLCHAIN_FILE="$HERE/cmake/mingw-i686.cmake" >/dev/null || { err "cmake configure failed"; exit 1; }
fi
cmake --build "$BUILD_DIR" || { err "build failed"; exit 1; }
ASI="$BUILD_DIR/RiffedMenuIV.asi"
[ -f "$ASI" ] || { err "build produced no $ASI"; exit 1; }

if host pgrep -f '[G]TAIV\.exe' >/dev/null 2>&1; then
    err "GTA IV is running - close it first so the .asi can be replaced."; exit 1
fi
i686-w64-mingw32-objcopy --only-keep-debug "$ASI" "$BUILD_DIR/RiffedMenuIV.asi.debug"
i686-w64-mingw32-strip -o "$GAME_DIR/RiffedMenuIV.asi" "$ASI" || { err "deploy failed"; exit 1; }
rm -f "$GAME_DIR/RiffedMenuIV-crash.dmp"
ok "Deployed RiffedMenuIV.asi ($(du -h "$GAME_DIR/RiffedMenuIV.asi" | cut -f1)) -> $GAME_DIR"

[ "$RUN" = 1 ] || exit 0
rm -f "$GAME_DIR/RiffedMenuIV.log"
info "Starting GTA IV through Steam..."
host steam steam://rungameid/12210 >/dev/null 2>&1 &
for _ in $(seq 1 120); do [ -f "$GAME_DIR/RiffedMenuIV.log" ] && break; sleep 1; done
[ -f "$GAME_DIR/RiffedMenuIV.log" ] || { err "RiffedMenuIV.log never appeared - the ASI loader did not load the plugin."; exit 1; }
tail -n +1 -F "$GAME_DIR/RiffedMenuIV.log"
