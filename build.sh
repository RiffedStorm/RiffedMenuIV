#!/usr/bin/env bash
# RiffedMenu IV: build -> deploy to the game folder -> optionally launch GTA IV through Steam.
#
#   ./build.sh           build and deploy the dev build: RiffedMenuIV.asi (loader) + RiffedMenuIV\RiffedMenuIV-core.dll.
#                        While the game runs, only the core is replaced and the game hot-reloads it within a second.
#   ./build.sh --release deploy the single-file build (what gets shared; no hot reload). The game must be closed.
#                        The file is also left at build/release/RiffedMenuIV.asi.
#   ./build.sh --run     also start the game through Steam and follow RiffedMenuIV.log
#   ./build.sh --clean   wipe the build dir first
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAME_DIR="$(cd "$HERE/.." && pwd)"
BUILD_DIR="$HERE/build"
RUN=0
RELEASE=0
for a in "$@"; do
    case "$a" in
        --run)   RUN=1 ;;
        --release) RELEASE=1 ;;
        --clean) rm -rf "$BUILD_DIR" ;;
        -h|--help) sed -n '2,10p' "$0"; exit 0 ;;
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
LOADER="$BUILD_DIR/RiffedMenuIV.asi"
CORE="$BUILD_DIR/RiffedMenuIV-core.dll"
SINGLE="$BUILD_DIR/release/RiffedMenuIV.asi"
for f in "$LOADER" "$CORE" "$SINGLE"; do [ -f "$f" ] || { err "build produced no $f"; exit 1; }; done
CORE_DIR="$GAME_DIR/RiffedMenuIV"
mkdir -p "$CORE_DIR"

# build/deployed/ keeps an unstripped copy of what was last deployed, to tell what changed
# (strip stamps the current time into the PE header, so stripped files never compare equal).
DEPLOYED="$BUILD_DIR/deployed"
mkdir -p "$DEPLOYED"
changed() { ! cmp -s "$1" "$DEPLOYED/$2"; }   # build output $1 vs last deployed copy named $2

# Strips $1 into $2 via a temp file and a rename, so the game never sees a half-written file.
# Returns 1 (and leaves $2 alone) when that build was already deployed there.
deploy() {
    local key; key="$(basename "$2")"
    [ -f "$2" ] && ! changed "$1" "$key" && return 1
    local tmp="$2.tmp"
    i686-w64-mingw32-objcopy --only-keep-debug "$1" "$BUILD_DIR/$(basename "$1").debug"
    i686-w64-mingw32-strip -o "$tmp" "$1" || { err "strip failed for $1"; exit 1; }
    mv -f "$tmp" "$2"
    cp -f "$1" "$DEPLOYED/$key"
}

# The game itself (not the PlayGTAIV.exe launcher, which lingers for a few seconds after exit).
running=0
host pgrep -f '[\\/]GTAIV\.exe' >/dev/null 2>&1 && running=1

if [ "$RELEASE" = 1 ]; then
    [ "$running" = 0 ] || { err "GTA IV is running - close it first to switch to the single-file build."; exit 1; }
    deploy "$SINGLE" "$GAME_DIR/RiffedMenuIV.asi" || true
    rm -f "$CORE_DIR/RiffedMenuIV-core.dll"
    rm -f "$GAME_DIR/RiffedMenuIV-crash.dmp"
    ok "Deployed the single-file build ($(du -h "$GAME_DIR/RiffedMenuIV.asi" | cut -f1)). To share: $SINGLE"
elif [ "$running" = 1 ]; then
    if deploy "$CORE" "$CORE_DIR/RiffedMenuIV-core.dll"; then ok "Core updated - the game reloads it within a second."
    else info "Core unchanged - nothing to reload."; fi
    if changed "$LOADER" RiffedMenuIV.asi; then
        err "The loader (hooks, input, ScriptHook thread) changed too: restart the game and run ./build.sh again for that part."
    fi
else
    deploy "$LOADER" "$GAME_DIR/RiffedMenuIV.asi" || true
    deploy "$CORE" "$CORE_DIR/RiffedMenuIV-core.dll" || true
    rm -f "$GAME_DIR/RiffedMenuIV-crash.dmp"
    ok "Deployed the dev build (loader $(du -h "$GAME_DIR/RiffedMenuIV.asi" | cut -f1), core $(du -h "$CORE_DIR/RiffedMenuIV-core.dll" | cut -f1))."
fi

[ "$RUN" = 1 ] || exit 0
rm -f "$GAME_DIR/RiffedMenuIV.log"
info "Starting GTA IV through Steam..."
host steam steam://rungameid/12210 >/dev/null 2>&1 &
for _ in $(seq 1 120); do [ -f "$GAME_DIR/RiffedMenuIV.log" ] && break; sleep 1; done
[ -f "$GAME_DIR/RiffedMenuIV.log" ] || { err "RiffedMenuIV.log never appeared - the ASI loader did not load the plugin."; exit 1; }
tail -n +1 -F "$GAME_DIR/RiffedMenuIV.log"
