#!/bin/sh
# Portable POSIX launcher for LS Local Split-Screen MP Mod (Longshot v4.2.0).
# Single-instance 2-player local split-screen co-op (Player 1 + Childhood Friend).
#
# Usage:
#   ./play-splitscreen.sh                 launch fullscreen
#   OOT_SPLIT_FULLSCREEN=0 ./play-splitscreen.sh   launch windowed
#   ./play-splitscreen.sh --check         verify required files without launching
#   ./play-splitscreen.sh --broad-follow  regroup on room switches and item presentations
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
BUILDER="${LS_SPLIT_BUILDER:-$HERE/version-split-4.2.0/Longshot}"
INSTALL="${LS_SPLIT_INSTALL:-$HERE/coop}"
PROFILE="$INSTALL/profile"
BUILDS="$INSTALL/builds"
GAME="$BUILDS/default"
MODSO="$INSTALL/squadala/hookshot_coop.so"
PUPPET="$PROFILE/mods/coop-puppet"
LOG="${LS_SPLIT_LOG:-$HERE/last-run-log-splitscreen.txt}"
MEMMAX="${OOT_SPLIT_MEMMAX:-9G}"
SWAPMAX="${OOT_SPLIT_SWAPMAX:-3G}"

export LICHII_COOP_LOCAL_BROAD_FOLLOW="${LICHII_COOP_LOCAL_BROAD_FOLLOW:-0}"
if [ "${1:-}" = "--broad-follow" ]; then
    export LICHII_COOP_LOCAL_BROAD_FOLLOW=1
    shift
fi

fail() {
    echo "LS Local Split-Screen MP Mod: $1" >&2
    exit 1
}

[ -x "$BUILDER" ] || fail "Custom Longshot v4.2.0 builder missing ($BUILDER)."
[ -x "$GAME/longshot-game" ] || fail "Game binary missing ($GAME/longshot-game). Run scripts/build-longshot-4.2.0-coop.sh with GAME_NUP first."
[ -f "$GAME/longshot_vk.so" ] || fail "Vulkan renderer missing ($GAME/longshot_vk.so)."
[ -f "$MODSO" ] || fail "Co-op module missing ($MODSO)."
[ -d "$PUPPET/romfs" ] || fail "Companion mod pack missing ($PUPPET)."

if [ "${1:-}" = "--check" ]; then
    echo "OK: LS Local Split-Screen MP Mod ready ($GAME); module $(md5sum "$MODSO" | cut -c1-8), renderer $(md5sum "$GAME/longshot_vk.so" | cut -c1-8)"
    exit 0
fi

export LONGSHOT_CACHE="${LONGSHOT_CACHE:-$HERE/cache}"
export LONGSHOT_STORE="${LONGSHOT_STORE:-$HERE/store}"
export LONGSHOT_SHADER_STORE="${LONGSHOT_SHADER_STORE:-$HERE/shader-store}"

export HOS_DISCORD="${HOS_DISCORD:-0}"
export HOS_CRASH_WATCH="${HOS_CRASH_WATCH:-0}"
export LONGSHOT_NO_UPDATE_CHECK="${LONGSHOT_NO_UPDATE_CHECK:-1}"
export RX_VK_SPLIT_POC="${RX_VK_SPLIT_POC:-1}"
export LICHII_COOP_LOCAL_UPSCALER_DEFAULT="${LICHII_COOP_LOCAL_UPSCALER_DEFAULT:-smooth}"
export LICHII_COOP_LOCAL_ROUTE="${LICHII_COOP_LOCAL_ROUTE:-alt}"
export LICHII_COOP_LOCAL_FAIRY="${LICHII_COOP_LOCAL_FAIRY:-1}"
export LICHII_COOP_LOCAL_FAIRY_ACTOR="${LICHII_COOP_LOCAL_FAIRY_ACTOR:-CoopFairy_Saria}"
export LICHII_COOP_MASK_SHOW="${LICHII_COOP_MASK_SHOW:-saria}"
export RX_VK_CAP_SPARE_MB="${RX_VK_CAP_SPARE_MB:-256}"
export RX_VK_CGROUP_PRESSURE="${RX_VK_CGROUP_PRESSURE:-1}"
export RX_VK_FREED_RETIRE="${RX_VK_FREED_RETIRE:-1}"

case "${XDG_CURRENT_DESKTOP:-}" in
    *gamescope*) ;;
    *) [ -n "${SDL_VIDEO_DRIVER:-}${SDL_VIDEODRIVER:-}" ] || export SDL_VIDEO_DRIVER=x11 SDL_VIDEODRIVER=x11 ;;
esac

FS_FLAG="system/graphics:fullscreen=true"
[ "${OOT_SPLIT_FULLSCREEN:-1}" = "0" ] && FS_FLAG="system/graphics:fullscreen=false"

[ -f "$LOG" ] && mv -f "$LOG" "${LOG%.txt}.prev.txt"
echo "$(date '+%F %T') LS Local Split-Screen MP Mod: $GAME, profile $PROFILE, upscaler ${LICHII_COOP_LOCAL_UPSCALER_DEFAULT}" >"$LOG"

if command -v systemd-run >/dev/null 2>&1; then
    exec systemd-run --user --scope -q -p MemoryMax="$MEMMAX" -p MemorySwapMax="$SWAPMAX" \
        prlimit --core=1:1 sh -c 'echo 0 >/proc/self/coredump_filter && exec "$@"' -- \
        "$BUILDER" play --profile "$PROFILE" --builds-dir "$BUILDS" --set "$FS_FLAG" --output text "$@" >>"$LOG" 2>&1
else
    exec "$BUILDER" play --profile "$PROFILE" --builds-dir "$BUILDS" --set "$FS_FLAG" --output text "$@" >>"$LOG" 2>&1
fi
