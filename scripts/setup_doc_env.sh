#!/usr/bin/env bash
# 文档生成用 Python 虚拟环境（python-docx）
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
python3 -m venv .venv_doc
.venv_doc/bin/pip install -q -U pip
.venv_doc/bin/pip install -q python-docx matplotlib -i https://pypi.org/simple
.venv_doc/bin/python -c 'import docx; import matplotlib; print("doc env ready")'
