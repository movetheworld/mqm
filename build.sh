#!/usr/bin/env bash
# 项目标准编译入口：构建 test_mqm 并运行回归。
set -euo pipefail
cd "$(dirname "$0")"
make test
./test_mqm
