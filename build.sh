#!/usr/bin/env bash
# 项目标准编译入口。流水 trace 默认开启，仿真结束自动导出 HTML。
set -euo pipefail
cd "$(dirname "$0")"
make all test
if [[ "${RUN_TEST:-1}" == "1" ]]; then
  ./test_mqm
fi
