#!/bin/bash
set -euo pipefail

# Đóng gói file cài đặt chuẩn PortMaster (NEON85_PortMaster_X55.zip)
ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="$ROOT_DIR/build-aarch64"
DIST_DIR="$ROOT_DIR/dist-portmaster"
OUT_ZIP="$ROOT_DIR/NEON85_PortMaster_X55.zip"

if [ ! -f "$BUILD_DIR/neon85" ]; then
  echo "Chua thay file binary $BUILD_DIR/neon85."
  echo "Hay bien dich truoc bang CMake:"
  echo "  cmake -B build-aarch64 -DX55_OPTIMIZE_RK3566=ON && cmake --build build-aarch64 -j\$(nproc)"
  exit 1
fi

rm -rf "$DIST_DIR"
mkdir -p "$DIST_DIR/neon85/audio/music"
mkdir -p "$DIST_DIR/neon85/audio/alarms"
mkdir -p "$DIST_DIR/neon85/fonts"
mkdir -p "$DIST_DIR/neon85/conf"

cp "$ROOT_DIR/portmaster/NEON85.sh" "$DIST_DIR/NEON85.sh"
chmod +x "$DIST_DIR/NEON85.sh"

cp "$BUILD_DIR/neon85" "$DIST_DIR/neon85/neon85"
chmod +x "$DIST_DIR/neon85/neon85"

# Copy hướng dẫn & nhạc mẫu từ portmaster-x55/audio (hoặc public/audio nếu có)
if [ -d "$ROOT_DIR/audio" ]; then
  cp -r "$ROOT_DIR/audio/"* "$DIST_DIR/neon85/audio/" || true
elif [ -d "$ROOT_DIR/../public/audio" ]; then
  cp -r "$ROOT_DIR/../public/audio/"* "$DIST_DIR/neon85/audio/" || true
fi

# Copy font tiếng Việt nếu có trong fonts/ hoặc hệ thống (ưu tiên ChakraPetch / Orbitron / NotoSans)
if [ -d "$ROOT_DIR/fonts" ] && [ "$(ls -A "$ROOT_DIR/fonts" 2>/dev/null)" ]; then
  cp "$ROOT_DIR/fonts/"*.ttf "$DIST_DIR/neon85/fonts/" 2>/dev/null || true
fi
if [ ! -f "$DIST_DIR/neon85/fonts/ChakraPetch-Regular.ttf" ] && \
   [ ! -f "$DIST_DIR/neon85/fonts/PlusJakartaSans-Regular.ttf" ] && \
   [ ! -f "$DIST_DIR/neon85/fonts/NotoSans-Regular.ttf" ] && \
   [ -f "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf" ]; then
  cp "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf" "$DIST_DIR/neon85/fonts/" 2>/dev/null || true
  cp "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf" "$DIST_DIR/neon85/fonts/" 2>/dev/null || true
fi
if [ -z "$(ls -A "$DIST_DIR/neon85/fonts" 2>/dev/null)" ] && [ -f "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf" ]; then
  cp "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf" "$DIST_DIR/neon85/fonts/" 2>/dev/null || true
  cp "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf" "$DIST_DIR/neon85/fonts/" 2>/dev/null || true
fi

rm -f "$OUT_ZIP"
(cd "$DIST_DIR" && zip -r "$OUT_ZIP" NEON85.sh neon85)

echo "Da dong goi thanh cong: $OUT_ZIP"
echo "Giai nen NEON85_PortMaster_X55.zip vao /storage/roms/ports/ tren the nho X55."
