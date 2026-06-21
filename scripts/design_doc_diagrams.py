# -*- coding: utf-8 -*-
"""设计说明书流程图：matplotlib 绘制 PNG 并嵌入 Word。"""

from __future__ import annotations

from dataclasses import dataclass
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

from docx import Document
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.shared import Cm, Pt

from generate_design_doc_framework import add_para

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
DIAG = DOCS / "diagrams"
FONTS_DIR = DOCS / "fonts"

_CJK_FONT: FontProperties | None = None

_CJK_FAMILY_CANDIDATES = [
    "Microsoft YaHei",
    "SimHei",
    "Noto Sans CJK SC",
    "Noto Sans SC",
    "Source Han Sans SC",
    "WenQuanYi Micro Hei",
    "WenQuanYi Zen Hei",
]

_CJK_FILE_CANDIDATES = [
    FONTS_DIR / "NotoSansSC-Regular.otf",
    FONTS_DIR / "NotoSansSC-Regular.ttf",
    Path("/mnt/c/Windows/Fonts/msyh.ttc"),
    Path("/mnt/c/Windows/Fonts/simhei.ttf"),
    Path("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"),
    Path("/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"),
]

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


FLOW: dict[str, list[str]] = {
    "system": [
        "Host/AP --TLM--> MQM_TOP (APB + timing_controller)",
        "MQM_TOP --> QMU / BPS_CRDT_SHAP / PPS_CRDT_SHAP",
        "QMU <--> BPS/PPS (request fifo / credit_status)",
        "EP4/EPEG --TLM--> QMU; QMU --TLM--> VPE 出队",
    ],
    "qmu": [
        "vpe_db --> host_db_afifo --> doorbell_parser --> credit_generator",
        "credit_generator --> crs_generation(slot_16) --> BPS/PPS request",
        "bps_credit_table --> process_doorbell_internal --> queue_mgmt(slot_4)",
    ],
    "enqueue": [
        "BPS/PPS credit_status --> 盈余回灌",
        "surplus_gate_pass(双桶) --> process_doorbell_internal",
        "①计数 ④L1 ⑤L2；4拍限速；try_promote 唤醒",
    ],
    "calib": [
        "EP4 TLM --> ep4_fb_afifo --> ep4_fb_fifo --> flow_calibration(slot_4)",
        "--> bps_crbal_table / chan_bd_fc",
    ],
    "bps": [
        "bps_in_data --> enque_scan --> merge --> enque_process --> deque_process",
        "deque --> credit_status; slot_4 tokens; slot_16 auth",
    ],
    "pps": [
        "pps_in_data --> enque_scan --> enque_process(slot_16)",
        "crdt_grant_tick --> credit_status; slot_4 update_tokens",
    ],
    "wfq": ["VMG(4) --> VM --> VF --> Leaf; 每级 WFQ[CIR/EIR][UP0..7]"],
    "timing": [
        "slot_4: QMU 调度/校准 + BPS/PPS token 加注",
        "slot_16: CRS 生成 + BPS/PPS 授权/入队处理",
    ],
    "crs": [
        "leaf_crs_queue_depth = pkt_cnt + pending_cnt",
        "空队列: surplus vs empty_th; 非空: rel/abs 迟滞",
        "CRS_ON --> BPS/PPS 请求; CRS_OFF --> 停授权",
    ],
}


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


def configure_matplotlib_cjk() -> FontProperties | None:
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
        for family in _CJK_FAMILY_CANDIDATES:
            try:
                prop = FontProperties(family=family)
                fpath = fm.findfont(prop, fallback_to_default=False)
            except Exception:
                continue
            if fpath and "dejavu" not in fpath.lower():
                _CJK_FONT = FontProperties(fname=fpath)
                print(f"  CJK font: {fpath}")
                break
    if _CJK_FONT is None:
        print("WARNING: No CJK font; diagram Chinese may show as boxes.")
        return None
    name = _CJK_FONT.get_name()
    plt.rcParams["font.family"] = name
    plt.rcParams["axes.unicode_minus"] = False
    return _CJK_FONT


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


def embed_figure(
    doc: Document,
    img_path: Path,
    caption: str,
    fallback_key: str | None = None,
) -> None:
    """嵌入 PNG；缺失 matplotlib 或图片时回退为文字流程。"""
    if img_path.exists() and img_path.stat().st_size > 100:
        doc.add_picture(str(img_path), width=Cm(15))
        p = doc.add_paragraph(caption)
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        for r in p.runs:
            r.font.size = Pt(9)
            r.italic = True
    elif fallback_key and fallback_key in FLOW:
        add_para(doc, caption)
        for line in FLOW[fallback_key]:
            p = doc.add_paragraph(line)
            for r in p.runs:
                r.font.name = "Consolas"
                r.font.size = Pt(9)
    doc.add_paragraph()


def generate_diagrams() -> dict[str, Path]:
    """生成 docs/diagrams/fig*.png，返回逻辑名→路径映射。"""
    paths: dict[str, Path] = {}
    if HAS_MPL:
        configure_matplotlib_cjk()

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
            _l("epeg", "qmu", "right", "left", via=[(2.75, 1.56), (2.75, 2.5), (1.15, 2.5)]),
            _l("qmu", "vpe", "right", "left", via=[(7.6, 3.3), (7.6, 1.56)]),
        ],
        bus_links=[("top", ["qmu", "bps", "pps"])],
        figsize=(10, 5.8),
    )
    paths["system"] = p

    p = DIAG / "fig02_qmu_doorbell.png"
    draw_diagram(
        p,
        "图2  QMU 门铃与 CRS 数据流",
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
            _l("credit", "crs", "right", "left"),
            _l("crs", "req"),
            _l("req", "btab", "bottom", "top", via=[(7.25, 2.5), (7.25, 2.1), (3.1, 2.1)]),
            _l("btab", "proc", "right", "left"),
            _l("proc", "queue", "bottom", "top"),
        ],
        figsize=(9.5, 5.5),
    )
    paths["qmu"] = p

    p = DIAG / "fig03_enqueue_gate.png"
    draw_diagram(
        p,
        "图3  入队汇报与双盈余门控（步骤①～⑦）",
        [
            _b("ret", "BPS/PPS\ncredit_status", 0.3, 4.0, 1.8, 0.65, "#E3F2FD"),
            _b("sur", "apply_*_credit\n盈余回灌", 2.3, 4.0, 1.9, 0.65, "#FFECB3"),
            _b("gate", "surplus_gate_pass\n双桶>0?", 4.5, 4.0, 2.0, 0.65, "#FFF9C4"),
            _b("cnt", "① update_enqueue\n_pkt_counters", 0.5, 2.7, 2.2, 0.65, "#C8E6C9"),
            _b("l1", "④ add_to_vf_list", 3.0, 2.7, 1.9, 0.65, "#C8E6C9"),
            _b("l2", "⑤ add_to_queue_list", 5.2, 2.7, 2.0, 0.65, "#C8E6C9"),
            _b("rate", "4拍限速\npending[32]", 0.5, 1.4, 2.0, 0.65, "#B2DFDB"),
            _b("prom", "⑦ try_promote\n_leaf_to_L1", 3.0, 1.4, 2.2, 0.65, "#B2DFDB"),
            _b("pair", "⑥ 双开配对\nleaf/qid/ctrlq", 5.5, 1.4, 2.0, 0.65, "#FFCDD2"),
        ],
        links=[
            _l("ret", "sur"),
            _l("sur", "gate"),
            _l("gate", "cnt", "bottom", "top"),
            _l("gate", "l1", "bottom", "top"),
            _l("l1", "l2", "right", "left"),
            _l("cnt", "rate", "bottom", "top"),
            _l("sur", "prom", "bottom", "top", via=[(3.25, 3.5), (3.25, 1.73)]),
            _l("gate", "pair", "bottom", "top", via=[(5.5, 3.5), (6.5, 3.5), (6.5, 2.05)]),
        ],
        figsize=(10, 5.2),
        ylim=(0.8, 5),
    )
    paths["enqueue"] = p

    p = DIAG / "fig04_flow_calib.png"
    draw_diagram(
        p,
        "图4  流量校准（EP4 / BD）",
        [
            _b("ep4", "EP4 TLM", 0.4, 3.8, 1.4, 0.65, "#FFCDD2"),
            _b("afifo", "ep4_fb_afifo\nCDC", 2.0, 3.8, 1.7, 0.65, "#FFF9C4"),
            _b("fifo", "ep4_fb_fifo", 3.9, 3.8, 1.5, 0.65, "#FFF9C4"),
            _b("calib", "flow_calibration\nslot_4", 5.6, 3.8, 2.0, 0.65, "#C8E6C9"),
            _b("crbal", "bps_crbal_table", 1.5, 2.2, 2.0, 0.65, "#FFECB3"),
            _b("bd", "chan_bd_fc", 5.0, 2.2, 1.8, 0.65, "#FFECB3"),
            _b("epeg", "EPEG BD TLM", 5.0, 0.9, 1.8, 0.65, "#FFCDD2"),
        ],
        links=[
            _l("ep4", "afifo"),
            _l("afifo", "fifo"),
            _l("fifo", "calib"),
            _l("calib", "crbal", "bottom", "top"),
            _l("calib", "bd", "bottom", "top"),
            _l("epeg", "bd", "top", "bottom"),
        ],
        figsize=(9.5, 5),
        ylim=(0.5, 5),
    )
    paths["calib"] = p

    p = DIAG / "fig05_bps_shap.png"
    draw_diagram(
        p,
        "图5  BPS_CRDT_SHAP 整形管线",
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

    p = DIAG / "fig06_pps_shap.png"
    draw_diagram(
        p,
        "图6  PPS_CRDT_SHAP 整形与按需授权",
        [
            _b("in", "pps_in_data", 0.3, 4.0, 1.5, 0.65, "#E3F2FD"),
            _b("scan", "enque_scan\nCRS FIFO", 2.0, 4.0, 2.0, 0.65, "#FFF9C4"),
            _b("enque", "enque_process\nslot_16", 4.3, 4.0, 2.1, 0.65, "#C8E6C9"),
            _b("grant", "crdt_grant_tick\nslot_16", 4.3, 2.7, 2.1, 0.65, "#FFECB3"),
            _b("cstat", "credit_status→QMU", 6.8, 2.7, 2.0, 0.65, "#FFECB3"),
            _b("tok", "update_tokens\nslot_4", 0.3, 2.7, 1.9, 0.65, "#B2DFDB"),
            _b("scan2", "VM/VF/Leaf\n周期扫描", 0.3, 1.4, 2.0, 0.65, "#E1BEE7"),
        ],
        links=[
            _l("in", "scan"),
            _l("scan", "enque"),
            _l("enque", "grant", "bottom", "top"),
            _l("grant", "cstat", "right", "left"),
            _l("tok", "enque", "right", "left"),
            _l("scan2", "tok", "top", "bottom"),
        ],
        figsize=(9.5, 5.2),
        ylim=(0.8, 5),
    )
    paths["pps"] = p

    p = DIAG / "fig07_wfq.png"
    draw_diagram(
        p,
        "图7  四级调度 WFQ 拓扑",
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

    p = DIAG / "fig08_timing.png"
    draw_diagram(
        p,
        "图8  时序控制器 slot 信号",
        [
            _b("clk", "mqm_clk 1350MHz", 0.5, 3.5, 8.5, 0.55, "#ECEFF1"),
            _b("s4", "slot_4", 0.5, 2.7, 8.5, 0.48, "#C8E6C9"),
            _b("s16", "slot_16", 0.5, 1.95, 8.5, 0.48, "#FFECB3"),
            _b("qmu", "QMU: queue_mgmt\nflow_calib", 0.5, 0.85, 3.4, 0.58, "#C8E6C9"),
            _b("tok", "BPS/PPS: tokens", 4.2, 0.85, 2.0, 0.58, "#FFECB3"),
            _b("auth", "BPS/PPS: CRS/auth", 6.5, 0.85, 2.4, 0.58, "#FFECB3"),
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

    p = DIAG / "fig09_crs_fsm.png"
    draw_diagram(
        p,
        "图9  BPS CRS 判定（三门限）",
        [
            _b("depth", "leaf_crs_queue_depth\npkt+pending", 0.4, 3.6, 2.4, 0.7, "#E3F2FD"),
            _b("empty", "深度=0?\nvs empty_th", 3.2, 3.6, 2.2, 0.7, "#FFF9C4"),
            _b("rel", "深度>0\nsurplus>depth+rel?", 3.2, 2.3, 2.2, 0.7, "#FFF9C4"),
            _b("abs", "surplus>abs_th?", 3.2, 1.0, 2.2, 0.7, "#FFF9C4"),
            _b("on", "CRS_ON", 6.2, 2.8, 1.5, 0.65, "#C8E6C9"),
            _b("off", "CRS_OFF", 6.2, 1.5, 1.5, 0.65, "#FFCDD2"),
        ],
        links=[
            _l("depth", "empty"),
            _l("depth", "rel", "bottom", "top", via=[(1.6, 2.8), (1.6, 2.65), (4.3, 2.65)]),
            _l("empty", "on", "right", "left"),
            _l("empty", "off", "right", "left", via=[(5.4, 3.95), (5.4, 1.82)]),
            _l("rel", "off", "right", "left"),
            _l("abs", "on", "right", "left"),
            _l("abs", "off", "right", "left", via=[(5.4, 1.32), (5.4, 1.82)]),
        ],
        figsize=(9.5, 5),
        ylim=(0.5, 4.5),
    )
    paths["crs"] = p

    return paths
