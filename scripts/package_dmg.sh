#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="0.4.0"
BUILD_DIR="$ROOT_DIR/build"
DIST_DIR="$ROOT_DIR/dist"
STAGE_DIR="$DIST_DIR/stage"
DMG_PATH="$DIST_DIR/ARA-Bridge-${VERSION}-arm64.dmg"

CMAKE_BIN="$ROOT_DIR/tools/cmake-3.31.6-macos-universal/CMake.app/Contents/bin/cmake"
if [ ! -x "$CMAKE_BIN" ]; then
    CMAKE_BIN="$(command -v cmake)"
fi

echo "==> Building Release targets (ARABridge_AU, ARABridgeHelper)..."
"$CMAKE_BIN" --build "$BUILD_DIR" --target ARABridge_AU ARABridgeHelper -j 8

AU_SRC="$BUILD_DIR/ARABridge_artefacts/Release/AU/ARA Bridge.component"
HELPER_SRC="$BUILD_DIR/ARABridgeHelper_artefacts/Release/ARA Bridge Helper.app"

if [ ! -d "$AU_SRC" ] || [ ! -d "$HELPER_SRC" ]; then
    echo "ERROR: Built artefacts not found." >&2
    exit 1
fi

echo "==> Preparing DMG staging directory..."
rm -rf "$STAGE_DIR" "$DMG_PATH"
mkdir -p "$STAGE_DIR"

cp -R "$AU_SRC" "$STAGE_DIR/ARA Bridge.component"
cp -R "$HELPER_SRC" "$STAGE_DIR/ARA Bridge Helper.app"
cp "$ROOT_DIR/README.md" "$STAGE_DIR/README.md"

codesign --force --deep --sign - "$STAGE_DIR/ARA Bridge.component"
codesign --force --deep --sign - "$STAGE_DIR/ARA Bridge Helper.app"

cat > "$STAGE_DIR/Install ARA Bridge.command" <<'INSTALL_EOF'
#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
AU_DEST="$HOME/Library/Audio/Plug-Ins/Components/ARA Bridge.component"
HELPER_DEST="/Applications/ARA Bridge Helper.app"

echo "========================================"
echo "  Installing ARA Bridge (Apple Silicon)"
echo "========================================"

killall "ARA Bridge Helper" 2>/dev/null || true

mkdir -p "$HOME/Library/Audio/Plug-Ins/Components"
rm -rf "$AU_DEST"
cp -R "$SCRIPT_DIR/ARA Bridge.component" "$AU_DEST"
xattr -dr com.apple.quarantine "$AU_DEST" 2>/dev/null || true
codesign --force --deep --sign - "$AU_DEST"
echo "[OK] Installed $AU_DEST"

rm -rf "$HELPER_DEST"
cp -R "$SCRIPT_DIR/ARA Bridge Helper.app" "$HELPER_DEST"
xattr -dr com.apple.quarantine "$HELPER_DEST" 2>/dev/null || true
codesign --force --deep --sign - "$HELPER_DEST"
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$HELPER_DEST"
echo "[OK] Installed $HELPER_DEST"

killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "[OK] Refreshed macOS Audio Unit cache"

echo ""
echo "Launching ARA Bridge Helper..."
open "$HELPER_DEST"
echo ""
echo "Done! Next steps in Logic Pro:"
echo "  1. Settings -> Audio -> Audio File Editor -> External Sample Editor: select 'ARA Bridge Helper.app'"
echo "  2. File -> Project Settings -> Synchronization -> MIDI -> enable 'Listen to MMC Input'"
echo "  3. Restart Logic Pro and insert Audio Units -> ARABridge -> ARA Bridge"
echo ""
read -n 1 -s -r -p "Press any key to close..."
echo ""
INSTALL_EOF

chmod +x "$STAGE_DIR/Install ARA Bridge.command"

echo "==> Creating DMG at $DMG_PATH..."
hdiutil create \
    -volname "ARA Bridge ${VERSION}" \
    -srcfolder "$STAGE_DIR" \
    -ov \
    -format UDZO \
    "$DMG_PATH"

rm -rf "$STAGE_DIR"
echo "==> Done! Created: $DMG_PATH"
ls -lh "$DMG_PATH"
