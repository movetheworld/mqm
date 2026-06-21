#!/usr/bin/env python3
"""从损坏的 qmu.cpp 恢复单份源码并集中 SC 进程实现。"""
from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
QMU_CPP = ROOT / "src" / "qmu.cpp"

INCLUDES = """#include "../inc/qmu.h"
#include <iostream>
#include "../inc/mqm_regs.h"
#include "../inc/mqm_sched_ram.h"

"""

SC_HEADER = (
    "// =============================================================================\n"
    "// SC 进程入口（Thread_* / Method_*，与 qmu.h 中 SC_THREAD/SC_METHOD 注册顺序一致）\n"
    "// =============================================================================\n\n"
)

FOOTER = """// =============================================================================
// 附录 Q：QMU.cpp 过程索引（与文件头 1)—8) 总览对应）
// =============================================================================
// Q00 vpe_db_transport — 门铃 TLM 写口。
// Q01 Thread_doorbell_parser — 门铃解析。
// Q02 Method_crs_generation — slot_16 CRS。
// Q03 Thread_bps_credit_table — 授权回收。
// Q04 Method_queue_management — slot_4 调度出队。
// Q09 Method_flow_calibration — EP4 反馈。
// Q11 Method_chan_management — 通道流控。
// Q16 Method_initialize_ram — 复位。
// Q34 结束。

"""

PROCESS_ORDER = [
    "Thread_doorbell_parser",
    "Thread_bps_credit_table",
    "Method_initialize_ram",
    "Method_crs_generation",
    "Method_queue_management",
    "Method_flow_calibration",
    "Method_chan_management",
]


def extract_function(content: str, func_name: str, max_lines: int = 600) -> str:
    sig = f"void QMU::{func_name}()"
    positions = [m.start() for m in re.finditer(re.escape(sig), content)]
    if not positions:
        raise RuntimeError(f"missing {func_name}")
    for pos in reversed(positions):
        brace = content.find("{", pos)
        if brace < 0:
            continue
        depth = 0
        j = brace
        while j < len(content):
            if content[j] == "{":
                depth += 1
            elif content[j] == "}":
                depth -= 1
                if depth == 0:
                    j += 1
                    break
            j += 1
        while j < len(content) and content[j] in "\r\n":
            j += 1
        doc = content.rfind("/*", max(0, pos - 800), pos)
        start = content.rfind("\n", 0, doc) + 1 if doc >= 0 and pos - doc < 600 else pos
        if content[start:pos].strip().startswith("// -----"):
            line = content.rfind("\n", 0, start - 1)
            start = line + 1 if line >= 0 else start
        chunk = content[start:j].strip()
        if chunk.count("\n") <= max_lines:
            return chunk
    raise RuntimeError(f"{func_name}: no bounded match (<={max_lines} lines)")


def strip_sc_functions(content: str) -> str:
    while True:
        m = re.search(r"void QMU::(?:Thread_|Method_)\w+\(\)", content)
        if not m:
            break
        start = m.start()
        search_from = max(0, start - 1200)
        doc = content.rfind("/*", search_from, start)
        if doc >= 0 and start - doc < 800:
            line = content.rfind("\n", 0, doc)
            start = line + 1 if line >= 0 else doc
        else:
            line = content.rfind("\n", 0, start)
            start = line + 1 if line >= 0 else start
        if content[start:].lstrip().startswith("// -----"):
            line = content.rfind("\n", 0, start - 1)
            start = line + 1 if line >= 0 else start
        brace = content.find("{", m.end())
        depth = 0
        j = brace
        while j < len(content):
            if content[j] == "{":
                depth += 1
            elif content[j] == "}":
                depth -= 1
                if depth == 0:
                    j += 1
                    break
            j += 1
        while j < len(content) and content[j] in "\r\n":
            j += 1
        content = content[:start] + content[j:]
    for marker in (
        "// ----- SC_METHOD 进程实现：Method_initialize_ram（复位；其余 Method_* 见文件后部）-----\n\n",
        "// ----- SC_THREAD 进程实现（与 qmu.h 注册顺序一致）-----\n\n",
        "// ----- SC_METHOD 进程实现（slot/clk 敏感，与 qmu.h 注册顺序一致）-----\n\n",
        SC_HEADER,
    ):
        content = content.replace(marker, "")
    return content


def pick_clean_segment(raw: str) -> str:
    markers = [m.start() for m in re.finditer(r"constexpr unsigned int kHostDbFifoDepth", raw)]
    if len(markers) < 3:
        raise RuntimeError("too few duplicate markers")
    candidates: list[tuple[int, int, int, str]] = []
    for i in range(1, len(markers) - 1):
        s = raw.rfind("/*", 0, markers[i])
        e = markers[i + 1]
        seg = raw[s:e]
        n_sc = len(re.findall(r"void QMU::(?:Thread_|Method_)", seg))
        n_lines = seg.count("\n")
        candidates.append((i, n_lines, n_sc, seg))
    for i, n_lines, n_sc, seg in candidates:
        if 1500 <= n_lines <= 2100 and 6 <= n_sc <= 10:
            return seg
    # 回退：取行数最大的完整副本（通常为第二段）
    _i, _lines, _sc, seg = max(candidates, key=lambda x: x[1])
    return seg


def main() -> None:
    raw = QMU_CPP.read_text(encoding="utf-8")
    segment = pick_clean_segment(raw)
    body = strip_sc_functions(segment)
    dup = body.find("* QMU 流程总览", body.find("* QMU 流程总览") + 1)
    if dup > 0:
        cut = body.rfind("/*", 0, dup)
        if cut > 0:
            body = body[:cut].rstrip() + "\n"
    sc_chunks = []
    for name in PROCESS_ORDER:
        try:
            sc_chunks.append(extract_function(segment, name))
        except RuntimeError:
            sc_chunks.append(extract_function(raw, name))
    out = (
        INCLUDES
        + body.strip()
        + "\n\n"
        + SC_HEADER
        + "\n\n".join(sc_chunks)
        + "\n\n"
        + FOOTER
    )
    QMU_CPP.write_text(out, encoding="utf-8")
    n_sc = len(re.findall(r"void QMU::(?:Thread_|Method_)", out))
    print(f"Recovered {QMU_CPP}: {len(out.splitlines())} lines, sc={n_sc}")


if __name__ == "__main__":
    main()
