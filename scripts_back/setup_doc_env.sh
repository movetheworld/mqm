#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
python3 -m venv .venv_doc
.venv_doc/bin/pip install python-docx -q -i https://pypi.org/simple
.venv_doc/bin/pip install matplotlib -q -i https://pypi.org/simple || true
# Linux/WSL：安装系统 CJK 字体（需 sudo；失败则依赖 Windows 挂载或 fetch_cjk_font.sh）
if command -v apt-get >/dev/null 2>&1; then
  sudo apt-get update -qq 2>/dev/null || true
  sudo apt-get install -y -qq fonts-noto-cjk fonts-wqy-microhei 2>/dev/null || true
fi
.venv_doc/bin/python -c 'import docx; print("python-docx ready")'
