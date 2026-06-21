#!/usr/bin/env bash
# 生成 Word 设计说明书
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ ! -x .venv_doc/bin/python ]]; then
  bash scripts/setup_doc_env.sh
fi
# 无 Windows 字体且未装 apt 字体时，尝试下载 Noto
if [[ ! -f docs/fonts/NotoSansSC-Regular.otf ]] \
   && [[ ! -f /mnt/c/Windows/Fonts/msyh.ttc ]]; then
  bash scripts/fetch_cjk_font.sh 2>/dev/null || true
fi
.venv_doc/bin/python scripts/generate_design_doc.py
ls -la docs/MQM_SystemC_系统设计说明书.docx
