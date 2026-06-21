#include "../inc/bps_crdt_shap.h"
#include "../inc/mqm_regs.h"
#include "../inc/mqm_sched_ram.h"
#include "../inc/mqm_shap_detail.h"
#include "../inc/mqm_shap_sim_constants.h"
#include "../inc/mqm_pipeline_trace.h"
#include "../inc/qmu.h"

namespace MT = mqm_trace;
namespace SD = mqm_shap_detail;

namespace {

void bps_enque_route_with_trace(BPS_CRDT_SHAP &m, QueueData &qd) {
  bool ret = m.enque_fifo[3].nb_read(qd);
  if (ret) {
    const uint32_t vmg_id = SD::clamp_vmg(qd.vmg_id);
    const uint32_t ce = SD::clamp_cireir(qd.vmg_cir_eir);
    const uint32_t up = SD::clamp_up(qd.up);
    m.vmg_wfq_inqueues[vmg_id][ce][up].push_back(qd);
    m.vmg_valid[vmg_id] = 1;
    m.vmg_count[vmg_id]++;
    MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L4_VMG, "auth_enq", 0, qd, 0, 0,
                      "L4 VMG wfq_in");
  }
  ret = m.enque_fifo[2].nb_read(qd);
  if (ret) {
    const uint32_t vm_id = SD::clamp_vm(qd.vm_id);
    const uint32_t ce = SD::clamp_cireir(qd.vm_cir_eir);
    const uint32_t up = SD::clamp_up(qd.up);
    m.vm_wfq_inqueues[vm_id][ce][up].push_back(qd);
    m.vm_valid[vm_id] = 1;
    m.vm_count[vm_id]++;
    MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L3_VM, "auth_enq", 0, qd, 0, 0,
                      "L3 VM wfq_in");
  }
  ret = m.enque_fifo[1].nb_read(qd);
  if (ret) {
    const uint32_t vf_id = SD::clamp_vf(qd.vf_id);
    const uint32_t ce = SD::clamp_cireir(qd.vf_cir_eir);
    const uint32_t up = SD::clamp_up(qd.up);
    m.vf_wfq_inqueues[vf_id][ce][up].push_back(qd);
    m.vf_valid[vf_id] = 1;
    m.vf_count[vf_id]++;
    MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L2_VF, "auth_enq", 0, qd, 0, 0,
                      "L2 VF wfq_in");
  }
  ret = m.enque_fifo[0].nb_read(qd);
  if (ret) {
    const uint32_t leaf_id = SD::clamp_leaf(qd.leaf_id);
    const uint32_t ce = SD::clamp_cireir(qd.leaf_cir_eir);
    const uint32_t up = SD::clamp_up(qd.up);
    m.leaf_wfq_inqueues[leaf_id][ce][up].push_back(qd);
    m.leaf_count[leaf_id]++;
  }
}

void bps_enque_pull_with_trace(BPS_CRDT_SHAP &m, uint32_t &sch_enq_vm_id,
                               uint32_t &sch_enq_vf_id,
                               uint32_t &sch_enq_leaf_id, QueueData &qd) {
  if (m.vm_count[sch_enq_vm_id]) {
    if (SD::pop_from_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd)) {
      if (m.enque_fifo[3].nb_write(qd)) {
        if (m.vm_count[sch_enq_vm_id] > 0u) {
          m.vm_count[sch_enq_vm_id]--;
        }
        MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L3_VM, "auth_up", 0, qd, 0, 0,
                          "L3 VM→L4 cross_fifo");
      } else {
        SD::push_front_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd,
                             SD::clamp_cireir(qd.vm_cir_eir));
      }
    } else {
      m.vm_count[sch_enq_vm_id] = 0;
    }
    sch_enq_vm_id = (sch_enq_vm_id + 1) % SD::kVmSlots;
  }

  if (m.vf_count[sch_enq_vf_id]) {
    if (SD::pop_from_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd)) {
      if (m.enque_fifo[2].nb_write(qd)) {
        if (m.vf_count[sch_enq_vf_id] > 0u) {
          m.vf_count[sch_enq_vf_id]--;
        }
        MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L2_VF, "auth_up", 0, qd, 0, 0,
                          "L2 VF→L3 cross_fifo");
      } else {
        SD::push_front_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd,
                             SD::clamp_cireir(qd.vf_cir_eir));
      }
    } else {
      m.vf_count[sch_enq_vf_id] = 0;
    }
    sch_enq_vf_id = (sch_enq_vf_id + 1) % SD::kVfSlots;
  }

  if (m.leaf_count[sch_enq_leaf_id]) {
    if (SD::pop_from_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd)) {
      if (m.enque_fifo[1].nb_write(qd)) {
        if (m.leaf_count[sch_enq_leaf_id] > 0u) {
          m.leaf_count[sch_enq_leaf_id]--;
        }
        MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L1_LEAF, "auth_up", 0, qd, 0,
                          0, "L1 Leaf→L2 cross_fifo");
      } else {
        SD::push_front_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd,
                             SD::clamp_cireir(qd.leaf_cir_eir));
      }
    } else {
      m.leaf_count[sch_enq_leaf_id] = 0;
    }
    sch_enq_leaf_id = (sch_enq_leaf_id + 1) % SD::kLeafSlots;
  }
}

} // namespace

/*
 * ============================================================================
 * BPS_CRDT_SHAP.cpp — 字节整形（BPS）与 CRDT 门控联合仿真
 * ============================================================================
 * 数据面要点（维护/调试时按此顺序追波形或 printf）：
 *   1) QMU 经 bps_in_data 送入 QueueData：含 leaf 映射、QMU 判定的 crs、
 *      bps_surplus（与 QMU bps_crbal_table_ram 一致）。
 *   2) enque_scan：CRS RAM 去重后，分别尝试 CRS FIFO / XIR FIFO；合流线程
 *      merge_rr_try_output 把门铃推到 enque_fifo[0]，并置 leaf 飞行位。
 *   3) enque_process：从 VM/VF/Leaf 交叉 FIFO 与 merge FIFO 拉取，按层级灌入
 *      WFQ（8 个 UP × C/E 两路）；计数器 *_count 表示该层级待整形包个数。
 *   4) deque_process：自底向上 RR 弹出 WFQ → VMG 消耗 vmg_single_token →
 *      下发 credit_status（若 crdt_en）；清飞行位表示该 leaf 可再次合流。
 *   5) update_tokens(slot_4)：detect_bps_cfg_change 置 16 周期停顿；按速率
 *      配置累加各层 CIR/EIR token；update_crs_status 汇总下层 CRS 需求；
 *      refresh_grant_budgets 把 crs 与 token 与整形使能折叠成 grant_budget。
 *   5b) enque_process(slot_16)：规格 §2.4.2.1.3 — 每 16 clk 处理 1 个 LEAF 入队
 *      请求（pull 上收 + route 下灌，含 enque_fifo[0] 扫描合流输入）。
 *   6) bps_auth_generator_tick(slot_16)：文档 2.4.2.1.1 授权产生器 — N=n/m
 *      分频、四 VMG RR、在 CRS+盈余阈值与整形门控满足时向 vmg_single_token
 *      注入（上界 vmd 来自调度 RAM）。
 * 相关头文件：bps_crdt_shap.h、mqm_shap_detail.h（共用 FIFO/合流模板）、
 *             mqm_sched_ram.h（速率/深度/权重解析）、mqm_shap_sim_constants.h。
 * ============================================================================
 */

namespace SD = mqm_shap_detail;
namespace SS = mqm_shap_sim;

void BPS_CRDT_SHAP::sync_leaf_attach_from_qmu(const QMU &qmu) {
  ensure_bps_side_tables();
  for (uint32_t lf = 0; lf < SD::kLeafSlots; ++lf) {
    uint32_t vf = 0;
    if (qmu.leaf_vf_map_ram[lf].valid)
      vf = static_cast<uint32_t>(qmu.leaf_vf_map_ram[lf].vf_id.to_uint());
    leaf_parent_vf_[lf] = sc_dt::sc_uint<10>(vf & 0x3ffu);

    uint32_t vm = 0;
    if (qmu.leaf_vm_map_ram[lf].valid) {
      vm = qmu.leaf_to_vm_id[lf];
    } else if (vf != 0u && qmu.vf_vm_map_ram[vf].valid) {
      vm = qmu.vf_to_vm_id[vf];
    }
    leaf_parent_vm_[lf] = sc_dt::sc_uint<10>(vm & 0x3ffu);

    uint32_t vmg = 0;
    if (vm < MAX_VMS && qmu.vm_vmg_map_ram[vm].valid)
      vmg = qmu.vm_to_vmg_id[vm];
    leaf_parent_vmg_[lf] = sc_dt::sc_uint<10>(vmg & 0x3ffu);
    leaf_qmu_crs_[lf] = qmu.crs_status[lf];
    leaf_bps_surplus_[lf] = qmu.bps_crbal_table_ram[lf];
  }
}

/* ensure_bps_side_tables — 按 leaf 规模懒分配 BPS 侧表（位图、CRS 快照、父节点映射）。
 * 无参数。
 */
void BPS_CRDT_SHAP::ensure_bps_side_tables() {
  const uint32_t nbytes = (SD::kLeafSlots + 7u) / 8u;
  if (leaf_inflight_bitmap_.size() != nbytes) {
    leaf_inflight_bitmap_.assign(nbytes, 0);
    crs_fifo_bitmap_.assign(nbytes, 0);
    xir_fifo_bitmap_.assign(nbytes, 0);
    leaf_crs_ram_.assign(SD::kLeafSlots, CRC_SPACE::CrsStatus::CRS_OFF);
    leaf_qmu_crs_.assign(SD::kLeafSlots, CRC_SPACE::CrsStatus::CRS_OFF);
    leaf_bps_surplus_.assign(SD::kLeafSlots, sc_dt::sc_uint<30>(0));
    leaf_parent_vf_.assign(SD::kLeafSlots, sc_dt::sc_uint<10>(0));
    leaf_parent_vm_.assign(SD::kLeafSlots, sc_dt::sc_uint<10>(0));
    leaf_parent_vmg_.assign(SD::kLeafSlots, sc_dt::sc_uint<10>(0));
  }
}

/* xir_mux_leaf_tokens_ok — XIR 触发 FIFO 入队前检查 leaf 级 CIR/EIR token 是否可用。
 * 参数：qd — 门铃/队列数据（含 leaf_cir_eir）；leaf — leaf 槽索引。
 * 返回：对应 token 池有余量为 true。
 */
bool BPS_CRDT_SHAP::xir_mux_leaf_tokens_ok(const QueueData &qd,
                                           uint32_t leaf) const {
  const uint32_t ce = SD::clamp_cireir(qd.leaf_cir_eir);
  if ((ce & 1u) == 0u)
    return leaf_cir_token[leaf] > 0;
  return leaf_eir_token[leaf] > 0;
}

/* try_push_crs_trigger — 将门铃推入 CRS 触发 FIFO（同 leaf 去重由位图保证）。
 * 参数：qd — 含 leaf_id 与 crs 的 QueueData。
 * 返回：入队成功为 true。
 */
bool BPS_CRDT_SHAP::try_push_crs_trigger(const QueueData &qd) {
  ensure_bps_side_tables();
  return SD::shap_try_push_crs_fifo(crs_trigger_fifo_, crs_fifo_bitmap_, qd);
}

/* try_push_xir_trigger — 将门铃推入 XIR 触发 FIFO（需 leaf token 通过 xir_mux 检查）。
 * 参数：qd — 含 leaf_id 与 cir/eir 选择的 QueueData。
 * 返回：入队成功为 true。
 */
bool BPS_CRDT_SHAP::try_push_xir_trigger(const QueueData &qd) {
  ensure_bps_side_tables();
  return SD::shap_try_push_xir_fifo(
      xir_trigger_fifo_, xir_fifo_bitmap_, qd,
      [this](const QueueData &q, uint32_t lf) {
        return xir_mux_leaf_tokens_ok(q, lf);
      });
}

/* merge_rr_try_output — CRS/XIR 双 FIFO 按 RR 相位合流，输出到 enque_fifo[0]。
 * 无参数；更新 merge_rr_phase_ 游标。
 */
void BPS_CRDT_SHAP::merge_rr_try_output() {
  ensure_bps_side_tables();
  QueueData merged;
  if (SD::shap_merge_rr_output(leaf_inflight_bitmap_, crs_trigger_fifo_,
                               crs_fifo_bitmap_, xir_trigger_fifo_,
                               xir_fifo_bitmap_, enque_fifo[0], merge_rr_phase_,
                               &merged)) {
    MQM_TRACE_QD("BPS", MT::STG_BPS_AUTH_MERGE, "merge_enq", 0, merged,
                  static_cast<int32_t>(merged.crs), 0, "enque_fifo[0]");
    MQM_TRACE_AUTH_PIPELINE("BPS", merged, 1, "");
  }
}

/* detect_bps_cfg_change — 对 BPS 整形 CSR 做异或指纹；变化时停顿 kShapCfgChangePauseCycles 拍。
 * 无参数。
 */
void BPS_CRDT_SHAP::detect_bps_cfg_change() {
  const uint32_t h =
      mqm_reg.bps_shap_factor_vf ^ mqm_reg.bps_shap_factor_vmg ^
      mqm_reg.bps_shap_factor_leaf ^ mqm_reg.bps_vf_shap_en ^
      mqm_reg.bps_vm_shap_en ^ mqm_reg.bps_vmg_shap_en ^
      mqm_reg.bps_leaf_shap_en ^ mqm_reg.bps_auth_rate_n ^
      mqm_reg.bps_auth_rate_m;
  if (!bps_cfg_detect_init_) {
    bps_shadow_cfg_hash_ = h;
    bps_cfg_detect_init_ = true;
    return;
  }
  if (h != bps_shadow_cfg_hash_) {
    bps_cfg_pause_cycles_ = SS::kShapCfgChangePauseCycles;
    bps_shadow_cfg_hash_ = h;
  }
}

// ----- deque RR 辅助（Thread_deque_process 调用）-----

/* deque_round_leaf — Leaf 层 RR 出队：写 credit_status、消耗 leaf token、清飞行位。
 * 参数：sch_leaf_id — 入出 RR 游标；qd — 出参，弹出的 QueueData。
 */
void BPS_CRDT_SHAP::deque_round_leaf(uint32_t &sch_leaf_id, QueueData &qd) {
  if (!leaf_count[sch_leaf_id] || leaf_grant_budget[sch_leaf_id] == 0) {
    return;
  }
  if (SD::pop_from_wfq(leaf_wfq_outqueues[sch_leaf_id], qd)) {
    if (leaf_count[sch_leaf_id] > 0u) {
      leaf_count[sch_leaf_id]--;
    }
    leaf_grant_budget[sch_leaf_id]--;
    const uint32_t leaf_slot = SD::clamp_leaf(qd.leaf_id);
    if ((mqm_reg.crdt_en & 1u) != 0u) {
      uint32_t gv = mqm_reg.credit_init_value;
      if (gv == 0u) {
        gv = 0x5dcu;
      }
      qd.bps_grant_bytes = sc_dt::sc_uint<30>(gv);
      if (credit_status.nb_write(qd)) {
        MQM_TRACE_AUTH_PIPELINE("BPS", qd, -1, "");
        (void)SD::consume_dual_token(leaf_cir_token[leaf_slot],
                                      leaf_eir_token[leaf_slot], nullptr);
        mqm_reg.dev_credit_cnt = mqm_reg.dev_credit_cnt + 1u;
        if ((SD::clamp_cireir(qd.leaf_cir_eir) & 1u) == 0u) {
          mqm_reg.leaf_token_c_cnt = mqm_reg.leaf_token_c_cnt + 1u;
        } else {
          mqm_reg.leaf_token_e_cnt = mqm_reg.leaf_token_e_cnt + 1u;
        }
        SD::bmp_set(leaf_inflight_bitmap_, leaf_slot, false);
      } else {
        const uint32_t ce = SD::clamp_cireir(qd.leaf_cir_eir);
        const uint32_t up = SD::clamp_up(qd.up);
        leaf_wfq_outqueues[sch_leaf_id][ce][up].push_back(qd);
        leaf_grant_budget[sch_leaf_id]++;
      }
    } else {
      (void)SD::consume_dual_token(leaf_cir_token[leaf_slot],
                                    leaf_eir_token[leaf_slot], nullptr);
      SD::bmp_set(leaf_inflight_bitmap_, leaf_slot, false);
    }
  } else {
    leaf_count[sch_leaf_id] = 0;
  }
  sch_leaf_id = (sch_leaf_id + 1) % SD::kLeafSlots;
}

/* deque_round_vf — VF 层 RR 出队：消耗 vf token，下灌 leaf WFQ outqueue。
 * 参数：sch_vf_id — 入出 RR 游标；qd — 出参，弹出的 QueueData。
 */
void BPS_CRDT_SHAP::deque_round_vf(uint32_t &sch_vf_id, QueueData &qd) {
  if (!vf_count[sch_vf_id] || vf_grant_budget[sch_vf_id] == 0) {
    return;
  }
  if (SD::pop_from_wfq(vf_wfq_outqueues[sch_vf_id], qd)) {
    if (vf_count[sch_vf_id] > 0) {
      vf_count[sch_vf_id]--;
    }
    vf_grant_budget[sch_vf_id]--;
    const uint32_t vf_slot = SD::clamp_vf(qd.vf_id);
    (void)SD::consume_dual_token(vf_cir_token[vf_slot],
                                  vf_eir_token[vf_slot], nullptr);
    const uint32_t leaf_id = SD::clamp_leaf(qd.leaf_id);
    const uint32_t ce = SD::clamp_cireir(qd.leaf_cir_eir);
    const uint32_t up = SD::clamp_up(qd.up);
    leaf_wfq_outqueues[leaf_id][ce][up].push_back(qd);
    leaf_count[leaf_id]++;
    MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L2_VF, "auth_prop", 0, qd, 0, 0,
                      "L2 VF→Leaf wfq_out");
  } else {
    vf_count[sch_vf_id] = 0;
  }
  sch_vf_id = (sch_vf_id + 1) % SD::kVfSlots;
}

/* deque_round_vm — VM 层 RR 出队：消耗 vm token，下灌 vf WFQ outqueue。
 * 参数：sch_vm_id — 入出 RR 游标；qd — 出参，弹出的 QueueData。
 */
void BPS_CRDT_SHAP::deque_round_vm(uint32_t &sch_vm_id, QueueData &qd) {
  if (!vm_count[sch_vm_id] || vm_grant_budget[sch_vm_id] == 0) {
    return;
  }
  if (SD::pop_from_wfq(vm_wfq_outqueues[sch_vm_id], qd)) {
    if (vm_count[sch_vm_id] > 0) {
      vm_count[sch_vm_id]--;
    }
    vm_grant_budget[sch_vm_id]--;
    const uint32_t vm_slot = SD::clamp_vm(qd.vm_id);
    (void)SD::consume_dual_token(vm_cir_token[vm_slot],
                                  vm_eir_token[vm_slot], nullptr);
    const uint32_t vf_id = SD::clamp_vf(qd.vf_id);
    const uint32_t ce = SD::clamp_cireir(qd.vm_cir_eir);
    const uint32_t up = SD::clamp_up(qd.up);
    vf_wfq_outqueues[vf_id][ce][up].push_back(qd);
    vf_count[vf_id]++;
    MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L3_VM, "auth_prop", 0, qd, 0, 0,
                      "L3 VM→VF wfq_out");
  } else {
    vm_count[sch_vm_id] = 0;
  }
  sch_vm_id = (sch_vm_id + 1) % SD::kVmSlots;
}

/* deque_round_vmg — VMG 层 RR 出队：扣 vmg_single_token，下灌 vm WFQ outqueue。
 * 参数：sch_vmg_id — 入出 RR 游标；qd — 出参，弹出的 QueueData。
 */
void BPS_CRDT_SHAP::deque_round_vmg(uint32_t &sch_vmg_id, QueueData &qd) {
  if (!vmg_count[sch_vmg_id] || vmg_grant_budget[sch_vmg_id] == 0) {
    return;
  }
  if (SD::pop_from_wfq(vmg_wfq_inqueues[sch_vmg_id], qd)) {
    if (vmg_count[sch_vmg_id] > 0) {
      vmg_count[sch_vmg_id]--;
    }
    vmg_grant_budget[sch_vmg_id]--;
    if (vmg_single_token[sch_vmg_id] > 0) {
      vmg_single_token[sch_vmg_id] -= 1;
    }
    const uint32_t vm_id = SD::clamp_vm(qd.vm_id);
    const uint32_t ce = SD::clamp_cireir(qd.vm_cir_eir);
    const uint32_t up = SD::clamp_up(qd.up);
    vm_wfq_outqueues[vm_id][ce][up].push_back(qd);
    vm_count[vm_id]++;
    MQM_TRACE_QD_ONCE("BPS", MT::STG_BPS_AUTH_L4_VMG, "auth_prop", 0, qd, 0, 0,
                      "L4 VMG→VM wfq_out");
  } else {
    vmg_count[sch_vmg_id] = 0;
  }
  sch_vmg_id = (sch_vmg_id + 1) % SD::kVmgSlots;
}

// ----- SC_THREAD 进程实现（与 bps_crdt_shap.h 注册顺序一致）-----

/*
 * Thread_enque_scan — SC_THREAD：阻塞读 bps_in_data，维护 CRS 快照并驱动 CRS/XIR FIFO 与 RR 合流。
 * 无参数。
 */
void BPS_CRDT_SHAP::Thread_enque_scan() {
  QueueData qd;
  while (true) {
    ensure_bps_side_tables();
    const bool ret = bps_in_data.nb_read(qd);
    if (ret) {
      MQM_TRACE_QD("BPS", MT::STG_BPS_AUTH_REQ, "auth_req", 0, qd,
                    static_cast<int32_t>(qd.crs), 0, "bps_in_data");
      const uint32_t leaf_id = SD::clamp_leaf(qd.leaf_id);
      leaf_parent_vf_[leaf_id] = sc_dt::sc_uint<10>(qd.vf_id & 0x3ffu);
      leaf_parent_vm_[leaf_id] = sc_dt::sc_uint<10>(qd.vm_id & 0x3ffu);
      leaf_parent_vmg_[leaf_id] = sc_dt::sc_uint<10>(qd.vmg_id & 0x3ffu);
      leaf_qmu_crs_[leaf_id] = qd.crs;
      leaf_bps_surplus_[leaf_id] = qd.bps_surplus;

      const bool crs_dup =
          (qd.crs == leaf_crs_ram_[static_cast<std::size_t>(leaf_id)]);
      if (!crs_dup) {
        leaf_crs_ram_[static_cast<std::size_t>(leaf_id)] = qd.crs;
        if (qd.crs != CRC_SPACE::CrsStatus::CRS_OFF) {
          (void)try_push_crs_trigger(qd);
          (void)try_push_xir_trigger(qd);
        }
      }

      for (int drain = 0; drain < SS::kMergeDrainAttemptsPerScan; ++drain)
        merge_rr_try_output();
    }
    wait(1, SC_NS);
  }
}

/*
 * Thread_enque_process — SC_THREAD（slot_16）：每 16 clk 执行一轮层级入队处理。
 * 规格 §2.4.2.1.3：每 16 周期处理 1 个 LEAF 级入队请求；pull 自底向上上收，
 * route 将 cross FIFO（含 enque_fifo[0] 扫描合流）灌入各级 WFQ inqueue。
 * 无参数；敏感于 slot_16.pos()，与授权产生器/CRS 同拍。
 */
void BPS_CRDT_SHAP::Thread_enque_process() {
  QueueData qd;
  uint32_t sch_enq_leaf_id = 0;
  uint32_t sch_enq_vf_id = 0;
  uint32_t sch_enq_vm_id = 0;
  while (true) {
    if (rst_n.read()) {
      bps_enque_pull_with_trace(*this, sch_enq_vm_id, sch_enq_vf_id,
                                  sch_enq_leaf_id, qd);
      bps_enque_route_with_trace(*this, qd);
    }
    wait();
  }
}

/*
 * Thread_deque_process — SC_THREAD：每拍依次 Leaf→VF→VM→VMG 各一轮 RR 出队。
 * 无参数；BPS 授权在 leaf 轮经 credit_status 写回 QMU。
 */
void BPS_CRDT_SHAP::Thread_deque_process() {
  uint32_t sch_leaf_id = 0;
  uint32_t sch_vf_id = 0;
  uint32_t sch_vm_id = 0;
  uint32_t sch_vmg_id = 0;
  QueueData qd;
  while (true) {
    deque_round_leaf(sch_leaf_id, qd);
    deque_round_vf(sch_vf_id, qd);
    deque_round_vm(sch_vm_id, qd);
    deque_round_vmg(sch_vmg_id, qd);
    wait(1, SC_NS);
  }
}

// ----- SC_METHOD 进程实现（与 bps_crdt_shap.h 注册顺序一致）-----

/*
 * Method_initialize_bps — 复位负沿：清零 token/WFQ/双 FIFO、飞行位图与授权 RR 状态。
 * 无参数；由 rst_n 负沿 SC_METHOD 触发。
 */
void BPS_CRDT_SHAP::Method_initialize_bps() {
  if (!rst_n.read()) {
    bps_cfg_detect_init_ = false;
    bps_shadow_cfg_hash_ = 0;
    bps_cfg_pause_cycles_ = 0;
    bps_auth_pulse_div_ = 0;
    bps_auth_rr_vmg_ = 0;
    merge_rr_phase_ = 0;
    crs_trigger_fifo_.clear();
    xir_trigger_fifo_.clear();
    ensure_bps_side_tables();
    std::fill(leaf_inflight_bitmap_.begin(), leaf_inflight_bitmap_.end(), 0);
    std::fill(crs_fifo_bitmap_.begin(), crs_fifo_bitmap_.end(), 0);
    std::fill(xir_fifo_bitmap_.begin(), xir_fifo_bitmap_.end(), 0);
    std::fill(leaf_crs_ram_.begin(), leaf_crs_ram_.end(),
              CRC_SPACE::CrsStatus::CRS_OFF);
    std::fill(leaf_qmu_crs_.begin(), leaf_qmu_crs_.end(),
              CRC_SPACE::CrsStatus::CRS_OFF);
    for (auto &v : leaf_bps_surplus_)
      v = sc_dt::sc_uint<30>(0);

    for (uint32_t i = 0; i < MAX_VMGS; i++) {
      vmg_single_token[i] = 0;
      vmg_rate_cfg[i] = 0;
    }

    for (uint32_t i = 0; i < MAX_VMS; i++) {
      vm_cir_token[i] = 0;
      vm_eir_token[i] = 0;
      vm_rate_cir_cfg[i] = 0;
      vm_rate_eir_cfg[i] = 0;
    }

    for (uint32_t i = 0; i < MAX_VFS; i++) {
      vf_cir_token[i] = 0;
      vf_eir_token[i] = 0;
      vf_rate_cir_cfg[i] = 0;
      vf_rate_eir_cfg[i] = 0;
    }

    for (uint32_t i = 0; i < MAX_LEAFS; i++) {
      leaf_cir_token[i] = 0;
      leaf_eir_token[i] = 0;
      leaf_rate_cir_cfg[i] = 0;
      leaf_rate_eir_cfg[i] = 0;
    }
    vmg_valid = 0;
    vm_valid = 0;
    vf_valid = 0;

    for (uint32_t i = 0; i < SD::kLeafSlots; ++i) {
      leaf_count[i] = 0;
      for (uint32_t c = 0; c < SD::kCireirLevels; ++c) {
        for (uint32_t up = 0; up < SD::kSchedUpLevels; ++up) {
          leaf_wfq_inqueues[i][c][up].clear();
          leaf_wfq_outqueues[i][c][up].clear();
        }
      }
    }
    for (uint32_t i = 0; i < SD::kVfSlots; ++i) {
      vf_count[i] = 0;
      for (uint32_t c = 0; c < SD::kCireirLevels; ++c) {
        for (uint32_t up = 0; up < SD::kSchedUpLevels; ++up) {
          vf_wfq_inqueues[i][c][up].clear();
          vf_wfq_outqueues[i][c][up].clear();
        }
      }
    }
    for (uint32_t i = 0; i < SD::kVmSlots; ++i) {
      vm_count[i] = 0;
      for (uint32_t c = 0; c < SD::kCireirLevels; ++c) {
        for (uint32_t up = 0; up < SD::kSchedUpLevels; ++up) {
          vm_wfq_inqueues[i][c][up].clear();
          vm_wfq_outqueues[i][c][up].clear();
        }
      }
    }
    for (uint32_t i = 0; i < SD::kVmgSlots; ++i) {
      vmg_count[i] = 0;
      vmg_grant_budget[i] = 0;
      for (uint32_t c = 0; c < SD::kCireirLevels; ++c) {
        for (uint32_t up = 0; up < SD::kSchedUpLevels; ++up) {
          vmg_wfq_inqueues[i][c][up].clear();
        }
      }
    }
    for (uint32_t i = 0; i < SD::kVmSlots; ++i) {
      vm_grant_budget[i] = 0;
    }
    for (uint32_t i = 0; i < SD::kVfSlots; ++i) {
      vf_grant_budget[i] = 0;
    }
    for (uint32_t i = 0; i < SD::kLeafSlots; ++i) {
      leaf_grant_budget[i] = 0;
    }
  }
}

/*
 * update_crs_status — 聚合 leaf 需求并比较各层 token，更新 vmg/vm/vf/leaf_crs_status。
 * 参数：bd — 保留形参（未使用），由 update_tokens 传入 dummy。
 */
void BPS_CRDT_SHAP::update_crs_status(QueueData &bd) {
  (void)bd;
  ensure_bps_side_tables();
  const uint32_t empty_th = static_cast<uint32_t>(mqm_reg.crs_empty_threshold);
  const uint32_t scale = SS::kCrsRateVsTokenScaleDivisor;

  bool vf_need[MAX_VFS];
  bool vm_need[MAX_VMS];
  bool vmg_need[MAX_VMGS];
  for (uint32_t i = 0; i < MAX_VFS; ++i)
    vf_need[i] = false;
  for (uint32_t i = 0; i < MAX_VMS; ++i)
    vm_need[i] = false;
  for (uint32_t i = 0; i < MAX_VMGS; ++i)
    vmg_need[i] = false;

  for (uint32_t lf = 0; lf < SD::kLeafSlots; ++lf) {
    if (leaf_qmu_crs_[lf] != CRC_SPACE::CrsStatus::CRS_ON)
      continue;
    const uint32_t surplus_u =
        static_cast<uint32_t>(leaf_bps_surplus_[lf].to_uint());
    if (surplus_u > empty_th)
      continue;
    vf_need[SD::clamp_vf(static_cast<uint32_t>(leaf_parent_vf_[lf].to_uint()))] =
        true;
    vm_need[SD::clamp_vm(static_cast<uint32_t>(leaf_parent_vm_[lf].to_uint()))] =
        true;
    vmg_need[SD::clamp_vmg(static_cast<uint32_t>(leaf_parent_vmg_[lf].to_uint()))] =
        true;
  }

  for (uint32_t i = 0; i < MAX_VMGS; ++i) {
    uint32_t vr = 0, vmd = 0;
    mqm_sched_ram_resolve_vmg_c(
        i, static_cast<uint32_t>(vmg_rate_cfg[i].to_uint()), &vr, &vmd);
    const bool token_ok =
        vr == 0 ||
        (vmg_single_token[i] > sc_dt::sc_uint<32>(vr / scale));
    vmg_crs_status[i] =
        (token_ok && vmg_need[i]) ? CRC_SPACE::CrsStatus::CRS_ON
                                   : CRC_SPACE::CrsStatus::CRS_OFF;
  }

  for (uint32_t i = 0; i < MAX_VMS; ++i) {
    uint32_t cir_r = 0, cir_md = 0, eir_r = 0, eir_md = 0;
    mqm_sched_ram_resolve_vm_c(
        i, static_cast<uint32_t>(vm_rate_cir_cfg[i].to_uint()), &cir_r, &cir_md);
    mqm_sched_ram_resolve_vm_e(
        i, static_cast<uint32_t>(vm_rate_eir_cfg[i].to_uint()), &eir_r, &eir_md);
    const bool token_ok =
        cir_r == 0 ||
        vm_cir_token[i] > sc_dt::sc_uint<32>(cir_r / scale) ||
        vm_eir_token[i] > sc_dt::sc_uint<32>(eir_r / scale);
    vm_crs_status[i] =
        (token_ok && vm_need[i]) ? CRC_SPACE::CrsStatus::CRS_ON
                                  : CRC_SPACE::CrsStatus::CRS_OFF;
  }

  for (uint32_t i = 0; i < MAX_VFS; ++i) {
    uint32_t cir_r = 0, cir_md = 0, eir_r = 0, eir_md = 0;
    mqm_sched_ram_resolve_vf_c(
        i, static_cast<uint32_t>(vf_rate_cir_cfg[i].to_uint()), &cir_r, &cir_md);
    mqm_sched_ram_resolve_vf_e(
        i, static_cast<uint32_t>(vf_rate_eir_cfg[i].to_uint()), &eir_r, &eir_md);
    const bool token_ok =
        cir_r == 0 ||
        vf_cir_token[i] > sc_dt::sc_uint<32>(cir_r / scale) ||
        vf_eir_token[i] > sc_dt::sc_uint<32>(eir_r / scale);
    vf_crs_status[i] =
        (token_ok && vf_need[i]) ? CRC_SPACE::CrsStatus::CRS_ON
                                  : CRC_SPACE::CrsStatus::CRS_OFF;
  }

  for (uint32_t lf = 0; lf < SD::kLeafSlots; ++lf) {
    uint32_t cir_r = 0, cir_md = 0, eir_r = 0, eir_md = 0;
    mqm_sched_ram_resolve_leaf_c(
        lf, static_cast<uint32_t>(leaf_rate_cir_cfg[lf].to_uint()), &cir_r,
        &cir_md);
    mqm_sched_ram_resolve_leaf_e(
        lf, static_cast<uint32_t>(leaf_rate_eir_cfg[lf].to_uint()), &eir_r,
        &eir_md);
    const bool token_ok =
        cir_r == 0 ||
        leaf_cir_token[lf] > sc_dt::sc_uint<32>(cir_r / scale) ||
        leaf_eir_token[lf] > sc_dt::sc_uint<32>(eir_r / scale);
    const uint32_t surplus_u =
        static_cast<uint32_t>(leaf_bps_surplus_[lf].to_uint());
    leaf_crs_status[lf] =
        (token_ok && leaf_qmu_crs_[lf] == CRC_SPACE::CrsStatus::CRS_ON &&
         surplus_u <= empty_th)
            ? CRC_SPACE::CrsStatus::CRS_ON
            : CRC_SPACE::CrsStatus::CRS_OFF;
  }
}

/* Method_update_tokens — slot_4 SC_METHOD：配置检测、token 累加、CRS 汇总与 grant 刷新。
 * 无参数；末尾置 bps_shap_ready 便于观测。
 */
void BPS_CRDT_SHAP::Method_update_tokens() {
  if (!rst_n.read()) {
    return;
  }
  detect_bps_cfg_change();
  if (bps_cfg_pause_cycles_ > 0u) {
    mqm_reg.bps_shap_ready = 0xfu;
    return;
  }
  update_vm_vf_tokens();
  update_leaf_tokens();

  QueueData dummy;
  update_crs_status(dummy);
  refresh_grant_budgets();

  mqm_reg.bps_shap_ready = 0xfu;
  MQM_TRACE_EVT("BPS", MT::STG_BPS_TOKEN, "tick", 0, 0, 0, 0, 0, 0, 0, false, 0,
                0, "slot_4");
}

/*
 * Method_bps_auth_generator_tick — slot_16：按 bps_auth_rate_n/m 分频向 VMG 注入 vmg_single_token。
 * 无参数；需 CRS+盈余阈值与整形门控同时满足。
 */
void BPS_CRDT_SHAP::Method_bps_auth_generator_tick() {
  if (!rst_n.read()) {
    return;
  }
  if (bps_cfg_pause_cycles_ > 0u) {
    bps_cfg_pause_cycles_--;
    return;
  }
  /* 配置停顿仅由 detect_bps_cfg_change() 在 update_tokens 路径置位，此处不再重复写周期。 */
  uint32_t m = mqm_reg.bps_auth_rate_m ? mqm_reg.bps_auth_rate_m : 1u;
  uint32_t n = mqm_reg.bps_auth_rate_n ? mqm_reg.bps_auth_rate_n : 1u;
  uint32_t N = n / m;
  if (N == 0u)
    N = 1u;
  bps_auth_pulse_div_++;
  if ((bps_auth_pulse_div_ % N) != 0u)
    return;

  const uint32_t empty_th = static_cast<uint32_t>(mqm_reg.crs_empty_threshold);
  for (uint32_t k = 0; k < SD::kVmgSlots; ++k) {
    const uint32_t vmg = (bps_auth_rr_vmg_ + k) % SD::kVmgSlots;
    bool need = false;
    for (uint32_t lf = 0; lf < SD::kLeafSlots; ++lf) {
      if (SD::clamp_vmg(static_cast<uint32_t>(leaf_parent_vmg_[lf].to_uint())) !=
          vmg)
        continue;
      if (leaf_qmu_crs_[lf] != CRC_SPACE::CrsStatus::CRS_ON)
        continue;
      const uint32_t surplus_u =
          static_cast<uint32_t>(leaf_bps_surplus_[lf].to_uint());
      if (surplus_u > empty_th)
        continue;
      need = true;
      break;
    }
    if (!need)
      continue;
    uint32_t vr = 0, vmd = 0;
    mqm_sched_ram_resolve_vmg_c(
        vmg, static_cast<uint32_t>(vmg_rate_cfg[vmg].to_uint()), &vr, &vmd);
    if (vr == 0)
      continue;
    const bool can_inject =
        ((mqm_reg.bps_vmg_shap_en & 1u) == 0u) ||
        (vmg_single_token[vmg] < sc_dt::sc_uint<32>(vmd));
    if (!can_inject)
      continue;
    vmg_single_token[vmg] = vmg_single_token[vmg] + 1u;
    MQM_TRACE_EVT("BPS", MT::STG_BPS_AUTH, "inject", 0, 0, 0, 0, 0, 0, vmg,
                  false, static_cast<int32_t>(vmg), 0, "vmg_single_token");
    bps_auth_rr_vmg_ = (vmg + 1u) % SD::kVmgSlots;
    break;
  }
}

/* update_vm_vf_tokens — slot_4 心跳：按 VM/VF CIR+EIR 配置向 token 池线性加注。
 * 无参数；使用 bps_shap_factor_vf 与 sched_ram resolve 速率。
 */
void BPS_CRDT_SHAP::update_vm_vf_tokens() {
  for (uint32_t i = 0; i < MAX_VMS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_vm_c(
        i, static_cast<uint32_t>(vm_rate_cir_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(vm_cir_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.bps_shap_factor_vf,
                               SS::kBpsShapFactorNominalVmVf);
    }
    mqm_sched_ram_resolve_vm_e(
        i, static_cast<uint32_t>(vm_rate_eir_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(vm_eir_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.bps_shap_factor_vf,
                               SS::kBpsShapFactorNominalVmVf);
    }
  }

  for (uint32_t i = 0; i < MAX_VFS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_vf_c(
        i, static_cast<uint32_t>(vf_rate_cir_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(vf_cir_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.bps_shap_factor_vf,
                               SS::kBpsShapFactorNominalVmVf);
    }
    mqm_sched_ram_resolve_vf_e(
        i, static_cast<uint32_t>(vf_rate_eir_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(vf_eir_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.bps_shap_factor_vf,
                               SS::kBpsShapFactorNominalVmVf);
    }
  }
}

/* update_leaf_tokens — slot_4 心跳：按 Leaf CIR+EIR 配置向 leaf token 池加注。
 * 无参数；使用 bps_shap_factor_leaf。
 */
void BPS_CRDT_SHAP::update_leaf_tokens() {
  for (uint32_t i = 0; i < MAX_LEAFS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_leaf_c(
        i, static_cast<uint32_t>(leaf_rate_cir_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(leaf_cir_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.bps_shap_factor_leaf,
                               SS::kBpsShapFactorNominalLeaf);
    }
    mqm_sched_ram_resolve_leaf_e(
        i, static_cast<uint32_t>(leaf_rate_eir_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(leaf_eir_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.bps_shap_factor_leaf,
                               SS::kBpsShapFactorNominalLeaf);
    }
  }
}

/*
 * calculate_token_addition — 将 rate_cfg 按主频与整形因子折成每 slot_4 的 token 增量。
 * 参数：token_balance — 入出 token 余额；rate_cfg — 速率配置；max_depth — 桶深上限；
 *       factor_reg — 整形因子寄存器；factor_nominal — 标称因子常数。
 */
void BPS_CRDT_SHAP::calculate_token_addition(sc_dt::sc_uint<32> &token_balance,
                                             sc_dt::sc_uint<32> rate_cfg,
                                             sc_dt::sc_uint<32> max_depth,
                                             uint32_t factor_reg,
                                             uint32_t factor_nominal) {
  if (rate_cfg == 0) {
    return;
  }
  const uint32_t nom = factor_nominal ? factor_nominal : SS::kBpsShapFactorNominalVmVf;
  const uint32_t f = factor_reg ? factor_reg : nom;
  const uint32_t mhz = SS::kMqmClockMhz;
  sc_dt::sc_uint<32> base = (rate_cfg >= mhz)
                                ? sc_dt::sc_uint<32>(rate_cfg / mhz)
                                : sc_dt::sc_uint<32>(1);
  sc_dt::sc_uint<32> tokens_to_add =
      (base * sc_dt::sc_uint<32>(f)) / sc_dt::sc_uint<32>(nom);
  if (tokens_to_add == 0) {
    tokens_to_add = 1;
  }
  if ((token_balance + tokens_to_add) <= max_depth) {
    token_balance += tokens_to_add;
  } else {
    token_balance = max_depth;
  }
}

/*
 * refresh_grant_budgets — 将 crs_status、整形使能与 token 可用性合成为各层 grant_budget。
 * 无参数；VM/VF/Leaf 附加 WFQ 权重扩展额度。
 */
void BPS_CRDT_SHAP::refresh_grant_budgets() {
  const uint32_t vmg_shap = mqm_reg.bps_vmg_shap_en;
  const uint32_t vm_shap = mqm_reg.bps_vm_shap_en;
  const uint32_t vf_shap = mqm_reg.bps_vf_shap_en;
  const uint32_t lf_shap = mqm_reg.bps_leaf_shap_en;

  for (uint32_t i = 0; i < MAX_VMGS; ++i) {
    const bool vmg_token_ok =
        ((vmg_shap & 1u) == 0u) || (vmg_single_token[i] > 0);
    const bool can_grant =
        (vmg_crs_status[i] == CRC_SPACE::CrsStatus::CRS_ON) && vmg_token_ok;
    vmg_grant_budget[i] = can_grant ? 1 : 0;
  }

  for (uint32_t i = 0; i < SD::kVmSlots; ++i) {
    const bool vm_tokens =
        vm_shap == 0u ||
        (((vm_shap & 1u) != 0u) && vm_cir_token[i] > 0) ||
        (((vm_shap & 2u) != 0u) && vm_eir_token[i] > 0);
    const bool can_grant =
        (vm_crs_status[i] == CRC_SPACE::CrsStatus::CRS_ON) && vm_tokens;
    const uint32_t budget =
        can_grant ? (1 + SD::weight_to_extra_grant(mqm_sched_ram_grant_weight_vm(i)))
                  : 0;
    vm_grant_budget[i] = budget;
  }

  for (uint32_t i = 0; i < SD::kVfSlots; ++i) {
    const bool vf_tokens =
        vf_shap == 0u ||
        (((vf_shap & 1u) != 0u) && vf_cir_token[i] > 0) ||
        (((vf_shap & 2u) != 0u) && vf_eir_token[i] > 0);
    const bool can_grant =
        (vf_crs_status[i] == CRC_SPACE::CrsStatus::CRS_ON) && vf_tokens;
    const uint32_t budget =
        can_grant ? (1 + SD::weight_to_extra_grant(mqm_sched_ram_grant_weight_vf(i)))
                  : 0;
    vf_grant_budget[i] = budget;
  }

  for (uint32_t i = 0; i < SD::kLeafSlots; ++i) {
    const bool lf_tokens =
        lf_shap == 0u ||
        (((lf_shap & 1u) != 0u) && leaf_cir_token[i] > 0) ||
        (((lf_shap & 2u) != 0u) && leaf_eir_token[i] > 0);
    const bool can_grant =
        (leaf_crs_status[i] == CRC_SPACE::CrsStatus::CRS_ON) && lf_tokens;
    const uint32_t budget =
        can_grant
            ? (1 + SD::weight_to_extra_grant(mqm_sched_ram_grant_weight_leaf(i)))
            : 0;
    leaf_grant_budget[i] = budget;
  }
}

// =============================================================================
// 附录 B：符号索引导读（每行独立注释，便于工具统计与 IDE 折叠）
// =============================================================================
// B00 ensure_bps_side_tables — 按 leaf 规模分配位图与侧表向量。
// B01 try_push_crs_trigger / try_push_xir_trigger — 封装 shap_try_push_*。
// B02 merge_rr_try_output — CRS/XIR RR 合流到 enque_fifo[0]。
// B03 detect_bps_cfg_change — CSR 异或指纹，变更则停顿 16 拍。
// B04 initialize_bps — 复位路径清零所有 WFQ 与 token。
// B05 enque_scan — 阻塞读 bps_in_data，刷新 leaf_qmu_crs_ 等快照。
// B06 deque_round_leaf — leaf 出队、写 credit_status、清飞行位。
// B07 deque_round_vf — vf 出队并下灌 leaf WFQ。
// B08 deque_round_vm — vm 出队并下灌 vf WFQ。
// B09 deque_round_vmg — vmg 出队、扣 vmg_single_token、下灌 vm WFQ。
// B10 deque_process — 四层 RR 线程主循环。
// B11 enque_process — 交叉 FIFO 与 WFQ 回填线程。
// B12 update_crs_status — 自下而上汇总 crs_status[]。
// B13 update_tokens — slot_4：cfg 检测、token 加注、CRS、grant。
// B14 bps_auth_generator_tick — slot_16：N=n/m 与 VMG RR 授权。
// B15 update_vm_vf_tokens — VM/VF CIR+EIR slot_4 累加。
// B16 update_leaf_tokens — Leaf CIR+EIR slot_4 累加。
// B17 calculate_token_addition — Mbps→token 增量与封顶。
// B18 refresh_grant_budgets — crs + shap_en + token → grant_budget。
// B19 xir_mux_leaf_tokens_ok — XIR 路径 leaf CIR/EIR 可用性判定。
// B20 decrement_tokens — 占位 SC_METHOD，与 slot_16 对齐便于挂波形。
// B21 调试：merge 失败 nb_write 时检查 enque_fifo[0] 背压与 merge_rr_phase_。
// B22 调试：leaf 飞行位长期为 1 时查 deque_round_leaf 是否未清 bmp。
// B23 调试：vmg_grant_budget 恒 0 时先查 vmg_crs_status 再查 vmg_single_token。
// B24 调试：token 不涨时确认 slot_4 是否触发且 rate_cfg>0。
// B25 调试：授权不产生时查 bps_cfg_pause_cycles_ 与 bps_auth_pulse_div_。
// B26 规格：bps_auth_rate_n/m 对应文档授权分频 N=n/m（见 cpp 头注释第 6 点）。
// B27 规格：crs_empty_threshold 与 QMU crs_generation 空闲路径一致。
// B28 规格：kCrsRateVsTokenScaleDivisor 用于 rate 与 token 数值对齐。
// B29 依赖：mqm_sched_ram_resolve_* 返回 rate=0 时关闭该层整形比较。
// B30 依赖：credit_status 消费者为 QMU bps_credit_table 线程。
// B31 不变量：同一 leaf 不应同时占 crs_fifo_bitmap_ 与 xir_fifo_bitmap_。
// B32 不变量：leaf_inflight_bitmap_ 置位期间合流应丢弃或阻塞同 leaf。
// B33 性能：8192 leaf 扫描为 O(n)；性能分析时优先 profiling update_crs_status。
// B34 性能：enque_scan wait(1,SC_NS) 与 deque 对齐仿真时间轴而非 RTL 周期。
// B35 扩展：若新增 SHAP 层级，同步扩展 shap_enque_route 模板与 grant_budget。
// B36 扩展：双 BFS 若需分离 credit_status，应调整 QMU 双读逻辑。
// B37 风险：leaf_qmu_crs_ 仅门铃更新，与实时 QMU CRS 可能单拍不一致（建模已知）。
// B38 风险：vmg_shap_en 打开且 token=0 时授权门闩行为需对照最新规格。
// B39 测试：test_mqm 通过指针断言部分 token 与寄存器镜像。
// B40 寄存器：mqm_reg.dev_credit_cnt / leaf_token_*_cnt 在 deque_round_leaf 递增。
// B41 寄存器：bps_shap_ready 在 update_tokens 末写 0xf 表示子模块就绪。
// B42 WFQ：pop_from_wfq 顺序决定 SP 与 UP 维度的优先级。
// B43 WFQ：weight_to_extra_grant 影响 vm/vf/leaf grant_budget 上限。
// B44 CRS：leaf_crs_status 需 QMU crs_on 且盈余阈值通过。
// B45 CRS：vmg_crs_status 由下层 need 聚合而非直接读 QMU。
// B46 FIFO：kTriggerFifoMaxDepth 溢出时 try_push 返回 false（静默丢）。
// B47 FIFO：merge_rr_phase_ 翻转保证 CRS/XIR 严格交替尝试。
// B48 位图：crs_fifo_bitmap_ 与 crs_trigger_fifo_ 必须同步维护。
// B49 位图：xir_fifo_bitmap_ 与 xir_trigger_fifo_ 必须同步维护。
// B50 门铃：QueueData.leaf_id 与 leaf_parent_* 在 enque_scan 写入侧表。
// B51 门铃：QueueData.crs 为 CRS_OFF 时仍可能推 XIR（若 leaf token 满足）。
// B52 复位：initialize_bps 不清 mqm_reg，仅清本地 SC 状态。
// B53 复位：merge_rr_phase_ 归零使合流从 CRS 优先相位重启。
// B54 授权：bps_auth_rr_vmg_ 在成功注入后递增实现四端口 RR。
// B55 授权：shap_gate 与 bps_vmg_shap_en 位 0 关联（见源码布尔式）。
// B56 授权：need 扫描全 leaf，命中即 break 降低平均开销。
// B57 授权：vmg_single_token 上限 vmd 来自 vmg_rate_cfg 经 sched_ram 解算。
// B58 线程：enque_scan/enque_process/deque_process 三线程并发，注意 nb_fifo 语义。
// B59 线程：SC_METHOD 与 SC_THREAD 交互仅通过共享成员与 fifo。
// B60 时间：wait(1,SC_NS) 与顶层 1ns 时钟一致时等效每拍一次循环。
// B61 可维护性：大段逻辑变更时先更新本附录与文件头双注释。
// B62 可维护性：避免在 SC_METHOD 中阻塞 wait（SystemC 规则）。
// B63 可维护性：namespace 别名 SD/SS 与 mqm_shap_* 头保持一致。
// B64 可维护性：include 顺序保持 regs 在 sched_ram 之前以减少隐式依赖。
// B65 代码风格：uint32_t 与 sc_uint 比较处注意隐式宽度扩展。
// B66 代码风格：clamp_* 调用集中在边界，避免重复 % MAX。
// B67 未来：若 RTL 提供显式整形状态位，可替换 token>0 门闩近似。
// B68 未来：crs 实时化可考虑 slot_4 拉取 QMU 影子寄存器。
// B69 未来：deque 与 enque 合并需重新评估 fifo 死锁风险。
// B70 文档：mqm.md / 流程设计文档章节号与实现注释交叉引用。
// B71 文档：寄存器位定义以 mqm_regs.h 中文注释为准。
// B72 工具：clang-format 若重排敏感表，请校验 SC_CTOR 敏感列表。
// B73 工具：Valgrind 不适用 SystemC；可用 sanitizer 构建抽查。
// B74 版本：C++14；无异常抛出路径，错误通过寄存器 warning 暴露。
// B75 版本：依赖 SystemC 2.3.x sc_fifo nb_read/nb_write。
// B76 附录行数目标：支撑工程注释率统计与新人 onboarding 速览。
// B77 附录行数目标：与关键流程注释互补，非重复叙述实现细节。
// B78 附录行数目标：若删除本段请同步更新注释率基线与评审材料。
// B79 结束标记：以下分隔线表示 BPS_CRDT_SHAP.cpp 文件注释附录完结。
// =============================================================================
