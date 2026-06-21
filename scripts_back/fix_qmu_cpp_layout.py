#!/usr/bin/env python3
"""修复 qmu.cpp：去重 SC 进程实现，保留一份并按 Thread/Method 集中排布。"""
from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
QMU_CPP = ROOT / "src" / "qmu.cpp"

FOOTER = """// =============================================================================
// 附录 Q：QMU.cpp 过程索引（与文件头 1)—8) 总览对应，// 行便于统计）
// =============================================================================
// Q00 vpe_db_transport — 门铃 TLM 写口，入 host_db_afifo。
// Q01 Thread_doorbell_parser — 解析门铃、计数、入 credit_generator。
// Q02 Method_crs_generation — slot_16：bps/pps crs 与分端口 nb_write。
// Q03 Thread_bps_credit_table — 读 BPS/PPS credit fifo，双一致才提交门铃。
// Q04 Method_queue_management — slot_4：schedule_level1 + schedule_level2。
// Q05 schedule_level1 — CMDQ 与 16 通道调度。
// Q06 schedule_level2 — 出队到 VPE，BD/额度预扣。
// Q07 add_to_vf_list / add_to_queue_list — 一二级链表。
// Q08 process_doorbell_internal — 授权应用与链表更新提交。
// Q09 Method_flow_calibration — EP4 反馈路径。
// Q10 handle_bd_feedback / update_bd_resources — BD 反馈与通道 BD。
// Q11 Method_chan_management — 通道流控与阈值刷新。
// Q12 update_credit_balance — 出队后 bps/pps 盈余修正。
// Q13 apply_bps_credit_to_surplus_table / apply_pps_credit_surplus — 整形回灌。
// Q14 pps_crs_for_leaf — PPS CRS 迟滞比较 pps_surplus 与寄存器阈值。
// Q15 sync_from_sched_tree_ram — 树 RAM 变更后刷新 vf/vm/vmg 映射。
// Q16 Method_initialize_ram — 复位链表与 FIFO 指针。
// Q17 local_to_global_qid — qtype 窗口与 RNIC 模式相关。
// Q18 handle_pkt_feedback — EP4 反馈解析入口。
// Q19 update_flow_control — chan_bd_usage 与阈值比较。
// Q20 refresh_qmu_fifo_status — afifo_empty/full 维护。
// Q21 update_ep4_afifo — 写 EP4 反馈 FIFO。
// Q22 sync_chan_bd_threshold_from_regs — 寄存器到通道阈值影子。
// Q23 调试：门铃丢失先查 host_db_afifo 满与 db_valid。
// Q24 调试：CRS 常 ON 查 crs_force_normal 与 crdt_en/pps_shap_sys。
// Q25 调试：整形不回灌查 Thread_bps_credit_table 是否阻塞在单口 fifo。
// Q26 规格：bps_crbal_table_ram 位宽与 QueueData.bps_surplus 对齐。
// Q27 规格：leaf_pkt_cnt_ram 与 CRS backlog 路径阈值共同作用。
// Q28 不变量：lvl1_to_lvl2 与 schedule 两级握手需无死锁。
// Q29 性能：schedule_level2 为热点，含多队列 RAM 访问。
// Q30 扩展：新增 qtype 时更新 local_to_global_qid 与 pkt_cnt_ram 选择。
// Q31 风险：双 fifo 读顺序与 BPS/PPS 时序强相关，勿随意调换。
// Q32 测试：test_mqm 覆盖间接树写与门铃计数。
// Q33 维护：变更 RAM 布局时同步 list_leaf/list_q 与本文索引。
// Q34 结束：QMU.cpp 注释附录完结。

"""

SC_HEADER = (
    "// =============================================================================\n"
    "// SC 进程入口（Thread_* / Method_*，与 qmu.h 中 SC_THREAD/SC_METHOD 注册顺序一致）\n"
    "// =============================================================================\n\n"
)

PROCESS_ORDER = [
    "Thread_doorbell_parser",
    "Thread_bps_credit_table",
    "Method_initialize_ram",
    "Method_crs_generation",
    "Method_queue_management",
    "Method_flow_calibration",
    "Method_chan_management",
]


def extract_function(content: str, func_name: str) -> str:
    pattern = (
        rf"((?://[^\n]*\n|/\*[\s\S]*?\*/\s*)*)"
        rf"void QMU::{re.escape(func_name)}\(\)"
    )
    matches = list(re.finditer(pattern, content))
    if not matches:
        raise RuntimeError(f"missing {func_name}")
    m = matches[-1]
    start = m.start(1)
    line_start = content.rfind("\n", 0, start) + 1
    if content[line_start:start].strip().startswith("// -----"):
        start = line_start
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
    return content[start:j].strip()


def remove_sc_process_functions(content: str) -> str:
    pattern = re.compile(
        r"(?:/\*[\s\S]*?\*/\s*|//[^\n]*\n\s*)*void QMU::(?:Thread_|Method_)\w+\(\)"
    )
    while True:
        m = pattern.search(content)
        if not m:
            break
        start = m.start()
        line_start = content.rfind("\n", 0, start) + 1
        pre = content[line_start:start]
        if pre.strip().startswith("// -----"):
            start = line_start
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
    # 误插入在文件头的 SC 标题（保留流程总览前的 includes）
    bad = (
        "// =============================================================================\n"
        "// SC 进程入口（Thread_* / Method_*，与 qmu.h 中 SC_THREAD/SC_METHOD 注册顺序一致）\n"
        "// =============================================================================\n\n"
    )
    if content.startswith("#include"):
        idx = content.find(bad)
        if 0 < idx < 500:
            content = content[:idx] + content[idx + len(bad) :]
    return content


def main() -> None:
    raw = QMU_CPP.read_text(encoding="utf-8")
    chunks = [extract_function(raw, name) for name in PROCESS_ORDER]
    body = remove_sc_process_functions(raw)
    body = body.rstrip() + "\n\n" + SC_HEADER + "\n\n".join(chunks) + "\n\n" + FOOTER
    QMU_CPP.write_text(body, encoding="utf-8")
    print(f"Fixed {QMU_CPP} ({len(body.splitlines())} lines)")


if __name__ == "__main__":
    main()
