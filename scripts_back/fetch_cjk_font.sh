#!/usr/bin/env bash
# 下载 Noto Sans SC 到 docs/fonts，供无 Windows 字体挂载的 Linux 环境使用
set -euo pipefail
cd "$(dirname "$0")/.."
FONT_DIR="docs/fonts"
FONT_FILE="${FONT_DIR}/NotoSansSC-Regular.otf"
URL="https://github.com/notofonts/noto-cjk/raw/main/Sans/OTF/SimplifiedChinese/NotoSansSC-Regular.otf"

mkdir -p "$FONT_DIR"
if [[ -f "$FONT_FILE" && -s "$FONT_FILE" ]]; then
  echo "CJK font already present: $FONT_FILE"
  exit 0
fi

echo "Downloading NotoSansSC-Regular.otf ..."
if command -v curl >/dev/null 2>&1; then
  curl -fsSL -o "$FONT_FILE" "$URL"
elif command -v wget >/dev/null 2>&1; then
  wget -q -O "$FONT_FILE" "$URL"
else
  echo "Need curl or wget to download font." >&2
  exit 1
fi
ls -la "$FONT_FILE"
