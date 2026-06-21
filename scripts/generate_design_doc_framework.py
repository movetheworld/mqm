#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成 MQM SystemC 工程设计说明书（与飞书 §2.4 及 mqm_project_test 源码对齐）。"""

from __future__ import annotations

from datetime import date
from pathlib import Path

from docx import Document
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml.ns import qn
from docx.shared import Cm, Pt

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
OUT_DOCX = DOCS / "MQM_SystemC_设计说明书.docx"
OUT_DOCX_FALLBACK = DOCS / "MQM_SystemC_设计说明书_框架.docx"

PLACEHOLDER = "（待补充）"


def set_doc_styles(doc: Document) -> None:
    normal = doc.styles["Normal"]
    normal.font.name = "宋体"
    normal.font.size = Pt(10.5)
    normal._element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")
    for lvl in range(1, 4):
        name = f"Heading {lvl}"
        if name in doc.styles:
            h = doc.styles[name]
            h.font.name = "黑体"
            h._element.rPr.rFonts.set(qn("w:eastAsia"), "黑体")


def add_para(doc: Document, text: str = PLACEHOLDER) -> None:
    doc.add_paragraph(text)


def add_heading(doc: Document, text: str, level: int = 1) -> None:
    doc.add_heading(text, level=level)


def add_empty_table(doc: Document, headers: list[str], rows: int = 1) -> None:
    tbl = doc.add_table(rows=rows + 1, cols=len(headers))
    tbl.style = "Table Grid"
    for i, h in enumerate(headers):
        tbl.rows[0].cells[i].text = h
    for r in range(1, rows + 1):
        for c in range(len(headers)):
            tbl.rows[r].cells[c].text = PLACEHOLDER
    doc.add_paragraph()


def add_title_page(doc: Document) -> None:
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = p.add_run("MQM SystemC 仿真工程\n设计说明书")
    run.bold = True
    run.font.size = Pt(22)
    run.font.name = "黑体"
    run._element.rPr.rFonts.set(qn("w:eastAsia"), "黑体")

    doc.add_paragraph()
    meta = doc.add_paragraph()
    meta.alignment = WD_ALIGN_PARAGRAPH.CENTER
    meta.add_run(
        f"文档编号：{PLACEHOLDER}\n"
        f"版本：1.0\n"
        f"编制：{PLACEHOLDER}\n"
        f"审核：{PLACEHOLDER}\n"
        f"批准：{PLACEHOLDER}\n"
        f"日期：{date.today().isoformat()}\n"
        f"工程路径：mqm_project_test"
    )
    doc.add_page_break()


def add_bullets(doc: Document, items: list[str]) -> None:
    for item in items:
        doc.add_paragraph(item, style="List Bullet")


def add_table(doc: Document, headers: list[str], rows: list[list[str]]) -> None:
    tbl = doc.add_table(rows=len(rows) + 1, cols=len(headers))
    tbl.style = "Table Grid"
    for i, h in enumerate(headers):
        tbl.rows[0].cells[i].text = h
    for r, row in enumerate(rows):
        for c, cell in enumerate(row):
            tbl.rows[r + 1].cells[c].text = cell
    doc.add_paragraph()


def add_revision_table(doc: Document) -> None:
    add_heading(doc, "文档修订记录", 1)
    add_table(
        doc,
        ["版本", "日期", "作者", "修订说明"],
        [
            [
                "1.1",
                date.today().isoformat(),
                PLACEHOLDER,
                "各设计章节补充流程图（docs/diagrams/fig01～fig09），嵌入 Word",
            ],
            [
                "1.0",
                date.today().isoformat(),
                PLACEHOLDER,
                "全文补充第 4～14 章及附录；与飞书 §2.4 和当前源码自洽，可据此实现/核对代码",
            ],
            [
                "0.2",
                date.today().isoformat(),
                PLACEHOLDER,
                "删除原第 4 章「系统概述」，后续章节顺延重编号",
            ],
            [
                "0.1",
                date.today().isoformat(),
                PLACEHOLDER,
                "完善第 1～3 章（范围、引用、术语），与 mqm_project_test 工程一致",
            ],
            [PLACEHOLDER, PLACEHOLDER, PLACEHOLDER, PLACEHOLDER],
        ],
    )
    doc.add_page_break()


def add_chapter_1(doc: Document) -> None:
    add_heading(doc, "1  范围", 1)

    add_heading(doc, "1.1  文档目的", 2)
    add_para(
        doc,
        "本文档说明 mqm_project_test 仓库内 MQM（Message Queue Manager）的 "
        "SystemC/C++ 仿真工程设计。内容以本工程已实现的源码为准，描述顶层 "
        "MQM、QMU、BPS_CRDT_SHAP、PPS_CRDT_SHAP、mqm_sched_ram 等模块的职责划分、"
        "接口与配套测试入口。"
        "正文与 mqm_project_test 已实现源码及飞书《Cronus MQM特性微架构文档 V1.0》"
        "§2.4 功能描述对齐，供据此实现、核对代码与仿真联调。"
    )

    add_heading(doc, "1.2  适用范围", 2)
    add_para(doc, "本文档适用于下列范围：")
    add_bullets(
        doc,
        [
            "本仓库路径 mqm_project_test 下的 SystemC 仿真工程（Makefile 工程名 ai_wqm）。",
            "已实现的 SC_MODULE：MQM（inc/mqm_top.h）、QMU、BPS_CRDT_SHAP、"
            "PPS_CRDT_SHAP，以及 C 语言调度 RAM 后端 mqm_sched_ram（src/mqm_sched_ram.cpp）。",
            "寄存器与间接 RAM 访问模型：全局变量 mqm_reg（inc/mqm_regs.h，"
            "src/mqm_reg_storage.cpp）及 mqm_top 的 apb_socket TLM 入口。",
            "构建与测试：make 目标 mqm_sim、test_mqm、test_mqm_business（见 Makefile）；"
            "标准回归入口 build.sh（构建并运行 test_mqm）。",
            "语言与库：C++14（Makefile -std=c++14）、SystemC 2.3.2（SYSTEMC_HOME 缺省路径见 Makefile）。",
        ],
    )

    add_heading(doc, "1.3  读者对象", 2)
    add_bullets(
        doc,
        [
            "维护本仿真工程的软件开发人员（阅读 inc/、src/ 下模块实现）。",
            "编写或扩展 SystemC 测试的人员（src/test_mqm_functionality.cpp、"
            "src/test_mqm_business.cpp、src/sc_main.cpp）。",
            "需要对照功能清单与代码实现进行核对的人员（可结合仓库根目录 mqm.md）。",
        ],
    )

    add_heading(doc, "1.4  不在本文范围内", 2)
    add_para(doc, "下列内容不在本文档描述范围内，或在本工程中尚未实现/仅为占位：")
    add_bullets(
        doc,
        [
            "RTL/综合实现及硬件物理设计。",
            "readme.txt 记载：recycle 功能未实现。",
            "MQM_CFGMT：inc/mqm_top.h 中声明为占位桩，mqm_top 构造时未例化 "
            "cfgmt_module（// TODO: Initialize cfgmt module when implemented）。",
            "int_socket：mqm_top.h 注释为中断线占位。",
            "src/sc_main.cpp 说明：DummySource/DummySink 为最小仿真台；"
            "完整回归应使用 test_mqm（-DTEST_MODE），而非 sc_main 短仿真。",
            "飞书 wiki 原文不在仓库内；本说明书以工程源码为准并与飞书 §2.4 对齐"
            "（对照表见附录 B），逐字规格核对需登录飞书或导出副本。",
        ],
    )


def add_chapter_2(doc: Document) -> None:
    add_heading(doc, "2  引用文档与源代码", 1)

    add_para(
        doc,
        "下表列出与本设计说明书直接相关的仓库内文档与构建资产。"
        "路径均相对于工程根目录 mqm_project_test。"
    )
    add_table(
        doc,
        ["文档/资产", "版本/路径", "说明"],
        [
            [
                "本设计说明书",
                "docs/MQM_SystemC_设计说明书.docx",
                "由 scripts/generate_design_doc_framework.py 生成（含流程图）",
            ],
            [
                "Cronus MQM 微架构规格",
                "飞书 wiki",
                "Cronus MQM特性微架构文档 V1.0；§2.4 QMU/BPS/PPS（附录 B 章节对照）",
            ],
            [
                "功能验证清单",
                "mqm.md",
                "Cronus MQM 代码功能验证清单（SCH/SHAP/QUEUE/CRDT 等条目）",
            ],
            ["工程备注", "readme.txt", "记录 recycle 未实现"],
            ["构建脚本", "Makefile", "mqm_sim / test_mqm / test_mqm_business 等目标"],
            ["回归入口", "build.sh", "make test && ./test_mqm"],
            ["业务 GTest 入口", "build_business.sh", "make test_business && ./test_mqm_business"],
            [
                "文档生成",
                "scripts/gen_design_doc_framework.sh",
                "WSL 下生成/更新本 Word 文档",
            ],
        ],
    )

    add_heading(doc, "2.1  规格与需求文档", 2)
    add_bullets(
        doc,
        [
            "Cronus MQM特性微架构文档 V1.0（飞书）：术语、§2.1 Overview、"
            "§2.4 功能描述（QMU / BPS_CRDT_SHAP / PPS_CRDT_SHAP）、Register、Interface；"
            "本说明书附录 B 给出章节对照表。",
            "mqm.md：工程内功能验证清单，按 SCH/SHAP/QUEUE/CRDT 等列出验证项；"
            "第 13.3 节功能追溯与此文件对照。",
            "各模块头文件与源文件顶部的块注释（如 inc/qmu.h、src/qmu.cpp 流程总览，"
            "inc/mqm_sched_ram.h 接口说明）作为实现侧说明，与 mqm_regs.h 寄存器注释一并使用。",
            "inc/mqm_regs.h 说明寄存器块布局与 MQM_*_OFS 偏移“与 RTL/APB 视图一致”；"
            "具体 RTL 文档不在本仓库内。",
        ],
    )

    add_heading(doc, "2.2  工程源代码索引", 2)
    add_para(doc, "仿真核心源码（inc/ 与 src/ 一一对应）：")
    add_table(
        doc,
        ["头文件", "源文件", "说明（摘自各文件头注释）"],
        [
            [
                "inc/mqm_top.h",
                "src/mqm_top.cpp",
                "仿真顶层：子模块例化、TLM Socket、时序控制器 slot_4/8/16/32、APB 配置入口",
            ],
            [
                "inc/qmu.h",
                "src/qmu.cpp",
                "QMU：门铃解析、二级链表、CRS、BPS/PPS 额度表、调度与流量校准",
            ],
            [
                "inc/bps_crdt_shap.h",
                "src/bps_crdt_shap.cpp",
                "BPS_CRDT_SHAP：字节速率整形 + CRDT 授权",
            ],
            [
                "inc/pps_crdt_shap.h",
                "src/pps_crdt_shap.cpp",
                "PPS_CRDT_SHAP：包速率整形 + PPS_CRDT 按需授权",
            ],
            ["inc/mqm_sched_ram.h", "src/mqm_sched_ram.cpp", "调度/整形间接 RAM 的 C 数组后端"],
            ["inc/mqm_regs.h", "src/mqm_reg_storage.cpp", "mqm_reg 寄存器块存储"],
            ["inc/wqm.h", "—", "MAX_VMGS/VMS/VFS/LEAFS、NUM_CHANNELS、时序与 QID 常量"],
            [
                "inc/list_q.h",
                "—",
                "QueueData 与二级链表 QLinkList（QID 维）",
            ],
            [
                "inc/list_leaf.h",
                "—",
                "LeafData 与一级链表 HwLeafLinkedList（CMDQ 组 0，通道 1..16）",
            ],
            ["inc/mqm_shap_detail.h", "—", "BPS/PPS 合流、CRS FIFO、WFQ 等共享实现细节"],
            ["inc/mqm_shap_sim_constants.h", "—", "仿真用整形常量（BPS/PPS 侧引用）"],
        ],
    )
    add_para(doc, "测试与最小仿真台：")
    add_table(
        doc,
        ["文件", "说明"],
        [
            ["src/sc_main.cpp", "最小可运行仿真台 mqm_sim；短仿真验证 elaboration"],
            [
                "src/test_mqm_functionality.cpp",
                "SystemC 回归（-DTEST_MODE），build.sh 默认运行",
            ],
            [
                "src/test_mqm_business.cpp",
                "GTest 业务流程套件 test_mqm_business（-DMQM_TEST_HOOKS）",
            ],
            ["inc/test/mqm_test_harness.h", "GTest 共享测试台（APB、DummySource/Sink）"],
            ["inc/test/mqm_e2e_flow.h", "端到端业务流程驱动辅助"],
        ],
    )
    add_para(
        doc,
        "scripts_back/ 目录含历史文档生成与脚本备份（如 generate_design_doc.py）；"
        "当前文档生成以 scripts/ 下脚本为准。"
    )


def add_chapter_3(doc: Document) -> None:
    add_heading(doc, "3  术语、缩略语与符号", 1)
    add_para(
        doc,
        "下列术语摘自本工程头文件/源文件中的命名与注释；"
        "英文列给出代码中常见缩写或枚举名。"
    )
    add_table(
        doc,
        ["术语/缩略语", "英文/符号", "含义（工程内定义）"],
        [
            [
                "MQM",
                "MQM",
                "仿真顶层 SC_MODULE（inc/mqm_top.h）；例化 QMU、BPS、PPS 并产生 slot 信号",
            ],
            [
                "QMU",
                "Queue Management Unit",
                "队列管理单元（inc/qmu.h）：门铃 AFIFO、CRS、盈余表、一/二级链表与出队",
            ],
            [
                "BPS",
                "BPS_CRDT_SHAP",
                "字节速率整形与 CRDT 授权模块（inc/bps_crdt_shap.h）",
            ],
            [
                "PPS",
                "PPS_CRDT_SHAP",
                "包速率整形与 PPS CRDT 授权模块（inc/pps_crdt_shap.h）",
            ],
            [
                "CRS",
                "Credit Reservation Status",
                "CRC_SPACE::CrsStatus 枚举：CRS_ON / CRS_OFF（inc/list_q.h）；"
                "QMU 判定后写入 QueueData.crs，送 BPS/PPS",
            ],
            [
                "Doorbell / DB",
                "DoorbellPayload",
                "Host 门铃载荷（inc/qmu.h）；经 vpe_db_transport 写入 host_db_afifo",
            ],
            [
                "QueueData",
                "QueueData",
                "QMU 与 BPS/PPS 之间传递的门铃/整形载荷（inc/list_q.h）",
            ],
            [
                "Leaf",
                "leaf_id",
                "调度叶子节点；wqm.h MAX_LEAFS=8192；门铃 leaf 由 func_id+up 或 ctrlq_leaf_id 解析",
            ],
            [
                "VMG / VM / VF",
                "vmg_id / vm_id / vf_id",
                "四级调度树层级；wqm.h：MAX_VMGS=4，MAX_VMS=MAX_VFS=1024",
            ],
            [
                "Channel",
                "chan_id / NUM_CHANNELS",
                "业务通道；wqm.h NUM_CHANNELS=16；leaf_chan_map 映射 leaf→4bit chan",
            ],
            [
                "CMDQ",
                "ctrlq",
                "DoorbellPayload.ctrlq；list_leaf.h：CMDQ 占用一级链表 group 0",
            ],
            [
                "AFIFO",
                "host_db_afifo 等",
                "仿真用环形缓冲（如 host_db_afifo[512]、ep4_fb_afifo[512]）",
            ],
            [
                "slot_N",
                "slot_4 / slot_8 / slot_16 / slot_32",
                "mqm_top 时序控制器输出；wqm.h TC_CYCLE_LENGTH=32",
            ],
            [
                "sched_ram",
                "mqm_sched_ram_*",
                "间接 RAM 后端（inc/mqm_sched_ram.h）；RAM ID 见 MQM_SCHED_RAM_* 宏",
            ],
            [
                "APB / TLM",
                "apb_socket 等",
                "MQM 配置入口与测试台门铃/反馈 TLM socket（inc/mqm_top.h）",
            ],
            [
                "CE / C 桶 / E 桶",
                "CIR / EIR",
                "mqm_regs.h 注释：C/E 桶；BPS CE RAM 48bit 字含 rate/burst/shap_en",
            ],
            [
                "WFQ",
                "WFQ",
                "bps_crdt_shap 内 vm/vf/leaf 权重与 deque 预算（inc/bps_crdt_shap.h 注释）",
            ],
            [
                "EP4 反馈",
                "FeedbackPayload",
                "包长反馈（inc/qmu.h）；ep4_fb_socket → ep4_fb_afifo → flow_calibration",
            ],
            [
                "EPEG BD 反馈",
                "BdFeedbackPayload",
                "BD 入队/出队反馈（inc/qmu.h）；epeg_bd_fb_socket",
            ],
            [
                "mqm_reg",
                "mqm_block_regs_t",
                "全局寄存器镜像（inc/mqm_regs.h）；APB 读写与间接命令字段",
            ],
            [
                "SCHEDULING_RATE",
                "4",
                "wqm.h：入队汇报限速，4 拍最多 1 次 process_doorbell_internal",
            ],
        ],
    )


def build_framework() -> Document:
    from design_doc_content import (
        add_appendices,
        add_chapter_10,
        add_chapter_11,
        add_chapter_12,
        add_chapter_13,
        add_chapter_14,
        add_chapter_4,
        add_chapter_5,
        add_chapter_6,
        add_chapter_7,
        add_chapter_8,
        add_chapter_9,
        set_diagrams,
    )
    from design_doc_diagrams import generate_diagrams

    print("Generating flow diagrams...")
    diagrams = generate_diagrams()
    set_diagrams(diagrams)

    doc = Document()
    set_doc_styles(doc)
    add_title_page(doc)
    add_revision_table(doc)

    add_chapter_1(doc)
    add_chapter_2(doc)
    add_chapter_3(doc)
    add_chapter_4(doc)
    add_chapter_5(doc)
    add_chapter_6(doc)
    add_chapter_7(doc)
    add_chapter_8(doc)
    add_chapter_9(doc)
    add_chapter_10(doc)
    add_chapter_11(doc)
    add_chapter_12(doc)
    add_chapter_13(doc)
    add_chapter_14(doc)
    add_appendices(doc)

    return doc


def main() -> None:
    DOCS.mkdir(parents=True, exist_ok=True)
    doc = build_framework()
    targets = [OUT_DOCX, OUT_DOCX_FALLBACK]
    for path in targets:
        try:
            doc.save(path)
            print(f"Wrote: {path}")
            return
        except PermissionError:
            print(f"Target locked: {path}")
    alt = OUT_DOCX.with_name(OUT_DOCX.stem + "_new.docx")
    doc.save(alt)
    print(f"Wrote: {alt}")


if __name__ == "__main__":
    main()
