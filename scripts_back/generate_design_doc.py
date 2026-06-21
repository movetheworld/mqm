#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""生成 MQM SystemC 仿真工程 Word 设计说明书。"""

from __future__ import annotations

import os
from dataclasses import dataclass
from datetime import date
from pathlib import Path
from typing import Literal

try:
    import matplotlib.pyplot as plt
    import matplotlib.patches as mpatches
    from matplotlib import font_manager as fm
    from matplotlib.font_manager import FontProperties

    HAS_MPL = True
except ImportError:
    HAS_MPL = False
    fm = None  # type: ignore[assignment]
    FontProperties = None  # type: ignore[assignment,misc]

_CJK_FONT: "FontProperties | None" = None

from docx import Document
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
DIAG = DOCS / "diagrams"
OUT_DOCX = DOCS / "MQM_SystemC_系统设计说明书.docx"
FONTS_DIR = DOCS / "fonts"

# 按优先级尝试的字体族名（Linux/WSL 常见 Noto、文泉驿；Windows 雅黑/黑体）
_CJK_FAMILY_CANDIDATES = [
    "Microsoft YaHei",
    "SimHei",
    "Noto Sans CJK SC",
    "Noto Sans SC",
    "Source Han Sans SC",
    "WenQuanYi Micro Hei",
    "WenQuanYi Zen Hei",
    "PingFang SC",
    "Arial Unicode MS",
]

# 显式字体文件路径（WSL 可挂载 Windows 字体目录）
_CJK_FILE_CANDIDATES = [
    FONTS_DIR / "NotoSansSC-Regular.otf",
    FONTS_DIR / "NotoSansSC-Regular.ttf",
    Path("/mnt/c/Windows/Fonts/msyh.ttc"),
    Path("/mnt/c/Windows/Fonts/msyhbd.ttc"),
    Path("/mnt/c/Windows/Fonts/simhei.ttf"),
    Path("/mnt/c/Windows/Fonts/simsun.ttc"),
    Path("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"),
    Path("/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc"),
    Path("/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"),
    Path("/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc"),
]


def _register_font_file(path: Path) -> FontProperties | None:
    if not path.is_file() or not HAS_MPL:
        return None
    try:
        fm.fontManager.addfont(str(path))
        prop = FontProperties(fname=str(path))
        print(f"  CJK font: {path}")
        return prop
    except Exception:
        return None


def _resolve_cjk_font_from_family() -> FontProperties | None:
    for family in _CJK_FAMILY_CANDIDATES:
        try:
            prop = FontProperties(family=family)
            path = fm.findfont(prop, fallback_to_default=False)
        except Exception:
            continue
        if not path or "dejavu" in path.lower():
            continue
        print(f"  CJK font: {path} (family={family})")
        return FontProperties(fname=path)
    return None


def configure_matplotlib_cjk() -> FontProperties | None:
    """解析并注册可显示中文的字体，避免图中出现方框/乱码。"""
    global _CJK_FONT
    if not HAS_MPL:
        return None
    if _CJK_FONT is not None:
        return _CJK_FONT

    for path in _CJK_FILE_CANDIDATES:
        prop = _register_font_file(path)
        if prop is not None:
            _CJK_FONT = prop
            break

    if _CJK_FONT is None:
        _CJK_FONT = _resolve_cjk_font_from_family()

    if _CJK_FONT is None:
        print(
            "WARNING: No CJK font found; diagram Chinese may show as boxes.\n"
            "  Fix: copy msyh.ttc to docs/fonts/ or run: bash scripts/fetch_cjk_font.sh\n"
            "       or: sudo apt install fonts-noto-cjk fonts-wqy-microhei"
        )
        return None

    name = _CJK_FONT.get_name()
    plt.rcParams["font.family"] = name
    plt.rcParams["font.sans-serif"] = [name] + [
        f for f in _CJK_FAMILY_CANDIDATES if f != name
    ]
    plt.rcParams["axes.unicode_minus"] = False
    return _CJK_FONT


def set_doc_styles(doc: Document) -> None:
    doc.styles["Normal"].font.name = "宋体"
    doc.styles["Normal"]._element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")
    doc.styles["Normal"].font.size = Pt(10.5)


def add_title_page(doc: Document) -> None:
    t = doc.add_paragraph()
    t.alignment = WD_ALIGN_PARAGRAPH.CENTER
    r = t.add_run("Cronus MQM\nSystemC 仿真工程设计说明书")
    r.bold = True
    r.font.size = Pt(22)
    r.font.name = "黑体"
    r._element.rPr.rFonts.set(qn("w:eastAsia"), "黑体")

    sub = doc.add_paragraph()
    sub.alignment = WD_ALIGN_PARAGRAPH.CENTER
    sub.add_run(f"\n版本：V1.0\n日期：{date.today().isoformat()}\n工程路径：mqm_project_test").font.size = Pt(12)
    doc.add_page_break()


def add_revision_table(doc: Document) -> None:
    doc.add_heading("文档修订记录", level=1)
    table = doc.add_table(rows=3, cols=4)
    table.style = "Table Grid"
    hdr = ["版本", "日期", "作者", "说明"]
    for i, h in enumerate(hdr):
        table.rows[0].cells[i].text = h
    table.rows[1].cells[0].text = "V1.0"
    table.rows[1].cells[1].text = date.today().isoformat()
    table.rows[1].cells[2].text = "自动生成"
    table.rows[1].cells[3].text = "基于全工程源码与 mqm.md 功能清单整理"
    table.rows[2].cells[0].text = "—"
    doc.add_paragraph()


def add_heading(doc: Document, text: str, level: int = 1) -> None:
    doc.add_heading(text, level=level)


def add_para(doc: Document, text: str) -> None:
    doc.add_paragraph(text)


def add_bullets(doc: Document, items: list[str]) -> None:
    for it in items:
        doc.add_paragraph(it, style="List Bullet")


def add_table(doc: Document, headers: list[str], rows: list[list[str]]) -> None:
    t = doc.add_table(rows=1 + len(rows), cols=len(headers))
    t.style = "Table Grid"
    for j, h in enumerate(headers):
        t.rows[0].cells[j].text = h
    for i, row in enumerate(rows):
        for j, cell in enumerate(row):
            t.rows[i + 1].cells[j].text = cell
    doc.add_paragraph()


def add_flow_text(doc: Document, title: str, lines: list[str]) -> None:
    add_para(doc, title)
    for line in lines:
        p = doc.add_paragraph(line)
        p.style = "No Spacing"
        for r in p.runs:
            r.font.name = "Consolas"
            r._element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")
            r.font.size = Pt(9)


Side = Literal["left", "right", "top", "bottom"]
ARROW_COLOR = "#37474F"
ARROW_LW = 1.8


@dataclass
class DiagramBox:
    id: str
    label: str
    x: float
    y: float
    w: float
    h: float
    color: str


@dataclass
class DiagramLink:
    src: str
    dst: str
    src_side: Side | None = None
    dst_side: Side | None = None
    via: list[tuple[float, float]] | None = None


def _box_center(b: DiagramBox) -> tuple[float, float]:
    return (b.x + b.w / 2, b.y + b.h / 2)


def _edge_point(b: DiagramBox, side: Side) -> tuple[float, float]:
    cx, cy = _box_center(b)
    if side == "left":
        return (b.x, cy)
    if side == "right":
        return (b.x + b.w, cy)
    if side == "top":
        return (cx, b.y + b.h)
    return (cx, b.y)


def _pick_sides(
    src: DiagramBox,
    dst: DiagramBox,
    src_side: Side | None,
    dst_side: Side | None,
) -> tuple[Side, Side]:
    if src_side and dst_side:
        return src_side, dst_side
    scx, scy = _box_center(src)
    dcx, dcy = _box_center(dst)
    dx, dy = dcx - scx, dcy - scy
    if src_side:
        opp = {"left": "right", "right": "left", "top": "bottom", "bottom": "top"}
        return src_side, dst_side or opp[src_side]
    if dst_side:
        opp = {"left": "right", "right": "left", "top": "bottom", "bottom": "top"}
        return opp[dst_side], dst_side
    if abs(dx) >= abs(dy) * 0.85:
        return ("right", "left") if dx > 0 else ("left", "right")
    return ("top", "bottom") if dy > 0 else ("bottom", "top")


def _ortho_vertices(
    p1: tuple[float, float],
    p2: tuple[float, float],
    out_side: Side,
    in_side: Side,
) -> list[tuple[float, float]]:
    x1, y1 = p1
    x2, y2 = p2
    if out_side in ("left", "right") and in_side in ("left", "right"):
        mid_x = (x1 + x2) / 2
        return [(x1, y1), (mid_x, y1), (mid_x, y2), (x2, y2)]
    if out_side in ("top", "bottom") and in_side in ("top", "bottom"):
        mid_y = (y1 + y2) / 2
        return [(x1, y1), (x1, mid_y), (x2, mid_y), (x2, y2)]
    if out_side in ("right", "left") and in_side in ("top", "bottom"):
        return [(x1, y1), (x2, y1), (x2, y2)]
    return [(x1, y1), (x1, y2), (x2, y2)]


def _draw_polyline_arrow(ax, verts: list[tuple[float, float]]) -> None:
    if len(verts) < 2:
        return
    for i in range(len(verts) - 2):
        ax.plot(
            [verts[i][0], verts[i + 1][0]],
            [verts[i][1], verts[i + 1][1]],
            color=ARROW_COLOR,
            lw=ARROW_LW,
            solid_capstyle="round",
            zorder=2,
        )
    ax.annotate(
        "",
        xy=verts[-1],
        xytext=verts[-2],
        arrowprops=dict(
            arrowstyle="-|>",
            color=ARROW_COLOR,
            lw=ARROW_LW,
            shrinkA=0,
            shrinkB=3,
            connectionstyle="arc3,rad=0",
        ),
        zorder=2,
    )


def _draw_link(ax, box_map: dict[str, DiagramBox], link: DiagramLink) -> None:
    src, dst = box_map[link.src], box_map[link.dst]
    out_side, in_side = _pick_sides(src, dst, link.src_side, link.dst_side)
    p1 = _edge_point(src, out_side)
    p2 = _edge_point(dst, in_side)
    if link.via:
        verts = [p1] + link.via + [p2]
    else:
        verts = _ortho_vertices(p1, p2, out_side, in_side)
    _draw_polyline_arrow(ax, verts)


def _draw_vertical_bus(
    ax,
    src: DiagramBox,
    dsts: list[DiagramBox],
    bus_gap: float = 0.22,
) -> None:
    """源框底边 → 水平总线 → 各目标框顶边（正交分叉）。"""
    if not dsts:
        return
    src_bot = _edge_point(src, "bottom")
    tops = [_edge_point(d, "top") for d in dsts]
    bus_y = src_bot[1] - bus_gap
    x_left = min(t[0] for t in tops)
    x_right = max(t[0] for t in tops)
    spine = [(src_bot[0], src_bot[1]), (src_bot[0], bus_y), (x_left, bus_y), (x_right, bus_y)]
    for i in range(len(spine) - 2):
        ax.plot(
            [spine[i][0], spine[i + 1][0]],
            [spine[i][1], spine[i + 1][1]],
            color=ARROW_COLOR,
            lw=ARROW_LW,
            solid_capstyle="round",
            zorder=2,
        )
    for tx, ty in tops:
        _draw_polyline_arrow(ax, [(tx, bus_y), (tx, ty)])


def draw_diagram(
    path: Path,
    title: str,
    boxes: list[DiagramBox],
    links: list[DiagramLink] | None = None,
    bus_links: list[tuple[str, list[str]]] | None = None,
    figsize: tuple[float, float] = (10, 6),
    ylim: tuple[float, float] = (0, 6),
    xlim: tuple[float, float] = (0, 10),
) -> None:
    if not HAS_MPL:
        return
    font = configure_matplotlib_cjk()
    fig, ax = plt.subplots(figsize=figsize)
    ax.set_xlim(*xlim)
    ax.set_ylim(*ylim)
    ax.axis("off")
    ax.set_facecolor("#FAFAFA")
    title_kw: dict = {"fontsize": 14, "pad": 12}
    text_kw: dict = {"fontsize": 9}
    if font is not None:
        title_kw["fontproperties"] = font
        text_kw["fontproperties"] = font
    ax.set_title(title, **title_kw)

    box_map = {b.id: b for b in boxes}
    for b in boxes:
        rect = mpatches.FancyBboxPatch(
            (b.x, b.y),
            b.w,
            b.h,
            boxstyle="round,pad=0.03,rounding_size=0.06",
            linewidth=1.4,
            edgecolor="#455A64",
            facecolor=b.color,
            zorder=3,
        )
        ax.add_patch(rect)
        ax.text(b.x + b.w / 2, b.y + b.h / 2, b.label, ha="center", va="center", **text_kw)

    for link in links or []:
        _draw_link(ax, box_map, link)
    for src_id, dst_ids in bus_links or []:
        _draw_vertical_bus(ax, box_map[src_id], [box_map[i] for i in dst_ids])

    fig.tight_layout()
    path.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(path, dpi=150, bbox_inches="tight", facecolor="white")
    plt.close(fig)


def _b(id: str, label: str, x: float, y: float, w: float, h: float, color: str) -> DiagramBox:
    return DiagramBox(id, label, x, y, w, h, color)


def _l(
    src: str,
    dst: str,
    src_side: Side | None = None,
    dst_side: Side | None = None,
    via: list[tuple[float, float]] | None = None,
) -> DiagramLink:
    return DiagramLink(src, dst, src_side, dst_side, via)


def embed_figure(doc: Document, img_path: Path, caption: str, fallback_lines: list[str] | None = None) -> None:
    if img_path.exists() and img_path.stat().st_size > 100:
        doc.add_picture(str(img_path), width=Cm(15))
        p = doc.add_paragraph(caption)
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        for r in p.runs:
            r.font.size = Pt(9)
            r.italic = True
    elif fallback_lines:
        add_para(doc, caption)
        add_flow_text(doc, "", fallback_lines)


def generate_diagrams() -> dict[str, Path]:
    paths: dict[str, Path] = {}

    p = DIAG / "fig01_system_arch.png"
    draw_diagram(
        p,
        "图1  MQM 仿真顶层架构",
        [
            _b("host", "Host/AP\nTLM Doorbell", 0.4, 4.5, 1.7, 0.85, "#E3F2FD"),
            _b("top", "MQM_TOP\n时序+APB", 2.5, 4.5, 2.1, 0.85, "#FFF9C4"),
            _b("ram", "mqm_sched_ram\n调度RAM", 5.0, 4.5, 1.9, 0.85, "#E1BEE7"),
            _b("qmu", "QMU\n队列管理", 0.4, 2.9, 1.5, 0.8, "#C8E6C9"),
            _b("bps", "BPS_CRDT_SHAP\n字节整形", 2.2, 2.9, 1.9, 0.8, "#FFECB3"),
            _b("pps", "PPS_CRDT_SHAP\n包率整形", 4.4, 2.9, 1.9, 0.8, "#FFECB3"),
            _b("ep4", "EP4 反馈", 0.4, 1.2, 1.3, 0.72, "#FFCDD2"),
            _b("epeg", "EPEG BD反馈", 2.0, 1.2, 1.5, 0.72, "#FFCDD2"),
            _b("vpe", "VPE 出队", 6.2, 1.2, 1.5, 0.72, "#E3F2FD"),
        ],
        links=[
            _l("host", "top"),
            _l("top", "ram"),
            _l("ep4", "qmu"),
            _l("epeg", "bps"),
            _l("qmu", "vpe", "right", "left", via=[(7.6, 3.3), (7.6, 1.56)]),
        ],
        bus_links=[("top", ["qmu", "bps", "pps"])],
        figsize=(10, 5.8),
    )
    paths["system"] = p

    p = DIAG / "fig02_qmu_doorbell.png"
    draw_diagram(
        p,
        "图2  QMU 门铃与入队数据流",
        [
            _b("vpe", "vpe_db_transport", 0.3, 4.3, 1.7, 0.65, "#E3F2FD"),
            _b("afifo", "host_db_afifo", 2.2, 4.3, 1.6, 0.65, "#FFF9C4"),
            _b("parser", "doorbell_parser", 4.0, 4.3, 1.8, 0.65, "#C8E6C9"),
            _b("credit", "credit_generator", 2.2, 3.0, 1.8, 0.65, "#C8E6C9"),
            _b("crs", "crs_generation\nslot_16", 4.2, 3.0, 1.8, 0.65, "#FFECB3"),
            _b("req", "BPS/PPS\nrequest fifo", 6.5, 3.0, 1.5, 0.65, "#FFECB3"),
            _b("btab", "bps_credit_table", 2.2, 1.8, 1.8, 0.65, "#C8E6C9"),
            _b("proc", "process_doorbell\n盈余门控+链表", 4.2, 1.8, 2.0, 0.65, "#C8E6C9"),
            _b("queue", "queue_mgmt\nslot_4 出队", 2.2, 0.4, 2.0, 0.65, "#B2DFDB"),
        ],
        links=[
            _l("vpe", "afifo"),
            _l("afifo", "parser"),
            _l("parser", "credit", "bottom", "top"),
            _l("parser", "crs", "bottom", "top"),
            _l("credit", "crs", "right", "left"),
            _l("crs", "req"),
            _l("credit", "btab", "bottom", "top"),
            _l("crs", "proc", "bottom", "top"),
            _l("btab", "proc", "right", "left"),
            _l("proc", "queue", "bottom", "top"),
        ],
        figsize=(9.5, 5.5),
    )
    paths["qmu"] = p

    p = DIAG / "fig03_flow_calib.png"
    draw_diagram(
        p,
        "图3  流量校准模块（§2.4.1.5）",
        [
            _b("ep4", "EP4 TLM", 0.4, 3.8, 1.4, 0.65, "#FFCDD2"),
            _b("afifo", "ep4_fb_afifo\nCDC", 2.0, 3.8, 1.7, 0.65, "#FFF9C4"),
            _b("fifo", "ep4_fb_fifo", 3.9, 3.8, 1.5, 0.65, "#FFF9C4"),
            _b("calib", "flow_calibration\nslot_4", 5.6, 3.8, 2.0, 0.65, "#C8E6C9"),
            _b("crbal", "bps_crbal_table", 1.5, 2.2, 2.0, 0.65, "#FFECB3"),
            _b("bd", "chan_bd_fc", 5.0, 2.2, 1.8, 0.65, "#FFECB3"),
        ],
        links=[
            _l("ep4", "afifo"),
            _l("afifo", "fifo"),
            _l("fifo", "calib"),
            _l("calib", "crbal", "bottom", "top"),
            _l("calib", "bd", "bottom", "top"),
        ],
        figsize=(9.5, 5),
        ylim=(1.5, 5),
    )
    paths["calib"] = p

    p = DIAG / "fig04_bps_shap.png"
    draw_diagram(
        p,
        "图4  BPS_CRDT_SHAP 整形管线",
        [
            _b("in", "bps_in_data", 0.3, 4.2, 1.5, 0.65, "#E3F2FD"),
            _b("scan", "enque_scan\nCRS/XIR FIFO", 2.0, 4.2, 2.1, 0.65, "#FFF9C4"),
            _b("merge", "merge→enque_fifo", 4.3, 4.2, 2.0, 0.65, "#FFF9C4"),
            _b("enque", "enque_process\nWFQ灌入", 6.5, 4.2, 2.0, 0.65, "#C8E6C9"),
            _b("deque", "deque_process\nVMG→Leaf", 6.5, 2.9, 2.0, 0.65, "#C8E6C9"),
            _b("cstat", "credit_status→QMU", 6.5, 1.6, 2.0, 0.65, "#FFECB3"),
            _b("tok", "update_tokens\nslot_4", 0.3, 2.9, 1.9, 0.65, "#B2DFDB"),
            _b("auth", "auth_tick\nslot_16", 0.3, 1.6, 1.9, 0.65, "#B2DFDB"),
        ],
        links=[
            _l("in", "scan"),
            _l("scan", "merge"),
            _l("merge", "enque"),
            _l("enque", "deque", "bottom", "top"),
            _l("deque", "cstat", "bottom", "top"),
            _l("tok", "enque", "right", "left"),
            _l("auth", "scan", "left", "left", via=[(0.12, 1.95), (0.12, 4.55)]),
        ],
        figsize=(9.5, 5.5),
    )
    paths["bps"] = p

    p = DIAG / "fig05_wfq.png"
    draw_diagram(
        p,
        "图5  四级调度 WFQ 拓扑（BPS/PPS 同构）",
        [
            _b("vmg", "VMG×4", 3.8, 4.5, 1.6, 0.65, "#FFECB3"),
            _b("vm", "VM×1024", 3.6, 3.4, 2.0, 0.65, "#FFF9C4"),
            _b("vf", "VF×1024", 3.6, 2.3, 2.0, 0.65, "#C8E6C9"),
            _b("leaf", "Leaf×8192", 3.4, 1.2, 2.4, 0.65, "#B2DFDB"),
            _b("wfq", "[CIR/EIR]×[UP0..7]", 6.6, 2.5, 2.3, 0.65, "#E1BEE7"),
        ],
        links=[
            _l("vmg", "vm", "bottom", "top"),
            _l("vm", "vf", "bottom", "top"),
            _l("vf", "leaf", "bottom", "top"),
            _l("vm", "wfq", "right", "left"),
        ],
        figsize=(9.5, 5.5),
    )
    paths["wfq"] = p

    p = DIAG / "fig06_timing.png"
    draw_diagram(
        p,
        "图6  时序控制器 slot 信号",
        [
            _b("clk", "mqm_clk", 0.5, 3.5, 8.5, 0.55, "#ECEFF1"),
            _b("s4", "slot_4", 0.5, 2.7, 8.5, 0.48, "#C8E6C9"),
            _b("s16", "slot_16", 0.5, 1.95, 8.5, 0.48, "#FFECB3"),
            _b("qmu", "QMU: queue_mgmt\nflow_calib", 0.5, 0.85, 3.4, 0.58, "#C8E6C9"),
            _b("tok", "BPS/PPS: tokens", 4.2, 0.85, 2.0, 0.58, "#FFECB3"),
            _b("auth", "BPS/PPS: auth_gen", 6.5, 0.85, 2.4, 0.58, "#FFECB3"),
        ],
        links=[
            _l("s4", "qmu", "bottom", "top"),
            _l("s4", "tok", "bottom", "top"),
            _l("s16", "auth", "bottom", "top"),
        ],
        figsize=(10, 4.2),
        ylim=(0.5, 4.5),
    )
    paths["timing"] = p

    return paths


FLOW = {
    "system": [
        "Host/AP --TLM--> MQM_TOP (APB + timing_controller)",
        "MQM_TOP --> QMU / BPS_CRDT_SHAP / PPS_CRDT_SHAP",
        "QMU <--> BPS/PPS (request fifo / credit_status)",
        "EP4/EPEG --TLM--> QMU; QMU --TLM--> VPE 出队",
        "mqm_sched_ram <--> APB 间接访问",
    ],
    "qmu": [
        "vpe_db_transport --> host_db_afifo --> doorbell_parser",
        "doorbell_parser --> credit_generator --> crs_generation(slot_16)",
        "crs_generation --> BPS/PPS request_port",
        "credit_status --> bps_credit_table --> process_doorbell_internal",
        "queue_management(slot_4) --> schedule_level1 --> schedule_level2 --> VPE",
    ],
    "calib": [
        "EP4 --> ep4_fb_afifo --> ep4_fb_fifo --> flow_calibration(slot_4)",
        "handle_pkt_feedback --> bps_crbal_table / chan_bd_fc",
    ],
    "bps": [
        "bps_in_data --> enque_scan --> merge --> enque_process --> deque_process",
        "leaf --> credit_status; slot_4 tokens; slot_16 auth",
    ],
    "wfq": ["VMG(4) --> VM --> VF --> Leaf; 每级 WFQ[CIR/EIR][UP0..7]"],
    "timing": ["slot_4: QMU/BPS/PPS tokens+调度", "slot_16: CRS+授权产生器"],
}


def build_document(diagrams: dict[str, Path]) -> Document:
    doc = Document()
    set_doc_styles(doc)
    add_title_page(doc)

    add_heading(doc, "1  范围", 1)
    add_para(
        doc,
        "本文档描述 Cronus MQM（Message Queue Manager）SystemC/C++ 仿真工程 "
        "mqm_project_test 的软件设计，面向联调、验证与二次开发。文档覆盖顶层集成、"
        "QMU 队列管理、BPS/PPS 流量整形、调度 RAM 后端及 TLM/APB 接口行为。"
        "硬件 RTL 细节以规格书为准，本文侧重当前仿真实现与代码映射。"
    )
    add_bullets(
        doc,
        [
            "适用对象：仿真开发、测试、架构评审人员",
            "不适用：未在工程中实现的 CFGMT、部分 recycle 路径（见第12章）",
        ],
    )

    add_heading(doc, "2  引用文档与源代码", 1)
    add_table(
        doc,
        ["文档/资产", "说明"],
        [
            ["mqm.md", "Cronus MQM 功能验证清单（SCH/SHAP/QUEUE/CRDT 等）"],
            ["inc/mqm_regs.h", "MQM 寄存器与间接命令偏移"],
            ["inc/mqm_sched_ram.h", "调度 RAM ID 与 resolve 接口"],
            ["src/*.cpp, inc/*.h", "SystemC 模块实现"],
            ["build.sh / Makefile", "构建与 test_mqm 回归"],
        ],
    )

    add_heading(doc, "3  术语与缩略语", 1)
    add_table(
        doc,
        ["术语", "含义"],
        [
            ["QMU", "Queue Management Unit，门铃缓存、链表、CRS、调度出队"],
            ["BPS", "Bytes Per Second 字节速率整形与授权"],
            ["PPS", "Packets Per Second 包速率整形与授权"],
            ["CRS", "Credit Reservation Status，向整形模块申请授权的开/关"],
            ["Leaf", "VF+UP 调度节点，最大 8192"],
            ["Doorbell(DB)", "Host 上报的入队/队列更新请求"],
            ["AFIFO", "跨时钟域异步 FIFO 仿真模型"],
            ["slot_N", "时序控制器每 N 拍一次的脉冲信号"],
        ],
    )

    add_heading(doc, "4  系统概述", 1)
    add_para(
        doc,
        "工程在 SystemC 下例化 MQM 顶层，内含 QMU、BPS_CRDT_SHAP、PPS_CRDT_SHAP 三个 "
        "核心 SC_MODULE，由 timing_controller 产生统一节拍。Host 经 TLM 写入门铃；"
        "QMU 解析后向 BPS/PPS 发送带 CRS 的 QueueData；整形模块返回 credit 后 QMU "
        "执行盈余门控与二级链表入队；slot_4 调度出队并预扣 BPS/BD/PPS；EP4/EPEG "
        "反馈路径完成包长与 BD 校准。"
    )
    add_heading(doc, "4.1  设计目标与约束", 2)
    add_bullets(
        doc,
        [
            "主频仿真标称 1350MHz（wqm.h MQM_CLK_PERIOD），时序 slot 与规格 4/16 拍对齐",
            "四级调度 VMG(4)→VM(1024)→VF(1024)→Leaf(8192)",
            "16 业务 channel + CMDQ 独立路径",
            "BPS/PPS 双开时授权返回需 leaf/qid/ctrlq 一致才入队",
            "入队汇报限速：4 拍最多 1 次 process_doorbell_internal（32 深 pending 环）",
        ],
    )

    add_heading(doc, "5  系统架构设计", 1)
    embed_figure(doc, diagrams["system"], "图1  MQM 仿真顶层架构", FLOW["system"])
    add_heading(doc, "5.1  目录与模块清单", 2)
    add_table(
        doc,
        ["路径", "模块", "职责"],
        [
            ["inc/mqm_top.h, src/mqm_top.cpp", "MQM", "例化、TLM、APB、timing_controller"],
            ["inc/qmu.h, src/qmu.cpp", "QMU", "门铃、链表、CRS、调度、校准、流控"],
            ["inc/bps_crdt_shap.h, src/bps_crdt_shap.cpp", "BPS_CRDT_SHAP", "字节整形授权"],
            ["inc/pps_crdt_shap.h, src/pps_crdt_shap.cpp", "PPS_CRDT_SHAP", "包率整形授权"],
            ["src/mqm_sched_ram.cpp", "sched_ram", "间接 RAM 数组后端"],
            ["inc/list_q.h, list_leaf.h", "链表", "二级 QID 与一级 Leaf 链表"],
            ["src/test_mqm_functionality.cpp", "测试", "SystemC 回归"],
            ["src/sc_main.cpp", "sc_main", "最小仿真台"],
        ],
    )

    add_heading(doc, "5.2  模块互联", 2)
    add_table(
        doc,
        ["连接", "类型", "说明"],
        [
            ["QMU.bps_request_port → BPS.bps_in_data", "sc_fifo", "CRS 请求（BPS 侧）"],
            ["QMU.pps_request_port → PPS.pps_in_data", "sc_fifo", "CRS 请求（PPS 侧）"],
            ["BPS.credit_status → QMU.bps_credit_status", "sc_fifo", "字节授权返回"],
            ["PPS.credit_status → QMU.pps_credit_status", "sc_fifo", "包率授权返回"],
            ["slot_4/8/16/32", "sc_signal", "广播至 QMU/BPS/PPS"],
            ["apb_socket", "TLM", "mqm_reg + 间接 RAM"],
            ["ep4_fb_socket", "TLM", "FeedbackPayload → ep4_fb_afifo"],
            ["epeg_bd_fb_socket", "TLM", "BdFeedbackPayload"],
        ],
    )

    add_heading(doc, "6  时序设计", 1)
    embed_figure(doc, diagrams["timing"], "图6  时序控制器 slot 信号", FLOW["timing"])
    add_table(
        doc,
        ["信号", "周期", "主要消费者", "行为摘要"],
        [
            ["slot_4", "每 4 clk", "QMU, BPS, PPS", "queue_management、flow_calibration、update_tokens"],
            ["slot_8", "每 8 clk", "预留", "已连接，当前无 SC_METHOD 敏感"],
            ["slot_16", "每 16 clk", "QMU, BPS, PPS", "crs_generation 消费门铃；auth_generator_tick"],
            ["slot_32", "每 32 clk", "预留", "credit_generator_cnt 统计用"],
        ],
    )

    add_heading(doc, "7  QMU 模块设计", 1)
    embed_figure(doc, diagrams["qmu"], "图2  QMU 门铃与入队数据流", FLOW["qmu"])

    add_heading(doc, "7.1  线程与敏感列表", 2)
    add_table(
        doc,
        ["过程", "类型", "触发", "功能"],
        [
            ["Thread_doorbell_parser", "SC_THREAD", "mqm_clk↑", "消费 host_db_afifo，送 credit_generator"],
            ["Thread_bps_credit_table", "SC_THREAD", "mqm_clk↑", "读 BPS/PPS 授权，入队/盈余回灌"],
            ["Method_crs_generation", "SC_METHOD", "slot_16↑", "读 credit_generator，发 BPS/PPS 请求"],
            ["Method_queue_management", "SC_METHOD", "slot_4↑", "一级+二级调度出队"],
            ["Method_flow_calibration", "SC_METHOD", "slot_4↑", "EP4 反馈校准"],
            ["Method_chan_management", "SC_METHOD", "mqm_clk↑", "BD 流控阈值刷新"],
            ["Method_initialize_ram", "SC_METHOD", "rst_n↓", "复位 RAM/FIFO/寄存器默认值"],
        ],
    )

    add_heading(doc, "7.2  门铃处理流程", 2)
    add_para(doc, "门铃自 Host 写入至入队完成的逻辑顺序如下：")
    steps = [
        "vpe_db_transport：校验载荷，按 host_db_afifo_prog_cfg 写入 host_db_afifo",
        "doorbell_parser：FLR 丢弃或 leaf_pending++，nb_write 至 credit_generator",
        "crs_generation（slot_16）：更新 BPS CRS，构造 QueueData，写 bps/pps_request_port",
        "BPS/PPS 整形后 credit_status 返回",
        "bps_credit_table：apply_*_surplus，双开一致则 process_doorbell_internal",
        "process_doorbell_internal：update_enqueue_pkt_counters → surplus_gate → 一级/二级链表",
    ]
    for i, s in enumerate(steps, 1):
        doc.add_paragraph(f"{i}. {s}")

    add_heading(doc, "7.3  二级链表与调度", 2)
    add_bullets(
        doc,
        [
            "一级链表 HwLeafLinkedList：CMDQ 组 0，普通 channel 组 chan+1",
            "二级链表 QLinkList：按 leaf_id 分桶，queue_list_*_ram 与 HW 管理器同步",
            "schedule_level1：CMDQ 优先，否则 16 通道 SP(1)/RR(0) 两级扫描",
            "schedule_level2：BPS 预扣 → BD 预扣 → PPS 预扣 → 计数递减 → vpe_db_out TLM",
        ],
    )

    add_heading(doc, "7.4  CRS 与盈余桶", 2)
    add_table(
        doc,
        ["资源", "位宽/规模", "用途"],
        [
            ["bps_crbal_table_ram", "30bit×8192", "BPS 授权盈余，入队门控与 EP4 校准"],
            ["pps_surplus", "32bit×8192", "PPS 令牌盈余"],
            ["crs_status[]", "每 leaf", "empty/rel/abs 三阈值状态机"],
            ["leaf_pkt_cnt_ram", "28bit", "已入队深度"],
            ["leaf_pending_pkt_cnt_ram", "28bit", "解析后待授权深度"],
        ],
    )

    add_heading(doc, "7.5  流量校准（§2.4.1.5）", 2)
    embed_figure(doc, diagrams["calib"], "图3  流量校准模块", FLOW["calib"])
    add_bullets(
        doc,
        [
            "双 FIFO：ep4_fb_afifo(512) CDC 写侧，ep4_fb_fifo(2048) TC 读侧",
            "flow_calibration 每 slot_4：搬移 1 条 + 消费 1 条",
            "update_credit_balance：实际包长 − 通道预扣值 → 修正 bps_crbal_table",
            "recircle==0：chan_bd_fc_replenish 归还出队 BD 预扣",
        ],
    )

    add_heading(doc, "7.6  通道 BD 流控", 2)
    add_para(
        doc,
        "chan_bd_usage 与 chan_bd_threshold 比较产生 chan_flow_control；"
        "出队时按 chan_pre_dec_set_* 增加 usage，EP4 非 recircle 反馈减少。"
        "chan_bd_fc_en 关闭时强制解除流控。"
    )

    add_heading(doc, "8  BPS_CRDT_SHAP 模块设计", 1)
    embed_figure(doc, diagrams["bps"], "图4  BPS_CRDT_SHAP 整形管线", FLOW["bps"])
    embed_figure(doc, diagrams["wfq"], "图5  四级调度 WFQ 拓扑", FLOW["wfq"])

    add_heading(doc, "8.1  线程划分", 2)
    add_table(
        doc,
        ["过程", "类型", "说明"],
        [
            ["Thread_enque_scan", "SC_THREAD", "读 bps_in_data，推 CRS/XIR FIFO，RR 合流"],
            ["Thread_enque_process", "SC_THREAD", "WFQ 交叉灌入"],
            ["Thread_deque_process", "SC_THREAD", "VMG→VM→VF→Leaf 四轮 RR，leaf 写 credit"],
            ["Method_update_tokens", "SC_METHOD slot_4", "token 累加、CRS、grant_budget"],
            ["Method_bps_auth_generator_tick", "SC_METHOD slot_16", "N=n/m 分频注入 vmg_single_token"],
            ["Method_initialize_bps", "SC_METHOD rst_n↓", "复位"],
        ],
    )

    add_heading(doc, "8.2  CRS/XIR 触发与合流", 2)
    add_para(
        doc,
        "enque_scan 将 QMU 的 crs、bps_surplus 快照到 leaf 侧表；CRS 变化推 crs_trigger_fifo，"
        "CRS 非 OFF 且 leaf token 满足推 xir_trigger_fifo；merge_rr_try_output 严格交替 "
        "输出至 enque_fifo[0] 并置 leaf_inflight 位。"
    )

    add_heading(doc, "8.3  授权与 grant", 2)
    add_para(
        doc,
        "refresh_grant_budgets 综合 vmg/vm/vf/leaf_crs_status 与各层 bps_*_shap_en 及 token>0，"
        "生成 grant_budget；deque_round_* 在 budget>0 时 pop WFQ 并递减 budget。"
        "leaf 轮通过 credit_status 回写 QMU（含 bps_grant_bytes）。"
    )

    add_heading(doc, "9  PPS_CRDT_SHAP 模块设计", 1)
    add_heading(doc, "9.1  与 BPS 差异", 2)
    add_table(
        doc,
        ["项", "BPS", "PPS"],
        [
            ["授权入口线程", "enque_scan + enque_process + deque_process", "enque_scan + enque_deque_process 合并"],
            ["盈余字段", "bps_surplus 30bit", "pps_surplus 32bit"],
            ["CRS 迟滞", "crs_empty_threshold", "pps_crs_fsm_th 高 16 位 off_w"],
            ["速率解析", "mqm_sched_ram_resolve_*", "resolve_pps_* + 100pps 单位"],
            ["就绪信号", "bps_shap_ready 寄存器", "pps_ready sc_out"],
            ["VF token 镜像", "无", "mqm_sched_ram_pps_vf_token_apply_delta"],
            ["扫描分频", "每 slot_4 全层 update", "vm_vf/leaf 分频计数器 + pps_shap_sys 相位"],
        ],
    )

    add_heading(doc, "10  调度 RAM（mqm_sched_ram）", 1)
    add_para(
        doc,
        "仿真以 C 全局数组实现间接 RAM，APB 经 mqm_top::run_sched_cfg_indirect 分派。"
        "写 VM/VF/Leaf 树或 leaf_chan 后触发 QMU::sync_from_sched_tree_ram。"
    )
    add_heading(doc, "10.1  RAM ID 摘要", 2)
    add_table(
        doc,
        ["RAM ID", "宏名", "内容"],
        [
            ["0-12", "VF/VM/VMG/LEAF CIR/EIR CBS", "48bit CE 速率桶"],
            ["13-15", "VM 权重/树", "WFQ 权重、VMG 挂接"],
            ["33-35", "VF 权重/树", "VF 挂接"],
            ["62-65", "Leaf 权重/树/chan", "Leaf→VF、4bit chan"],
            ["17", "VF_GLOBAL_QID", "RNIC 全局 QID 映射"],
            ["19", "VF_FLR_EN", "FLR 掩码"],
            ["70-73", "PPS_*", "PPS 50bit CIR/CBS 与 token 镜像"],
        ],
    )

    add_heading(doc, "11  接口设计", 1)
    add_heading(doc, "11.1  TLM 接口", 2)
    add_table(
        doc,
        ["Socket", "方向", "载荷", "说明"],
        [
            ["vpe_db_in_socket", "Target 入", "DoorbellPayload", "Host 门铃"],
            ["vpe_db_out_socket", "Initiator 出", "QueueData", "调度出队至 VPE"],
            ["ep4_fb_socket", "Target 入", "FeedbackPayload", "包长/leaf/chan/recircle"],
            ["epeg_bd_fb_socket", "Target 入", "BdFeedbackPayload", "BD 入出队反馈"],
            ["apb_socket", "Target", "字节流", "配置区 + 16KB 间接 RAM"],
        ],
    )

    add_heading(doc, "11.2  关键数据结构", 2)
    add_table(
        doc,
        ["结构", "主要字段", "用途"],
        [
            ["DoorbellPayload", "func_id,qid,qtype,ctrlq,up,cnt", "门铃 AFIFO"],
            ["QueueData", "leaf_id,vf_id,vm_id,crs,surplus,qid", "整形与调度"],
            ["FeedbackPayload", "len,leaf_id,chan_id,recircle_flag", "EP4 校准"],
            ["BdFeedbackPayload", "enq/deq_valid,bd_num,chan_id", "BD 统计"],
        ],
    )

    add_heading(doc, "12  APB 与配置", 1)
    add_para(
        doc,
        "APB 地址空间：kApbCfgBase..kApbCfgEnd 映射 mqm_block_regs_t（mqm_regs.h）；"
        "kApbRamBase 起 16KB 为 ram_contents 线性影子。间接命令：crdt/shap/pps/qmu_indirect_cmd "
        "置位后触发 run_sched_cfg_indirect 或 run_QMU_cfg_indirect。"
    )

    add_heading(doc, "13  仿真与验证", 1)
    add_table(
        doc,
        ["目标", "入口", "说明"],
        [
            ["回归测试", "./build.sh → test_mqm", "TEST_MODE 编译，SystemC 用例"],
            ["最小台", "mqm_sim / sc_main", "DummySource/Sink 绑定"],
            ["观测", "mqm_reg.*_cnt", "门铃/授权/CRS 计数寄存器"],
        ],
    )

    add_heading(doc, "14  实现状态与差异", 1)
    add_table(
        doc,
        ["功能/项", "规格", "当前仿真状态"],
        [
            ["MQM_CFGMT", "配置管理子模块", "占位类，未例化"],
            ["recycle", "readme 提及", "未实现"],
            ["FeedbackPayload.func_id", "文档 vf 字段", "已定义，校准路径以 leaf_id 为主"],
            ["chan_bd_fc", "独立子模块", "合并为 chan_bd_usage 与 replenish"],
            ["主频 1350MHz", "PERF-001", "周期常量已定义，仿真可用 1ns 简化"],
        ],
    )

    add_heading(doc, "15  功能需求追溯（mqm.md 摘要）", 1)
    add_para(doc, "以下将验证清单章节映射到工程模块（便于评审勾选）：")
    add_table(
        doc,
        ["清单章节", "主要实现位置"],
        [
            ["一、核心调度", "qmu.cpp queue_management, list_*"],
            ["二、BPS 整形", "bps_crdt_shap.cpp"],
            ["三、PPS 整形", "pps_crdt_shap.cpp"],
            ["四、队列管理", "qmu.cpp doorbell/credit/链表"],
            ["五、反馈校准", "qmu.cpp flow_calibration, handle_bd_feedback"],
            ["六、授权与 CRS", "qmu.cpp crs_*, bps/pps update_crs_status"],
            ["七、配置管理", "mqm_top.cpp apb, mqm_sched_ram.cpp"],
            ["八、接口", "mqm_top.cpp TLM, qmu.cpp local_to_global_qid"],
        ],
    )

    add_heading(doc, "附录 A  源文件索引", 1)
    files = sorted((ROOT / "inc").glob("*.h")) + sorted((ROOT / "src").glob("*.cpp"))
    add_table(
        doc,
        ["文件", "行数级"],
        [[f.name, "inc/ 或 src/"] for f in files],
    )

    return doc


def main() -> None:
    if HAS_MPL:
        print("Resolving CJK font for diagrams...")
        configure_matplotlib_cjk()
    else:
        print("Note: matplotlib not found; using text flow diagrams in Word.")
    DOCS.mkdir(parents=True, exist_ok=True)
    print("Generating diagrams...")
    diagrams = generate_diagrams()
    print("Building Word document...")
    doc = build_document(diagrams)
    try:
        doc.save(str(OUT_DOCX))
        print(f"Written: {OUT_DOCX}")
    except PermissionError:
        alt = OUT_DOCX.with_name(OUT_DOCX.stem + "_new.docx")
        doc.save(str(alt))
        print(f"Written (original locked): {alt}")
        print("Close the open .docx in Word and re-run to overwrite the main file.")


if __name__ == "__main__":
    main()
