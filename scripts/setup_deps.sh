#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT_DIR/third_party"

if [ ! -d "$ROOT_DIR/third_party/JUCE" ]; then
    echo "==> Cloning JUCE 8.0.15..."
    git clone --depth 1 --branch 8.0.15 https://github.com/juce-framework/JUCE.git "$ROOT_DIR/third_party/JUCE"
fi

echo "==> Applying ARA Bridge JUCE VST3/ARA patch..."
git -C "$ROOT_DIR/third_party/JUCE" apply --check "$ROOT_DIR/patches/juce-8.0.15-ara-vst3.patch" 2>/dev/null \
    && git -C "$ROOT_DIR/third_party/JUCE" apply "$ROOT_DIR/patches/juce-8.0.15-ara-vst3.patch" \
    || echo "    (Patch already applied)"

if [ ! -d "$ROOT_DIR/third_party/ARA_SDK" ]; then
    echo "==> Cloning Celemony ARA_SDK 2.1.0..."
    git clone --depth 1 --branch releases/2.1.0 https://github.com/Celemony/ARA_SDK.git "$ROOT_DIR/third_party/ARA_SDK"
fi

echo "==> Dependencies ready! Now run:"
echo "    cmake -B build -DCMAKE_BUILD_TYPE=Release"
echo "    cmake --build build --target ARABridge_AU ARABridgeHelper ARASmokeTest -j 8"
