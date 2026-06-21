# -*- coding: utf-8 -*-
"""设计说明书第 4～14 章及附录正文（与 mqm_project_test 源码、飞书 §2.4 对齐）。"""

from __future__ import annotations

from pathlib import Path

from docx import Document

from design_doc_diagrams import embed_figure
from generate_design_doc_framework import add_bullets, add_heading, add_para, add_table

_DIAGRAMS: dict[str, Path] = {}


def set_diagrams(paths: dict[str, Path]) -> None:
    global _DIAGRAMS
    _DIAGRAMS = paths


def _fig(key: str) -> Path:
    return _DIAGRAMS.get(key, Path())


def add_chapter_4(doc: Document) -> None:
    add_heading(doc, "4  系统架构设计", 1)

    add_heading(doc, "4.1  总体架构", 2)
    add_para(
        doc,
        "本仿真工程对应飞书《Cronus MQM特性微架构文档 V1.0》§2.1 Overview 与 "
        "§2.4 功能描述：MQM 位于 VPE 与下游 EP4/EPEG 之间，负责 doorbell 缓存、"
        "QoS 调度、BPS/PPS 双链整形授权与反馈校准。仿真顶层 SC_MODULE 为 MQM"
        "（inc/mqm_top.h），例化 QMU、BPS_CRDT_SHAP、PPS_CRDT_SHAP，"
        "内置 Thread_timing_controller 产生 slot_4/8/16/32 时隙；"
        "MQM_CFGMT 仅为占位类，构造时未例化。"
    )
    add_para(doc, "逻辑分层如下：")
    add_bullets(
        doc,
        [
            "配置面：APB（apb_socket）→ mqm_reg 寄存器 + 四组间接命令"
            "（crdt/shap/pps/qmu_indirect_*）→ mqm_sched_ram 或 QMU legacy 16KB 窗口。",
            "数据面—门铃：vpe_db_in_socket → QMU host_db_afifo → doorbell_parser → "
            "credit_generator → crs_generation → BPS/PPS 请求 FIFO。",
            "数据面—授权：BPS/PPS credit_status → Thread_bps_credit_table → "
            "盈余回灌 → process_doorbell_internal（入队汇报）。",
            "数据面—出队：slot_4 Method_queue_management → schedule_level1/2 → "
            "vpe_db_out_socket（经 MQM 转发）。",
            "反馈面：ep4_fb_socket / epeg_bd_fb_socket → QMU AFIFO → "
            "flow_calibration / handle_bd_feedback。",
        ],
    )
    embed_figure(doc, _fig("system"), "图1  MQM 仿真顶层架构", "system")

    add_heading(doc, "4.2  目录与模块清单", 2)
    add_table(
        doc,
        ["路径", "模块/组件", "职责"],
        [
            ["inc/mqm_top.h, src/mqm_top.cpp", "MQM", "顶层例化、TLM/APB、TC、间接 RAM 分派"],
            ["inc/qmu.h, src/qmu.cpp", "QMU", "门铃、CRS、盈余、一/二级链表、调度、校准"],
            ["inc/bps_crdt_shap.h, src/bps_crdt_shap.cpp", "BPS_CRDT_SHAP", "字节整形 + CRDT 授权"],
            ["inc/pps_crdt_shap.h, src/pps_crdt_shap.cpp", "PPS_CRDT_SHAP", "包速率整形 + PPS CRDT"],
            ["inc/mqm_sched_ram.h, src/mqm_sched_ram.cpp", "mqm_sched_ram", "挂树/权重/CE/PPS 表 C 后端"],
            ["inc/mqm_regs.h, src/mqm_reg_storage.cpp", "mqm_reg", "全局寄存器镜像"],
            ["inc/list_leaf.h", "HwLeafLinkedList", "一级 leaf 链表（CMDQ 组 0，通道 1..16）"],
            ["inc/list_q.h", "QLinkList / QueueData", "二级 QID 链表与 BPS/PPS 载荷"],
            ["inc/wqm.h", "尺度常量", "MAX_VMGS/VMS/VFS/LEAFS、NUM_CHANNELS、SCHEDULING_RATE"],
        ],
    )

    add_heading(doc, "4.3  模块互联与数据流", 2)
    add_table(
        doc,
        ["连接", "类型", "方向", "说明"],
        [
            ["QMU.bps_request_port", "sc_fifo<QueueData>", "QMU→BPS", "CRS 判定后的 BPS 侧请求"],
            ["QMU.pps_request_port", "sc_fifo<QueueData>", "QMU→PPS", "CRS 判定后的 PPS 侧请求"],
            ["BPS/PPS.credit_status", "sc_fifo<QueueData>", "→QMU", "授权返回，含 leaf_id、bps_grant_bytes 等"],
            ["slot_4/8/16/32", "sc_signal<bool>", "MQM→子模块", "TC 每 clk 递增 cycle_count 取模"],
            ["MQM.vpe_db_in/out", "TLM target/initiator", "外↔QMU", "门铃进、调度出"],
            ["MQM.apb_socket", "TLM target", "外→MQM", "寄存器与间接 RAM"],
            ["MQM.ep4_fb / epeg_bd_fb", "TLM target", "外→QMU", "包长与 BD 反馈"],
            ["pps_ready_sig", "sc_signal<bool>", "PPS→MQM", "PPS 就绪 wired 到顶层"],
        ],
    )
    add_para(
        doc,
        "端到端主路径（与飞书 QMU §2.4.1 入队/出队图一致）："
        "Host 门铃 → 解析 → CRS 送整形 → 授权返回 → 双盈余门控入队"
        "（一级 vf_list + 二级 qlist）→ slot_4 调度出队 → BPS/BD/PPS 预扣"
        "→ VPE 输出 → EP4/BD 反馈校准盈余。"
    )
    embed_figure(doc, _fig("qmu"), "图2  QMU 端到端门铃/授权/出队主路径（概要）", "qmu")

    add_heading(doc, "4.4  仿真顶层（MQM）职责", 2)
    add_bullets(
        doc,
        [
            "Thread_timing_controller：每 mqm_clk 上升沿 cycle_count++，"
            "slot_N = (cycle_count % N == 0)。",
            "apb_transport：地址 < 0x800 映射 mqm_reg 字段；"
            "0x800.. 间接窗口；写 crdt/shap/pps/qmu indirect_cmd 触发 "
            "run_sched_cfg_indirect / run_QMU_cfg_indirect。",
            "树 RAM 写完成后若 dy_change_enable 置位，调用 sync_tree_attach_mirrors()"
            "刷新 QMU 映射及 BPS/PPS leaf_parent_*。",
            "vpe_db_in_transport：转发至 qmu_module->vpe_db_in_socket。",
            "ep4_fb_transport / epeg_bd_fb_transport：写入 QMU 反馈 AFIFO。",
        ],
    )

    add_heading(doc, "4.5  构建与运行环境", 2)
    add_table(
        doc,
        ["项", "说明"],
        [
            ["工程名", "ai_wqm（Makefile PROJECT_NAME）"],
            ["语言/库", "C++14、SystemC 2.3.2（SYSTEMC_HOME 可覆盖）"],
            ["主频", "1350MHz（wqm.h MQM_CLK_PERIOD = 1/1350 ns）"],
            ["mqm_sim", "链接 sc_main.cpp，最小 elaboration"],
            ["test_mqm", "-DTEST_MODE，src/test_mqm_functionality.cpp"],
            ["test_mqm_business", "-DTEST_MODE -DMQM_TEST_HOOKS，GTest 业务流"],
            ["build.sh", "make test && ./test_mqm"],
            ["build_business.sh", "make test_business && ./test_mqm_business"],
        ],
    )


def add_chapter_5(doc: Document) -> None:
    add_heading(doc, "5  时序设计", 1)

    add_heading(doc, "5.1  时钟与复位", 2)
    add_para(
        doc,
        "全模块共用 mqm_clk（1350MHz）与 rst_n（低有效）。"
        "复位时 QMU Method_initialize_ram、BPS Method_initialize_bps、"
        "PPS Method_initialize_pps 清零链表 RAM、AFIFO 指针、映射表与默认寄存器初值。"
    )

    add_heading(doc, "5.2  时序控制器（timing_controller）", 2)
    add_para(
        doc,
        "TC 在 MQM::Thread_timing_controller 实现；TC_CYCLE_LENGTH=32（wqm.h）。"
        "各 slot 与飞书 Performance / BPS §2.4.2.1.1 授权产生节拍对齐。"
    )
    embed_figure(doc, _fig("timing"), "图8  时序控制器 slot 信号", "timing")
    add_table(
        doc,
        ["信号", "周期（clk）", "主要消费者", "行为摘要"],
        [
            ["slot_4", "4", "QMU queue_management/flow_calibration；BPS/PPS update_tokens", "出队调度、token 加注"],
            ["slot_8", "8", "（预留/波形对齐）", "顶层分发，部分模块未敏感"],
            ["slot_16", "16", "QMU crs_generation；BPS enque_process/auth_tick；PPS enque/grant", "CRS 扫描、整形入队、授权分频"],
            ["slot_32", "32", "（预留）", "顶层分发"],
        ],
    )
    add_para(
        doc,
        "PPS 扫描周期（仿真常量 mqm_shap_sim_constants.h）："
        "VMG/VM/VF 名义 40ns；VM/VF 5000ns；Leaf 33000ns（PERF-004）。"
        "BPS 授权产生器在 slot_16 按 bps_auth_rate_n/m 分频（SHAP-BPS-006）。"
    )


def add_chapter_6(doc: Document) -> None:
    add_heading(doc, "6  QMU 模块设计", 1)

    add_heading(doc, "6.1  功能概述", 2)
    add_para(
        doc,
        "QMU（Queue Management Unit）对应飞书 §2.4.1：接收 VPE doorbell，"
        "维护一/二级链表，与 BPS/PPS 交互 CRS 与授权盈余，"
        "在 slot_4 完成通道/CMDQ 调度并向 VPE 输出；"
        "消费 EP4 包长与 EPEG BD 反馈做流量校准。"
    )

    add_heading(doc, "6.2  对外接口", 2)
    add_table(
        doc,
        ["接口", "类型", "说明"],
        [
            ["vpe_db_in_socket", "TLM target", "DoorbellPayload 写入 host_db_afifo"],
            ["vpe_db_out_socket", "TLM initiator", "schedule_level2 出队 doorbell"],
            ["bps_request_port / pps_request_port", "sc_fifo_out", "CRS 后 QueueData 送整形"],
            ["bps_credit_status / pps_credit_status", "sc_fifo_in", "授权返回"],
            ["slot_4/8/16/32", "sc_in<bool>", "TC 时隙"],
            ["qmu_ready", "sc_out<bool>", "就绪指示"],
        ],
    )

    add_heading(doc, "6.3  线程/进程划分", 2)
    add_table(
        doc,
        ["过程名", "类型", "敏感/触发", "功能"],
        [
            ["Thread_doorbell_parser", "SC_THREAD", "mqm_clk.pos", "消费 host_db_afifo，pending++，送 credit_generator"],
            ["Thread_bps_credit_table", "SC_THREAD", "mqm_clk.pos", "读 BPS/PPS 授权，盈余回灌，入队汇报，try_promote"],
            ["Method_initialize_ram", "SC_METHOD", "rst_n.neg", "复位初始化"],
            ["Method_crs_generation", "SC_METHOD", "slot_16.pos", "RR 扫 CRS + 消费 credit_generator + 送 BPS/PPS"],
            ["Method_queue_management", "SC_METHOD", "slot_4.pos", "schedule_level1 → schedule_level2"],
            ["Method_flow_calibration", "SC_METHOD", "slot_4.pos", "EP4 AFIFO→同步 FIFO→update_credit_balance"],
            ["Method_chan_management", "SC_METHOD", "mqm_clk.pos", "通道 BD 流控阈值同步"],
        ],
    )

    add_heading(doc, "6.4  门铃处理流程", 2)
    embed_figure(doc, _fig("qmu"), "图2  QMU 门铃与 CRS 数据流", "qmu")
    add_para(doc, "阶段 A—门铃写入（vpe_db_transport / MQM 转发）：")
    add_bullets(
        doc,
        [
            "校验 db_valid，写入 host_db_afifo[host_db_wr_ptr]，推进写指针，刷新 afifo_full/empty。",
            "背压：host_port_backpressure_active() 为真时一级调度暂停。",
        ],
    )
    add_para(doc, "阶段 B—门铃解析（Thread_doorbell_parser，每 clk 可消费 1 条）：")
    add_bullets(
        doc,
        [
            "FLR：mqm_sched_ram_vf_flr_enabled(func_id) 为真时丢弃业务但仍 pop AFIFO。",
            "leaf_pending_pkt_cnt_ram[crs_leaf]++（供 CRS 队列深度）。",
            "credit_generator.nb_write(db)；不在此更新 vf/qid pkt 计数（规格步骤①在入队汇报）。",
        ],
    )
    add_para(doc, "阶段 C—CRS 生成（Method_crs_generation，slot_16）：")
    add_bullets(
        doc,
        [
            "scan_bps_crs_round_robin：每拍 update_bps_crs_for_leaf 512 个 leaf（16 拍覆盖 8192）。",
            "从 credit_generator 读 1 条 DoorbellPayload，resolve_leaf_id，解析 VF→VM→VMG 挂树。",
            "挂树断裂时 hierarchy_ok=false，强制 CRS_OFF。",
            "填充 QueueData.bps_surplus/pps_surplus/crs，PPS 侧另算 pps_crs_for_leaf 迟滞。",
            "crs_force_normal / crdt_en / pps_shap_sys[31] 最终门控后 nb_write 至 BPS/PPS。",
        ],
    )

    add_heading(doc, "6.5  授权回收与入队门控", 2)
    embed_figure(
        doc,
        _fig("enqueue"),
        "图3  入队汇报与双盈余门控（步骤①～⑦）",
        "enqueue",
    )
    add_para(
        doc,
        "Thread_bps_credit_table 实现飞书「入队数据流」步骤 ①～⑦（src/qmu.cpp 注释）。"
        "授权返回先于入队判决写回盈余表，保证 surplus_gate_pass 读到本拍最新桶值。"
    )
    add_table(
        doc,
        ["步骤", "规格语义", "实现"],
        [
            ["①", "入队汇报更新 VF/QID 计数；4 拍≤1 次", "process_doorbell_internal → update_enqueue_pkt_counters；enqueue_rate_cnt_+pending_enqueue_q_[32]"],
            ["②③", "BPS/PPS 双盈余>0 才入队", "surplus_gate_pass：crdt_en 查 bps_crbal_table_ram；pps_shap_sys[31] 查 pps_surplus"],
            ["④", "挂一级 vf_list", "add_to_vf_list（CMDQ 组 0 或 chan+1 组）"],
            ["⑤", "挂二级 qlist", "add_to_queue_list + sync_queue_list_hw_ram"],
            ["⑥", "双开时 BPS/PPS 授权配对", "ret_bps&&ret_pps 且 leaf/qid/ctrlq 一致才 have_enqueue"],
            ["⑦", "盈余恢复唤醒一级", "try_promote_leaf_to_level1；内部仍 surplus_gate_pass"],
        ],
    )
    add_para(
        doc,
        "apply_bps_credit_to_surplus_table：bps_grant_bytes 累加至 bps_crbal_table_ram[leaf]（30bit 上限）；"
        "grant 为 0 时用 credit_init_value（默认 0x5dc）。"
        "apply_pps_credit_surplus：累加 pps_token_add（默认 2）。"
    )

    add_heading(doc, "6.6  一级/二级链表与调度", 2)
    add_para(doc, "leaf_id 解析：ctrlq 用 mqm_reg.ctrlq_leaf_id；否则 make_leaf_id(func_id, up)=func_id+(up<<12)。")
    add_table(
        doc,
        ["调度层级", "策略", "输入/输出"],
        [
            ["一级 CMDQ", "严格优先", "group_id=0；cmdq_head/tail 环形 2048"],
            ["一级通道", "SP+RR", "mqm_chan_sp_cfg 选 strict/round；16 组 chan+1"],
            ["二级 QID", "每 leaf 一条链表", "queue_manager 按 leaf_id 分桶；出队 pop_front"],
            ["出队", "slot_4 同拍 L1→L2", "schedule_level1 选 leaf → schedule_level2 pop qid → TLM 输出"],
        ],
    )
    add_para(
        doc,
        "maybe_requeue_l1_after_pop：一级 pop 后若 leaf 仍有二级队列且盈余足够，"
        "重新挂一级（避免 starvation）。"
    )

    add_heading(doc, "6.7  CRS 与盈余桶", 2)
    embed_figure(doc, _fig("crs"), "图9  BPS CRS 三门限判定", "crs")
    add_para(doc, "BPS CRS（update_bps_crs_for_leaf）三门限来自 mqm_reg：")
    add_bullets(
        doc,
        [
            "队列深度 = leaf_pkt_cnt_ram + leaf_pending_pkt_cnt_ram（leaf_crs_queue_depth）。",
            "深度=0：surplus > crs_empty_threshold → CRS_OFF，否则 CRS_ON。",
            "深度>0：surplus > depth + crs_rel_off_th → CRS_OFF；"
            "else surplus > crs_abs_off_th → CRS_OFF，否则 CRS_ON。",
            "PPS CRS：pps_crs_for_leaf 用 pps_crs_fsm_th 高低迟滞与 pps_surplus 比较。",
        ],
    )

    add_heading(doc, "6.8  流量校准（EP4 / EPEG）", 2)
    embed_figure(doc, _fig("calib"), "图4  流量校准（EP4 / BD）", "calib")
    add_bullets(
        doc,
        [
            "EP4：ep4_fb_afifo[512] → ep4_fb_fifo[2048] → handle_pkt_feedback → update_credit_balance（多退少补 bps_crbal）。",
            "recircle_flag=0 时 chan_bd_fc_replenish 归还出队 BD 预扣；recycle 完整路径未实现（readme.txt）。",
            "EPEG：epeg_enq/deq_fb_afifo → update_bd_resources；deq 且 usage<threshold 可解除 chan_flow_control。",
        ],
    )

    add_heading(doc, "6.9  通道 BD 流控", 2)
    add_para(
        doc,
        "chan_bd_fc_en 使能时，出队预扣 chan_pre_dec_set_* 配置的 BD 数至 chan_bd_usage；"
        "达 chan_bd_threshold 置 chan_flow_control，一级调度跳过该通道。"
        "CMDQ（ctrlq）路径不做 BD 预扣（SPECIAL-002）。"
    )

    add_heading(doc, "6.10  关键 FIFO / RAM / 计数器", 2)
    add_table(
        doc,
        ["名称", "深度/规模", "用途"],
        [
            ["host_db_afifo", "512", "Host 门铃 CDC 抽象"],
            ["credit_generator", "sc_fifo", "parser → crs_generation"],
            ["bps_crbal_table_ram", "8192×30bit", "BPS 字节盈余"],
            ["pps_surplus", "8192×32bit", "PPS 令牌盈余"],
            ["pending_enqueue_q_", "32", "入队 4 拍限速溢出环"],
            ["vf_pkt_cnt_ram", "1024×28bit", "VF 在途计数（func_id）"],
            ["leaf_pkt_cnt_ram / leaf_pending_pkt_cnt_ram", "8192×28bit", "CRS 深度"],
            ["bnic/rnic/cb_queue_pkt_cnt_ram", "16K/128K/128K", "QID 在途计数"],
        ],
    )


def add_chapter_7(doc: Document) -> None:
    add_heading(doc, "7  BPS_CRDT_SHAP 模块设计", 1)

    add_heading(doc, "7.1  功能概述", 2)
    add_para(
        doc,
        "对应飞书 §2.4.2：四级 VMG→VM→VF→Leaf 字节速率整形，"
        "C/E 双桶 CIR/EIR，WFQ 权重 1~255，CRS/XIR FIFO 合流，"
        "slot_16 授权产生器向 VMG 注入 vmg_single_token，"
        "slot_16 授权产生器向 VMG 注入 vmg_single_token，"
        "出队下发 credit_status 至 QMU。"
    )
    embed_figure(doc, _fig("bps"), "图5  BPS_CRDT_SHAP 整形管线", "bps")

    add_heading(doc, "7.2  线程/进程划分", 2)
    add_table(
        doc,
        ["过程名", "类型", "触发", "功能"],
        [
            ["Thread_enque_scan", "SC_THREAD", "mqm_clk.pos", "读 bps_in_data，CRS/XIR 去重入 FIFO，merge 合流"],
            ["Thread_enque_process", "SC_THREAD", "slot_16.pos", "每 16 clk 处理 1 个 leaf 入队上收/下灌"],
            ["Thread_deque_process", "SC_THREAD", "mqm_clk.pos", "WFQ RR 出队，消耗 token，写 credit_status"],
            ["Method_update_tokens", "SC_METHOD", "slot_4.pos", "CIR/EIR token 加注、CRS 汇总、grant_budget"],
            ["Method_bps_auth_generator_tick", "SC_METHOD", "slot_16.pos", "N=n/m 分频，四 VMG RR 注入授权"],
            ["Method_initialize_bps", "SC_METHOD", "rst_n.neg", "复位"],
        ],
    )

    add_heading(doc, "7.3  CRS / XIR 触发与 FIFO 合流", 2)
    add_para(
        doc,
        "enque_scan：QueueData.crs==CRS_ON 且 leaf 无飞行位时尝试入 CRS FIFO；"
        "XIR 路径检查 leaf CIR/EIR token（xir_mux_leaf_tokens_ok）。"
        "merge_rr_try_output 轮询合流到 enque_fifo[0]，置 leaf_inflight_bitmap。"
        "重复 CRS 过滤：crs_fifo_bitmap 避免同 leaf 重复入队导致 FIFO 溢出（CRDT-003）。"
    )

    add_heading(doc, "7.4  整形 token 与授权产生", 2)
    add_para(
        doc,
        "update_tokens(slot_4)：detect_bps_cfg_change 触发 16 周期 bps_cfg_pause_cycles_；"
        "按 mqm_sched_ram_resolve_* 解析 rate/burst 累加 vm/vf/leaf CIR/EIR token。"
        "bps_auth_generator_tick(slot_16)："
        "N = bps_auth_rate_n / bps_auth_rate_m（默认 1）；"
        "VMG RR 扫描下属 leaf，需 leaf_qmu_crs==ON 且 surplus≤crs_empty_threshold；"
        "整形使能 bps_vmg_shap_en 与 rate 有效时 vmg_single_token++。"
    )

    add_heading(doc, "7.5  WFQ 与四级调度（VMG→VM→VF→Leaf）", 2)
    embed_figure(doc, _fig("wfq"), "图7  四级调度 WFQ 拓扑", "wfq")
    add_para(
        doc,
        "每级 2 桶（C/E）× 8 UP（leaf_wfq_inqueues[leaf][ce][up] 等）。"
        "enque_process 自 leaf 上收到 VM/VF/VMG；deque_process 自底向上 RR，"
        "VMG 消耗 vmg_single_token 后下发授权。"
        "权重来自 mqm_sched_ram_vm/vf/leaf_weight_c/e_lane，"
        "经 mqm_sched_ram_weight_byte_to_grant 转为 grant 预算。"
    )

    add_heading(doc, "7.6  挂接镜像（leaf_parent_*）", 2)
    add_para(
        doc,
        "sync_leaf_attach_from_qmu：从 QMU leaf_vf_map、vf_vm、vm_vmg 刷新 "
        "leaf_parent_vf_/vm_/vmg_、leaf_qmu_crs_、leaf_bps_surplus_。"
        "mqm_top 在树 RAM 间接写或 dy_change_enable 0→1 时调用 sync_tree_attach_mirrors()。"
        "挂树无效时 QMU crs_generation 已置 CRS_OFF，BPS deque 不产生授权（BrokenHierarchy 测试）。"
    )


def add_chapter_8(doc: Document) -> None:
    add_heading(doc, "8  PPS_CRDT_SHAP 模块设计", 1)

    add_heading(doc, "8.1  功能概述", 2)
    add_para(
        doc,
        "对应飞书 §2.4.3：VM/VF/Leaf 三级单桶 PPS 整形（步长 100pps，"
        "mqm_sched_ram PPS RAM ID 70~73），按需 CRDT 授权；"
        "与 BPS 并行接收 QMU 请求，credit_status 回 QMU pps_surplus。"
    )
    embed_figure(doc, _fig("pps"), "图6  PPS_CRDT_SHAP 整形与按需授权", "pps")

    add_heading(doc, "8.2  与 BPS 的差异", 2)
    add_table(
        doc,
        ["对比项", "BPS", "PPS"],
        [
            ["层级", "VMG+VM+VF+Leaf，C/E 双桶", "VM+VF+Leaf，单桶"],
            ["速率表", "RAM ID 0~12 等 48bit CE", "RAM ID 70~73 50bit"],
            ["授权节拍", "slot_16 auth_generator + deque", "slot_16 crdt_grant_tick 按需"],
            ["盈余", "bps_crbal_table_ram 字节", "pps_surplus 令牌"],
            ["扫描", "token slot_4", "vm_vf 5000ns / leaf 33000ns"],
        ],
    )

    add_heading(doc, "8.3  授权与 token 更新", 2)
    add_para(
        doc,
        "Method_update_tokens(slot_4)：vm/vf/leaf_token 按 pps rate 配置累加；"
        "update_crs_status 汇总下层 CRS；refresh_grant_budgets 折叠 grant。"
        "Method_pps_crdt_grant_tick(slot_16)：pps_auth_rate_n/m 分频；"
        "RR 选 leaf 出口发 credit_status（pps_token_add 由 QMU 侧累加）。"
    )

    add_heading(doc, "8.4  配置热更新检测", 2)
    add_para(
        doc,
        "detect_pps_cfg_change 对 rate 配置做 shadow hash；"
        "变化时置 pps_cfg_pause_cycles_ 停顿若干拍后再恢复 token/授权。"
        "与 BPS detect_bps_cfg_change 对称。"
    )


def add_chapter_9(doc: Document) -> None:
    add_heading(doc, "9  调度 RAM（mqm_sched_ram）", 1)

    add_heading(doc, "9.1  间接地址编码", 2)
    add_para(
        doc,
        "packed_addr：bit31 1=读/0=写；bits[30:20] ram_id；bits[10:0] 字偏移。"
        "48bit 树/CE 字：d0=低 32bit，d1 低 16bit=高 16bit。"
        "mqm_sched_ram_dispatch 返回 false 表示非调度 RAM（不应回退 ram_contents）。"
    )

    add_heading(doc, "9.2  RAM ID 与表项清单", 2)
    add_table(
        doc,
        ["RAM ID", "表名", "深度/打包", "用途"],
        [
            ["0/2/4/6/8/10/12", "VF/VM/VMG/Leaf CIR/EIR CBS", "48bit rate+burst+shap_en", "BPS CE 速率"],
            ["13/14", "VM weight C/E", "32bit 打包 4×8bit", "WFQ"],
            ["15", "VM_VMG tree", "16bit/字", "VM→VMG 1024 项"],
            ["33/34/35", "VF weight C/E + VF_VM tree", "—", "VF 挂接"],
            ["62/63/64", "Leaf weight C/E + Leaf_VF tree", "48bit 4×12bit VF/字", "Leaf 挂接"],
            ["65", "leaf_chan_id", "16bit 4×4bit chan/字", "Leaf→通道"],
            ["17", "vf_global_qid_map", "36bit/VF", "RNIC global 基址"],
            ["19", "vf_flr_en", "32bit 掩码/组", "FLR"],
            ["70~73", "PPS VF/TOKEN/VM/Leaf CIR", "50bit", "PPS 整形"],
        ],
    )

    add_heading(doc, "9.3  挂树表（VF/VM/Leaf）", 2)
    add_para(
        doc,
        "VF→VM：mqm_sched_ram_read_vf_vm_tree_raw(vf)，1024 直接索引。"
        "VM→VMG：read_vm_vmg_tree_raw，1024 直接索引。"
        "Leaf→VF：read_leaf_vf_tree_raw(word)，每字 4×12bit VF，8192 leaf。"
        "QMU sync_from_sched_tree_ram 刷新 vf_vm_map_ram、vm_vmg_map_ram、"
        "leaf_vf_map_ram 及 vf_to_vm_id、vm_to_vmg_id、leaf_to_vm_id。"
    )

    add_heading(doc, "9.4  BPS CE / WFQ 权重表", 2)
    add_para(
        doc,
        "mqm_sched_ram_resolve_vmg/vm/vf/leaf_c/e：若 RAM shap_en=1 且 rate20>0 "
        "采用 RAM rate；桶深 bs24×credit_init_value（bs24=0 则 rate×25）。"
        "否则回退模块内 legacy rate_cfg。"
    )

    add_heading(doc, "9.5  PPS 专用表", 2)
    add_para(
        doc,
        "mqm_sched_ram_resolve_pps_vm/vf/leaf：50bit 字 shap_en|cir22|cbs27，"
        "cir 单位 100pps（SHAP-PPS-001）。Leaf PPS 表深度 1024（leaf≥1024 走 BPS legacy）。"
    )

    add_heading(doc, "9.6  QMU legacy 窗口", 2)
    add_para(
        doc,
        "mqm_sched_ram_QMU_legacy_access：16KB 线性窗口，与四组间接端口分离；"
        "供 QMU 侧大表初值灌入（mqm_top ram_contents）。"
    )

    add_heading(doc, "9.7  树 RAM 变更与 QMU/BPS/PPS 同步", 2)
    add_para(
        doc,
        "写 VM/VF/Leaf tree 或 weight 后，若 mqm_reg.dy_change_enable 使能，"
        "apb 路径调用 MQM::sync_tree_attach_mirrors()："
        "qmu_module->sync_from_sched_tree_ram()；"
        "bps/pps sync_leaf_attach_from_qmu(*qmu)。"
        "dy_change_enable 0→1 上升沿亦触发全量 resync（测试 DyChangeEnable_ReopenTriggersResync）。"
    )


def add_chapter_10(doc: Document) -> None:
    add_heading(doc, "10  接口设计", 1)

    add_heading(doc, "10.1  TLM 接口", 2)
    add_table(
        doc,
        ["Socket", "方向", "载荷类型", "说明"],
        [
            ["MQM.apb_socket", "target", "32bit 读写", "mqm_reg + 间接命令"],
            ["MQM.vpe_db_in_socket", "target", "DoorbellPayload", "→ QMU AFIFO"],
            ["MQM.vpe_db_out_socket", "initiator", "DoorbellPayload", "← schedule_level2"],
            ["MQM.ep4_fb_socket", "target", "FeedbackPayload", "len/leaf/chan/recircle"],
            ["MQM.epeg_bd_fb_socket", "target", "BdFeedbackPayload", "enq/deq/bd_num/chan"],
            ["MQM.int_socket", "initiator", "—", "占位，未驱动"],
        ],
    )

    add_heading(doc, "10.2  APB 配置空间", 2)
    add_para(
        doc,
        "mqm_block_regs_t（mqm_regs.h）与 RTL/APB 偏移一致；"
        "MQM_*_OFS 宏供测试台 APB 读写。"
        "四块间接命令区：crdt（调度 RAM）、shap、pps、qmu；"
        "写 indirect_cmd=1 触发，完成后硬件清 0（仿真同步完成）。"
    )

    add_heading(doc, "10.3  关键数据结构", 2)
    add_table(
        doc,
        ["结构体", "字段摘要", "使用场景"],
        [
            ["DoorbellPayload", "func_id, up, qid, qtype, ctrlq, cnt", "门铃 AFIFO / TLM"],
            ["QueueData", "qid, vmg/vm/vf/leaf_id, crs, bps/pps_surplus, bps_grant_bytes", "QMU↔BPS/PPS"],
            ["LeafData", "leaf_id, func_id, qid, qtype, ctrlq", "一级链表节点"],
            ["FeedbackPayload", "len, leaf_id, chan_id, recircle_flag", "EP4 校准"],
            ["BdFeedbackPayload", "enq_valid, deq_valid, bd_num, chan_id", "BD 流控"],
        ],
    )
    add_para(
        doc,
        "Global QID（IF-003）：local_to_global_qid — qtype=0 BNIC 基址 256K；"
        "qtype=1 RNIC 查 vf_global_qid_map；callback 同 BNIC 基址规则。"
        "出队保持 local_qid 输出（IF-004）。"
    )


def add_chapter_11(doc: Document) -> None:
    add_heading(doc, "11  寄存器设计", 1)

    add_heading(doc, "11.1  寄存器空间划分", 2)
    add_bullets(
        doc,
        [
            "0x000~：MQM 全局中断/ready/qos_enable。",
            "CRDT 区：crdt_en、crs_force_normal、间接 crdt_indirect_*、CRS 门限、credit_init/dec。",
            "SHAP 区：bps_auth_rate_n/m、bps_vmg_shap_en、整形 ready。",
            "PPS 区：pps_shap_sys[31] 使能、pps_token_add、pps_crs_fsm_th、间接 pps_indirect_*。",
            "QMU 区：ctrlq_leaf_id、mqm_chan_sp_cfg、vf_list_stat、各类 qmu_*_cnt 统计。",
        ],
    )

    add_heading(doc, "11.2  关键控制/状态寄存器", 2)
    add_table(
        doc,
        ["寄存器", "位域", "R/W", "说明"],
        [
            ["crdt_en", "bit0", "R/W", "1=BPS 授权链使能"],
            ["pps_shap_sys", "bit31", "R/W", "1=PPS 整形+盈余门控使能"],
            ["crs_force_normal", "bit0", "R/W", "1=下发 CRS 强制 ON"],
            ["crs_empty_threshold", "全字", "R/W", "空队列 CRS OFF 门限，默认 0x600"],
            ["crs_rel_off_th", "全字", "R/W", "相对 OFF，默认 0x1194"],
            ["crs_abs_off_th", "全字", "R/W", "绝对 OFF，默认 0x2328"],
            ["credit_init_value", "全字", "R/W", "默认授权字节，默认 0x5dc"],
            ["pps_token_add", "全字", "R/W", "PPS 令牌增量，默认 2"],
            ["dy_change_enable", "bit0", "R/W", "动态挂树变更使能"],
            ["ctrlq_leaf_id", "低16bit", "R/W", "CMDQ 专用 leaf，默认 8176"],
        ],
    )

    add_heading(doc, "11.3  统计与计数器", 2)
    add_table(
        doc,
        ["计数器", "清零语义", "说明"],
        [
            ["qmu_send_bps_crs_cnt / qmu_send_pps_crs_cnt", "count_mode", "CRS 请求下发"],
            ["qmu_rcv_bps_crdt_cnt / qmu_rcv_pps_crdt_cnt", "count_mode", "授权返回"],
            ["doorbell_in/out_count（QMU 内部）", "复位", "门铃进出"],
            ["mqm_reg.*_cnt", "见 count_mode", "与规格统计寄存器对应"],
        ],
    )

    add_heading(doc, "11.4  间接命令（CRDT/SHAP/PPS/QMU）", 2)
    add_para(
        doc,
        "crdt_indirect_cmd bit0：1=忙；写 1 启动，完成后清 0。"
        "crdt_indirect_addr：写操作含层次 leaf/vf/vm（bit18~16）与索引（bit12~0）；"
        "读操作 bit26~20=ram_id，bit14~0=地址。"
        "crdt_indirect_data_n_0/1：48bit 数据或读回。"
        "shap/pps/qmu 间接寄存器组结构相同，由 mqm_top::handle_apb_config 分派。"
        "仿真未实现 ERR-004 间接超时轮询 10 次；命令在同一 APB 事务内完成。"
    )


def add_chapter_12(doc: Document) -> None:
    add_heading(doc, "12  配置与动态变更", 1)

    add_heading(doc, "12.1  静态配置项", 2)
    add_bullets(
        doc,
        [
            "leaf_chan_id（RAM 65）：Leaf→4bit channel，仿真标为静态（CFG-003）。",
            "chan BD 预扣 chan_pre_dec_set_*、独享/public BD（private_bd_num_set_*）。",
            "vf_flr_en（RAM 19）：1024 VF 独立 FLR 位图。",
            "vf_global_qid_map（RAM 17）：RNIC global 窗口。",
        ],
    )

    add_heading(doc, "12.2  动态配置项", 2)
    add_bullets(
        doc,
        [
            "VM→VMG、VF→VM、Leaf→VF 挂树（tree RAM）。",
            "各级 BPS CE / PPS CIR CBS 速率表。",
            "VM/VF/Leaf WFQ 权重 C/E。",
            "credit_dec_value_* 通道包长预扣（出队 BPS 预扣）。",
            "chan_bd_threshold、mqm_chan_sp_cfg 等 QMU 寄存器。",
        ],
    )

    add_heading(doc, "12.3  dy_change_enable 与挂树 resync", 2)
    add_para(
        doc,
        "dy_change_enable=0 时写 tree RAM 仅更新 sched_ram 后端，"
        "不自动刷新 QMU/BPS/PPS 镜像（允许批量配置）。"
        "置 1 或 0→1 边沿触发 sync_tree_attach_mirrors，"
        "避免挂树与授权链不一致。"
    )


def add_chapter_13(doc: Document) -> None:
    add_heading(doc, "13  仿真与验证", 1)

    add_heading(doc, "13.1  构建目标与命令", 2)
    add_table(
        doc,
        ["目标", "命令", "说明"],
        [
            ["mqm_sim", "make mqm_sim", "sc_main 短仿真"],
            ["test_mqm", "make test && ./test_mqm", "功能回归，build.sh 默认"],
            ["test_mqm_business", "make test_business && ./test_mqm_business", "GTest 11 项"],
            ["business_gdb", "make business_gdb", "-O0 -g3 调试 business 测试"],
        ],
    )

    add_heading(doc, "13.2  测试用例清单", 2)
    add_table(
        doc,
        ["用例/套件", "覆盖范围", "通过准则"],
        [
            ["test_mqm_functionality", "APB、间接 RAM、CRS、挂树、FLR、QID 映射", "All MQM tests passed"],
            ["VfVmMapping / VmVmgMapping", "1024 直接索引挂树", "映射 RAM 与 flat 数组一致"],
            ["LeafAttachChain", "Leaf→VF→VM→VMG + 门铃 CRS", "BPS leaf_parent_* 正确"],
            ["DyChangeEnable", "dy_change_enable resync", "污染镜像恢复"],
            ["CmdqDoorbell / Doorbell_IncrementsCrs", "CMDQ 与 CRS 计数", "计数递增"],
            ["BpsCreditReturn / PpsCreditReturn", "授权回灌盈余", "可入队/出队"],
            ["BrokenHierarchy", "挂树断裂", "BPS leaf_qmu_crs=OFF"],
            ["LeafChan", "leaf_chan 映射", "add_to_vf_list 进正确组"],
            ["FullBusinessFlow_HostConfigToVpeOutput", "端到端", "E2E 断言通过"],
        ],
    )

    add_heading(doc, "13.3  功能需求追溯", 2)
    add_para(doc, "下列映射 mqm.md 功能 ID 与实现/测试（节选）：")
    add_table(
        doc,
        ["需求 ID", "描述", "实现位置", "验证方式", "状态"],
        [
            ["SCH-001~012", "四级调度+通道/CMDQ", "BPS deque + QMU schedule_level1", "test_mqm + business", "仿真已实现"],
            ["SHAP-BPS-006", "16clk 授权", "Method_bps_auth_generator_tick", "test_mqm", "已实现"],
            ["QUEUE-002", "盈余门控入队", "surplus_gate_pass", "business Bps/PpsCreditReturn", "已实现（含 PPS 双桶）"],
            ["QUEUE-005", "4 拍/入队汇报", "SCHEDULING_RATE", "process_doorbell_internal", "已实现"],
            ["CRDT-002", "CRS 三门限", "update_bps_crs_for_leaf", "test_mqm", "已实现"],
            ["CALIB-001", "EP4 包长校准", "update_credit_balance", "test_mqm", "已实现"],
            ["CFG-005", "间接 RAM", "mqm_sched_ram_dispatch", "test_mqm", "已实现（无超时 FSM）"],
            ["—", "recycle", "—", "—", "未实现"],
        ],
    )


def add_chapter_14(doc: Document) -> None:
    add_heading(doc, "14  实现状态、风险与差异", 1)

    add_heading(doc, "14.1  已实现功能", 2)
    add_bullets(
        doc,
        [
            "MQM 顶层 + QMU + BPS + PPS + sched_ram + mqm_reg 完整仿真闭环。",
            "门铃→CRS→双链授权→双盈余入队→两级调度出队→EP4/BD 反馈。",
            "挂树 1024 VM/VF 直接索引、Leaf 48bit 打包、dy_change_enable resync。",
            "FLR、CMDQ 优先、通道 SP/RR、BD 流控、Global QID 映射。",
            "test_mqm + test_mqm_business 回归套件。",
        ],
    )

    add_heading(doc, "14.2  未实现/占位功能", 2)
    add_bullets(
        doc,
        [
            "recycle（readme.txt）。",
            "MQM_CFGMT 子模块例化。",
            "int_socket 中断上报、ECC 错误（ERR-001/002）。",
            "间接访问超时 FSM（ERR-004）。",
            "BPS decrement_tokens 占位 SC_METHOD。",
            "QMU cir/eir MUX 字段 TODO（Method_crs_generation 1762 行）。",
        ],
    )

    add_heading(doc, "14.3  与规格/RTL 差异", 2)
    add_table(
        doc,
        ["项", "规格/飞书期望", "当前实现", "备注"],
        [
            ["CDC", "真跨时钟 AFIFO", "单时钟+AFIFO 抽象", "功能等价，非 cycle-accurate CDC"],
            ["入队触发", "入队汇报事件", "绑在 BPS/PPS 授权返回", "语义对齐，时序简化"],
            ["CRS 扫描", "硬件 leaf 扫描周期", "slot_16 每拍 512 leaf RR", "16 拍扫全 8192"],
            ["promote 唤醒", "双授权同拍", "分侧零穿越+surplus_gate_pass", "最终双桶仍必须满足"],
            ["间接命令", "异步+超时", "APB 事务内同步完成", "仿真简化"],
        ],
    )

    add_heading(doc, "14.4  已知问题与风险", 2)
    add_table(
        doc,
        ["编号", "描述", "影响", "规避/计划"],
        [
            ["R1", "recycle 未实现", "recircle 路径不完整", "按 readme 排期"],
            ["R2", "飞书正文需登录查阅", "外部规格逐字核对困难", "导出 wiki 至 docs/"],
            ["R3", "cir/eir MUX TODO", "C/E 桶选择可能不完整", "补全 crs_generation 映射"],
        ],
    )


def add_appendices(doc: Document) -> None:
    add_heading(doc, "附录 A  源文件索引", 1)
    add_table(
        doc,
        ["文件", "说明"],
        [
            ["src/mqm_top.cpp", "APB、间接、TC、TLM 转发"],
            ["src/qmu.cpp", "QMU 全部进程实现"],
            ["src/bps_crdt_shap.cpp", "BPS 整形与授权"],
            ["src/pps_crdt_shap.cpp", "PPS 整形与授权"],
            ["src/mqm_sched_ram.cpp", "RAM 数组与 dispatch"],
            ["src/mqm_reg_storage.cpp", "mqm_reg 实例"],
            ["src/test_mqm_functionality.cpp", "SystemC 回归"],
            ["src/test_mqm_business.cpp", "GTest 业务流"],
            ["inc/test/mqm_test_harness.h", "测试台 APB/program 辅助"],
            ["inc/test/mqm_e2e_flow.h", "E2E 驱动"],
        ],
    )

    add_heading(doc, "附录 B  流程图清单", 1)
    add_table(
        doc,
        ["图号", "标题", "文件路径", "嵌入章节"],
        [
            ["图1", "MQM 仿真顶层架构", "docs/diagrams/fig01_system_arch.png", "4.1"],
            ["图2", "QMU 门铃与 CRS 数据流", "docs/diagrams/fig02_qmu_doorbell.png", "4.3、6.4"],
            ["图3", "入队汇报与双盈余门控", "docs/diagrams/fig03_enqueue_gate.png", "6.5"],
            ["图4", "流量校准（EP4/BD）", "docs/diagrams/fig04_flow_calib.png", "6.8"],
            ["图5", "BPS_CRDT_SHAP 整形管线", "docs/diagrams/fig05_bps_shap.png", "7.1"],
            ["图6", "PPS_CRDT_SHAP 整形", "docs/diagrams/fig06_pps_shap.png", "8.1"],
            ["图7", "四级调度 WFQ 拓扑", "docs/diagrams/fig07_wfq.png", "7.5"],
            ["图8", "时序控制器 slot 信号", "docs/diagrams/fig08_timing.png", "5.2"],
            ["图9", "BPS CRS 三门限判定", "docs/diagrams/fig09_crs_fsm.png", "6.7"],
        ],
    )

    add_heading(doc, "附录 C  飞书章节对照", 1)
    add_table(
        doc,
        ["飞书章节", "本说明书章节", "主要源码"],
        [
            ["§2.1 Overview", "第 4 章", "mqm_top.h"],
            ["§2.4.1 QMU", "第 6 章", "qmu.cpp"],
            ["§2.4.2 BPS_CRDT_SHAP", "第 7 章", "bps_crdt_shap.cpp"],
            ["§2.4.2.1.1 授权产生", "5.2、7.4", "Method_bps_auth_generator_tick"],
            ["§2.4.2.1.3 16clk 入队", "7.2", "Thread_enque_process"],
            ["§2.4.3 PPS_CRDT_SHAP", "第 8 章", "pps_crdt_shap.cpp"],
            ["Register / Interface", "第 10、11 章", "mqm_regs.h, mqm_top.cpp"],
            ["Performance", "5.2、8.2", "wqm.h, mqm_shap_sim_constants.h"],
        ],
    )

    add_heading(doc, "附录 D  评审与检查清单", 1)
    add_table(
        doc,
        ["检查项", "结果", "备注"],
        [
            ["门铃→出队闭环可仿真", "通过", "test_mqm + business E2E"],
            ["双盈余入队与飞书步骤①~⑤一致", "通过", "surplus_gate_pass"],
            ["BPS 16clk 授权与 VMG RR", "通过", "bps_auth_generator_tick"],
            ["挂树 resync", "通过", "DyChangeEnable 用例"],
            ["recycle/中断/ECC", "未覆盖", "见 14.2"],
            ["文档含流程图 PNG", "通过", "docs/diagrams/fig01～fig09"],
        ],
    )
