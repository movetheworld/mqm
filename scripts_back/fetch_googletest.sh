#!/usr/bin/env bash
# 拉取 GoogleTest（仅当 third_party/googletest 不存在时）。
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GTEST_DIR="$ROOT/third_party/googletest"
if [[ -f "$GTEST_DIR/googletest/src/gtest-all.cc" ]]; then
  exit 0
fi
mkdir -p "$ROOT/third_party"
git clone --depth 1 --branch v1.14.0 \
  https://github.com/google/googletest.git "$GTEST_DIR"
