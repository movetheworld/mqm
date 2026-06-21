#!/usr/bin/env bash
# 构建并运行业务流程 GTest 套件（10 用例）。
set -euo pipefail
cd "$(dirname "$0")"
make test_business
./test_mqm_business
