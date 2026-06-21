#!/usr/bin/env python3
"""将 qmu.cpp 中 Thread_* / Method_* 实现集中到单一连续块。"""
from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
QMU_CPP = ROOT / "src" / "qmu.cpp"

PROCESS_ORDER = [
    "Thread_doorbell_parser",
    "Thread_bps_credit_table",
    "Method_initialize_ram",
    "Method_crs_generation",
    "Method_queue_management",
    "Method_flow_calibration",
    "Method_chan_management",
]

SECTION_MARKERS = (
    "// ----- SC_METHOD 进程实现：Method_initialize_ram（复位；其余 Method_* 见文件后部）-----\n\n",
    "// ----- SC_THREAD 进程实现（与 qmu.h 注册顺序一致）-----\n\n",
    "// ----- SC_METHOD 进程实现（slot/clk 敏感，与 qmu.h 注册顺序一致）-----\n\n",
)


def extract_function(content: str, func_name: str) -> tuple[str, int, int]:
    pattern = (
        rf"((?://[^\n]*\n|/\*[\s\S]*?\*/\s*)*)"
        rf"void QMU::{re.escape(func_name)}\(\)"
    )
    m = re.search(pattern, content)
    if not m:
        raise RuntimeError(f"function not found: {func_name}")
    start = m.start(1)
    line_start = content.rfind("\n", 0, start) + 1
    pre = content[line_start:start]
    if pre.strip().startswith("// -----"):
        start = line_start
    brace = content.find("{", m.end())
    depth = 0
    j = brace
    while j < len(content):
        ch = content[j]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                j += 1
                break
        j += 1
    while j < len(content) and content[j] in "\r\n":
        j += 1
    return content[start:j], start, j


def main() -> None:
    content = QMU_CPP.read_text(encoding="utf-8")
    chunks: list[str] = []
    removals: list[tuple[int, int]] = []
    for name in PROCESS_ORDER:
        chunk, s, e = extract_function(content, name)
        chunks.append(chunk.strip())
        removals.append((s, e))
    for s, e in sorted(removals, reverse=True):
        content = content[:s] + content[e:]
    for marker in SECTION_MARKERS:
        content = content.replace(marker, "")
    block_header = (
        "// =============================================================================\n"
        "// SC 进程入口（Thread_* / Method_*，与 qmu.h 中 SC_THREAD/SC_METHOD 注册顺序一致）\n"
        "// =============================================================================\n\n"
    )
    block = block_header + "\n\n".join(chunks) + "\n\n"
    anchor = content.find("// Q00 vpe_db_transport")
    if anchor < 0:
        anchor = len(content)
    pos = content.rfind("// =============================================================================", 0, anchor)
    if pos < 0:
        pos = anchor
    content = content[:pos] + block + content[pos:]
    QMU_CPP.write_text(content, encoding="utf-8")
    print(f"Reordered {len(PROCESS_ORDER)} SC process functions in {QMU_CPP}")


if __name__ == "__main__":
    main()
