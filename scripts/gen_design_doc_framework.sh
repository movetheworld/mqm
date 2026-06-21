#!/usr/bin/env bash
# 生成 Word 设计说明书（含流程图 PNG）
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ ! -x .venv_doc/bin/python ]]; then
  bash scripts/setup_doc_env.sh
fi
.venv_doc/bin/pip install -q matplotlib 2>/dev/null || bash scripts/setup_doc_env.sh
.venv_doc/bin/python scripts/generate_design_doc_framework.py
ls -la docs/MQM_SystemC_设计说明书.docx docs/diagrams/*.png 2>/dev/null || true
