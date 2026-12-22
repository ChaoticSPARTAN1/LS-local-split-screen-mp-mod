#!/usr/bin/env bash
set -euo pipefail

# Out-of-the-box end-to-end builder for LS Local Split-Screen MP Mod (Longshot v4.2.0).
#
# Required environment variables:
#   WORK_DIR              Isolated output/build directory
#   LONGSHOT_420_SRC      Clean checkout of MagicBeanDev/Longshot v4.2.0 (2843429f)
#   SQUADALA_015_SRC      Clean checkout of daurosk/oot-remake-multiplayer v0.15.0
#   LONGSHOT_BUILDER_420  Stock longshot-builder v4.2.0 binary (used for `from-source`)
#
# Optional environment variables:
#   GAME_NUP              Path to your legally dumped base game .nup file.
#                         When set, builds the custom childhood-friend asset pack (mesh,
#                         textures, 677-clip voice pack, 2P HUD), registers it in the
#                         Longshot v4.2.0 profile mod list, runs `Longshot build`, and
#                         writes a ready-to-run `$WORK_DIR/play-splitscreen.sh`.
#   JOBS                  Parallel compiler jobs (default: 3)
#   SKIP_TESTS            Set to 1 to skip running coop_tests (default: 0)

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK_DIR="${WORK_DIR:?Set WORK_DIR to an isolated build folder}"
LONGSHOT_420_SRC="${LONGSHOT_420_SRC:?Set LONGSHOT_420_SRC to Longshot v4.2.0 source dir}"
SQUADALA_015_SRC="${SQUADALA_015_SRC:?Set SQUADALA_015_SRC to Squadala v0.15.0 source dir}"
LONGSHOT_BUILDER_420="${LONGSHOT_BUILDER_420:?Set LONGSHOT_BUILDER_420 to stock v4.2.0 builder binary}"
GAME_NUP="${GAME_NUP:-}"
JOBS="${JOBS:-3}"
SKIP_TESTS="${SKIP_TESTS:-0}"

mkdir -p "$WORK_DIR"
WORK_DIR="$(cd "$WORK_DIR" && pwd)"

export LONGSHOT_CACHE="${LONGSHOT_CACHE:-$WORK_DIR/cache}"
export LONGSHOT_STORE="${LONGSHOT_STORE:-$WORK_DIR/store}"
export LONGSHOT_SHADER_STORE="${LONGSHOT_SHADER_STORE:-$WORK_DIR/shader-store}"

PORT_DIR="$WORK_DIR/port"
rm -rf "$PORT_DIR"
cp -a "$LONGSHOT_420_SRC" "$PORT_DIR"
rm -rf "$PORT_DIR/.git"
git -C "$PORT_DIR" init -q
git -C "$PORT_DIR" config user.name "ChaoticSPARTAN1"
git -C "$PORT_DIR" config user.email "ChaoticSPARTAN1@users.noreply.github.com"
git -C "$PORT_DIR" add -A
git -C "$PORT_DIR" commit -q -m "Baseline: Longshot v4.2.0"

echo "== 1/5 Applying Squadala v0.15.0 patches-v4 =="
for p in "$SQUADALA_015_SRC/hookshot/patches-v4/"*.patch; do
  git -C "$PORT_DIR" apply "$p"
done
git -C "$PORT_DIR" add -A
git -C "$PORT_DIR" commit -q -m "Apply Squadala v0.15.0 patches-v4"

echo "== 2/5 Applying Split-Screen Co-op v4.2.0 patch & embedding system/squadala =="
git -C "$PORT_DIR" apply "$REPO_ROOT/patches-v4-split/0001-longshot-v4.2.0-splitscreen-coop.patch"
rm -rf "$PORT_DIR/game/mods/squadala"
cp -a "$REPO_ROOT/mods/squadala-ui" "$PORT_DIR/game/mods/squadala"
git -C "$PORT_DIR" add -A
git -C "$PORT_DIR" commit -q -m "Apply split-screen co-op v4.2.0 port"

ARCHIVE="$WORK_DIR/port-split-4.2.0.tar.gz"
git -C "$PORT_DIR" archive --prefix=port/ --format=tar.gz HEAD -o "$ARCHIVE"

echo "== 3/5 Building custom Longshot v4.2.0 split-screen builder via from-source =="
rm -rf "$WORK_DIR/version-split-4.2.0"
"$LONGSHOT_BUILDER_420" from-source \
  --archive "$ARCHIVE" \
  --out "$WORK_DIR/version-split-4.2.0" \
  --name split-4.2.0 \
  --jobs "$JOBS" \
  --output text

echo "== 4/5 Building hookshot_coop.so and running coop_tests =="
cmake -S "$REPO_ROOT/module" -B "$WORK_DIR/module-build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCOOP_BUILD_HOOKSHOT=ON
cmake --build "$WORK_DIR/module-build" --target hookshot_coop coop_tests -j"$JOBS"
if [ "$SKIP_TESTS" != "1" ]; then
  "$WORK_DIR/module-build/tests/coop_tests"
fi

INSTALL_DIR="$WORK_DIR/coop"
PROFILE_DIR="$INSTALL_DIR/profile"
BUILDS_DIR="$INSTALL_DIR/builds"
SQUADALA_DIR="$INSTALL_DIR/squadala"
mkdir -p "$PROFILE_DIR/mods" "$BUILDS_DIR" "$SQUADALA_DIR"
cp -f "$WORK_DIR/module-build/hookshot/hookshot_coop.so" "$SQUADALA_DIR/hookshot_coop.so"
cp -f "$WORK_DIR/module-build/hookshot/hookshot_coop.so" "$WORK_DIR/version-split-4.2.0/squadala/hookshot_coop.so" 2>/dev/null || {
  mkdir -p "$WORK_DIR/version-split-4.2.0/squadala"
  cp -f "$WORK_DIR/module-build/hookshot/hookshot_coop.so" "$WORK_DIR/version-split-4.2.0/squadala/hookshot_coop.so"
}

if [ -n "$GAME_NUP" ]; then
  echo "== 5/5 Generating custom childhood-friend mod pack & building game folder =="
  PYTHONPATH="$REPO_ROOT/module/tools" python3 -m puppet_pack.build \
    --nup "$GAME_NUP" \
    --saria \
    --mod-dir "$PROFILE_DIR/mods/coop-puppet"

  python3 - "$PROFILE_DIR/profile.json" "$GAME_NUP" <<'PYEOF'
import json, os, sys
p_path, nup_path = sys.argv[1], os.path.abspath(sys.argv[2])
cfg = {
    "v": 1,
    "name": "Default",
    "game": nup_path,
    "language": "en-US",
    "prepare_shaders": False,
    "mods_recorded": 1,
    "mods": [
        {"id": "local/coop-puppet", "path": "mods/coop-puppet", "on": True}
    ],
}
if os.path.exists(p_path):
    with open(p_path, "r", encoding="utf-8") as f:
        old = json.load(f)
    old["game"] = nup_path
    mods = [m for m in old.get("mods", []) if m.get("id") != "local/coop-puppet"]
    mods.insert(0, {"id": "local/coop-puppet", "path": "mods/coop-puppet", "on": True})
    old["mods"] = mods
    old["mods_recorded"] = 1
    cfg = old
with open(p_path, "w", encoding="utf-8") as f:
    json.dump(cfg, f, indent=2)
    f.write("\n")
PYEOF

  "$WORK_DIR/version-split-4.2.0/Longshot" build \
    --profile "$PROFILE_DIR" \
    --builds-dir "$BUILDS_DIR" \
    --game "$GAME_NUP" \
    --prepare-shaders off \
    --jobs "$JOBS" \
    --output text
else
  echo "== 5/5 Skipping game build (set GAME_NUP=/path/to/game.nup to build mod pack & game folder) =="
fi

cp -f "$REPO_ROOT/scripts/play-splitscreen.sh" "$WORK_DIR/play-splitscreen.sh"
chmod +x "$WORK_DIR/play-splitscreen.sh"

echo ""
echo "Build complete:"
echo "  Builder:  $WORK_DIR/version-split-4.2.0/Longshot"
echo "  Module:   $SQUADALA_DIR/hookshot_coop.so"
echo "  Launcher: $WORK_DIR/play-splitscreen.sh"
