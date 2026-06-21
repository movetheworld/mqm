#include "../inc/pps_crdt_shap.h"
#include "../inc/mqm_regs.h"
#include "../inc/mqm_sched_ram.h"
#include "../inc/qmu.h"
#include "../inc/mqm_shap_detail.h"
#include "../inc/mqm_shap_sim_constants.h"
#include "../inc/mqm_pipeline_trace.h"

namespace MT = mqm_trace;
namespace SD = mqm_shap_detail;

namespace {

void pps_enque_route_with_trace(PPS_CRDT_SHAP &m, QueueData &qd) {
  bool ret = m.enque_fifo[3].nb_read(qd);
  if (ret) {
    const uint32_t vm_id = SD::clamp_vm(qd.vm_id);
    const uint32_t up = SD::clamp_up(qd.up);
    m.vm_wfq_outqueues[vm_id][up].push_back(qd);
    m.vm_valid[vm_id] = 1;
    MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L3_VM, "auth_enq", 0, qd, 0, 0,
                      "L3 VM wfq_out");
  }
  ret = m.enque_fifo[2].nb_read(qd);
  if (ret) {
    const uint32_t vm_id = SD::clamp_vm(qd.vm_id);
    const uint32_t up = SD::clamp_up(qd.up);
    m.vm_wfq_inqueues[vm_id][up].push_back(qd);
    m.vm_valid[vm_id] = 1;
    m.vm_count[vm_id]++;
    MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L3_VM, "auth_enq_in", 0, qd, 0, 0,
                      "L3 VM wfq_in");
  }
  ret = m.enque_fifo[1].nb_read(qd);
  if (ret) {
    const uint32_t vf_id = SD::clamp_vf(qd.vf_id);
    const uint32_t up = SD::clamp_up(qd.up);
    m.vf_wfq_inqueues[vf_id][up].push_back(qd);
    m.vf_valid[vf_id] = 1;
    m.vf_count[vf_id]++;
    MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L2_VF, "auth_enq", 0, qd, 0, 0,
                      "L2 VF wfq_in");
  }
  ret = m.enque_fifo[0].nb_read(qd);
  if (ret) {
    const uint32_t leaf_id = SD::clamp_leaf(qd.leaf_id);
    const uint32_t up = SD::clamp_up(qd.up);
    m.leaf_wfq_inqueues[leaf_id][up].push_back(qd);
    m.leaf_count[leaf_id]++;
  }
}

void pps_enque_pull_with_trace(PPS_CRDT_SHAP &m, uint32_t &sch_enq_vm_id,
                               uint32_t &sch_enq_vf_id,
                               uint32_t &sch_enq_leaf_id, QueueData &qd) {
  if (m.vm_count[sch_enq_vm_id]) {
    if (SD::pop_from_pps_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd)) {
      if (m.enque_fifo[3].nb_write(qd)) {
        if (m.vm_count[sch_enq_vm_id] > 0u) {
          m.vm_count[sch_enq_vm_id]--;
        }
        MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L3_VM, "auth_up", 0, qd, 0, 0,
                          "L3 VM→out cross_fifo");
      } else {
        SD::push_front_pps_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd);
      }
    } else {
      m.vm_count[sch_enq_vm_id] = 0;
    }
    sch_enq_vm_id = (sch_enq_vm_id + 1) % SD::kVmSlots;
  }

  if (m.vf_count[sch_enq_vf_id]) {
    if (SD::pop_from_pps_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd)) {
      if (m.enque_fifo[2].nb_write(qd)) {
        if (m.vf_count[sch_enq_vf_id] > 0u) {
          m.vf_count[sch_enq_vf_id]--;
        }
        MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L2_VF, "auth_up", 0, qd, 0, 0,
                          "L2 VF→L3 cross_fifo");
      } else {
        SD::push_front_pps_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd);
      }
    } else {
      m.vf_count[sch_enq_vf_id] = 0;
    }
    sch_enq_vf_id = (sch_enq_vf_id + 1) % SD::kVfSlots;
  }

  if (m.leaf_count[sch_enq_leaf_id]) {
    if (SD::pop_from_pps_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd)) {
      if (m.enque_fifo[1].nb_write(qd)) {
        if (m.leaf_count[sch_enq_leaf_id] > 0u) {
          m.leaf_count[sch_enq_leaf_id]--;
        }
        MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L1_LEAF, "auth_up", 0, qd, 0,
                          0, "L1 Leaf→L2 cross_fifo");
      } else {
        SD::push_front_pps_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd);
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
 * PPS_CRDT_SHAP.cpp — 三级单桶 PPS 整形 + CRDT 按需授权
 * ============================================================================
 * 1) enque_scan：QMU 门铃 → CRS 触发 FIFO → merge → enque_fifo[0]
 * 2) enque_process(slot_16)：VM/VF/LEAF 上收 + 交叉 FIFO 下灌（每 16 clk 一轮）
 * 3) update_tokens(slot_4)：单桶 token 加注、CRS、grant_budget
 * 4) crdt_grant_tick(slot_16)：N=n/m 分频；按需 1 次 leaf 授权或 1 步 VM→VF→LEAF 下推
 * ============================================================================
 */

namespace SD = mqm_shap_detail;
namespace SS = mqm_shap_sim;

namespace {
inline uint32_t pps_off_watermark() {
  return (mqm_reg.pps_crs_fsm_th >> 16) & 0xffffu;
}
} // namespace

void PPS_CRDT_SHAP::sync_leaf_attach_from_qmu(const QMU &qmu) {
  ensure_pps_side_tables();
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
    leaf_qmu_crs_[lf] = qmu.crs_status[lf];
    leaf_pps_surplus_[lf] = qmu.pps_surplus[lf];
  }
}

void PPS_CRDT_SHAP::ensure_pps_side_tables() {
  const uint32_t nbytes = (SD::kLeafSlots + 7u) / 8u;
  if (leaf_inflight_bitmap_.size() != nbytes) {
    leaf_inflight_bitmap_.assign(nbytes, 0);
    crs_fifo_bitmap_.assign(nbytes, 0);
    leaf_crs_ram_.assign(SD::kLeafSlots, CRC_SPACE::CrsStatus::CRS_OFF);
    leaf_qmu_crs_.assign(SD::kLeafSlots, CRC_SPACE::CrsStatus::CRS_OFF);
    leaf_pps_surplus_.assign(SD::kLeafSlots, sc_dt::sc_uint<32>(0));
    leaf_parent_vf_.assign(SD::kLeafSlots, sc_dt::sc_uint<10>(0));
    leaf_parent_vm_.assign(SD::kLeafSlots, sc_dt::sc_uint<10>(0));
  }
}

bool PPS_CRDT_SHAP::try_push_crs_trigger(const QueueData &qd) {
  ensure_pps_side_tables();
  return SD::shap_try_push_crs_fifo(crs_trigger_fifo_, crs_fifo_bitmap_, qd);
}

void PPS_CRDT_SHAP::merge_crs_try_output() {
  ensure_pps_side_tables();
  QueueData merged;
  if (SD::shap_merge_crs_only_output(leaf_inflight_bitmap_, crs_trigger_fifo_,
                                     crs_fifo_bitmap_, enque_fifo[0], &merged)) {
    MQM_TRACE_QD("PPS", MT::STG_PPS_AUTH_MERGE, "merge_enq", 0, merged,
                  static_cast<int32_t>(merged.crs), 0, "enque_fifo[0]");
    MQM_TRACE_AUTH_PIPELINE("PPS", merged, 1, "");
  }
}

void PPS_CRDT_SHAP::detect_pps_cfg_change() {
  const uint32_t h =
      mqm_reg.pps_shap_factor ^ mqm_reg.pps_shap_factor_lf ^
      mqm_reg.pps_vf_shap_en ^ mqm_reg.pps_vm_shap_en ^
      mqm_reg.pps_leaf_shap_en ^ mqm_reg.pps_auth_rate_n ^
      mqm_reg.pps_auth_rate_m ^ mqm_reg.pps_shap_sys ^
      mqm_sched_ram_pps_cfg_generation();
  if (!pps_cfg_detect_init_) {
    pps_shadow_cfg_hash_ = h;
    pps_cfg_detect_init_ = true;
    return;
  }
  if (h != pps_shadow_cfg_hash_) {
    pps_cfg_pause_cycles_ = SS::kShapCfgChangePauseCycles;
    pps_shadow_cfg_hash_ = h;
  }
}

void PPS_CRDT_SHAP::Thread_enque_scan() {
  QueueData qd;
  while (true) {
    ensure_pps_side_tables();
    const bool ret = pps_in_data.nb_read(qd);
    if (ret) {
      MQM_TRACE_QD("PPS", MT::STG_PPS_AUTH_REQ, "auth_req", 0, qd,
                    static_cast<int32_t>(qd.crs), 0, "pps_in_data");
      mqm_reg.pps_crs_rev_cnt = mqm_reg.pps_crs_rev_cnt + 1u;
      const uint32_t leaf_id = SD::clamp_leaf(qd.leaf_id);
      leaf_parent_vf_[leaf_id] = sc_dt::sc_uint<10>(qd.vf_id & 0x3ffu);
      leaf_parent_vm_[leaf_id] = sc_dt::sc_uint<10>(qd.vm_id & 0x3ffu);
      leaf_qmu_crs_[leaf_id] = qd.crs;
      leaf_pps_surplus_[leaf_id] = qd.pps_surplus;

      const bool crs_dup =
          (qd.crs == leaf_crs_ram_[static_cast<std::size_t>(leaf_id)]);
      if (!crs_dup) {
        leaf_crs_ram_[static_cast<std::size_t>(leaf_id)] = qd.crs;
        if (qd.crs != CRC_SPACE::CrsStatus::CRS_OFF &&
            !try_push_crs_trigger(qd)) {
          dropped_packets++;
        }
      }

      for (int drain = 0; drain < SS::kMergeDrainAttemptsPerScan; ++drain)
        merge_crs_try_output();
    }
    wait(1, SC_NS);
  }
}

void PPS_CRDT_SHAP::Thread_enque_process() {
  QueueData qd;
  uint32_t sch_enq_leaf_id = 0;
  uint32_t sch_enq_vf_id = 0;
  uint32_t sch_enq_vm_id = 0;
  while (true) {
    if (rst_n.read()) {
      pps_enque_pull_with_trace(*this, sch_enq_vm_id, sch_enq_vf_id,
                                sch_enq_leaf_id, qd);
      pps_enque_route_with_trace(*this, qd);
    }
    wait();
  }
}

bool PPS_CRDT_SHAP::crdt_try_grant_or_propagate_one() {
  /* --- 优先：leaf 级按需发授权（PPS_CRDT 出口）--- */
  for (uint32_t k = 0; k < SD::kLeafSlots; ++k) {
    const uint32_t lf = (pps_grant_rr_leaf_ + k) % SD::kLeafSlots;
    if (leaf_grant_budget[lf] == 0 || leaf_token[lf] == 0u)
      continue;
    QueueData qd;
    if (!SD::pop_from_pps_wfq(leaf_wfq_outqueues[lf], qd))
      continue;

    leaf_grant_budget[lf]--;
    if (((mqm_reg.pps_shap_sys >> 31) & 1u) != 0u) {
      if (credit_status.nb_write(qd)) {
        MQM_TRACE_AUTH_PIPELINE("PPS", qd, -1, "");
        (void)SD::consume_single_token(leaf_token[lf]);
        mqm_reg.pps_credit_send_cnt = mqm_reg.pps_credit_send_cnt + 1u;
        const uint32_t w =
            mqm_reg.pps_token_add ? mqm_reg.pps_token_add
                                  : SS::kPpsTokenAddRegisterDefault;
        mqm_reg.pps_leaf_token_c_cnt = mqm_reg.pps_leaf_token_c_cnt + w;
        shaped_packets++;
        SD::bmp_set(leaf_inflight_bitmap_, SD::clamp_leaf(qd.leaf_id), false);
      } else {
        const uint32_t up = SD::clamp_up(qd.up);
        leaf_wfq_outqueues[lf][up].push_back(qd);
        leaf_grant_budget[lf]++;
        return false;
      }
    } else {
      (void)SD::consume_single_token(leaf_token[lf]);
      SD::bmp_set(leaf_inflight_bitmap_, SD::clamp_leaf(qd.leaf_id), false);
    }
    pps_grant_rr_leaf_ = (lf + 1u) % SD::kLeafSlots;
    return true;
  }

  /* --- 次选：VF→LEAF 下推（整形管线填充，不发外部授权）--- */
  for (uint32_t k = 0; k < SD::kVfSlots; ++k) {
    const uint32_t vf_id = (pps_grant_rr_vf_ + k) % SD::kVfSlots;
    if (vf_grant_budget[vf_id] == 0 || vf_token[vf_id] == 0u)
      continue;
    QueueData qd;
    if (!SD::pop_from_pps_wfq(vf_wfq_outqueues[vf_id], qd))
      continue;
    const uint32_t leaf_id = SD::clamp_leaf(qd.leaf_id);
    const uint32_t up = SD::clamp_up(qd.up);
    vf_grant_budget[vf_id]--;
    (void)SD::consume_single_token(vf_token[vf_id]);
    leaf_wfq_outqueues[leaf_id][up].push_back(qd);
    MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L2_VF, "auth_prop", 0, qd, 0, 0,
                      "L2 VF→Leaf wfq_out");
    pps_grant_rr_vf_ = (vf_id + 1u) % SD::kVfSlots;
    return true;
  }

  /* --- 再次：VM→VF 下推 --- */
  for (uint32_t k = 0; k < SD::kVmSlots; ++k) {
    const uint32_t vm_id = (pps_grant_rr_vm_ + k) % SD::kVmSlots;
    if (vm_grant_budget[vm_id] == 0 || vm_token[vm_id] == 0u)
      continue;
    QueueData qd;
    if (!SD::pop_from_pps_wfq(vm_wfq_outqueues[vm_id], qd))
      continue;
    const uint32_t vf_id = SD::clamp_vf(qd.vf_id);
    const uint32_t up = SD::clamp_up(qd.up);
    vm_grant_budget[vm_id]--;
    (void)SD::consume_single_token(vm_token[vm_id]);
    vf_wfq_outqueues[vf_id][up].push_back(qd);
    MQM_TRACE_QD_ONCE("PPS", MT::STG_PPS_AUTH_L3_VM, "auth_prop", 0, qd, 0, 0,
                      "L3 VM→VF wfq_out");
    pps_grant_rr_vm_ = (vm_id + 1u) % SD::kVmSlots;
    return true;
  }

  return false;
}

void PPS_CRDT_SHAP::Method_initialize_pps() {
  if (!rst_n.read()) {
    pps_cfg_detect_init_ = false;
    pps_shadow_cfg_hash_ = 0;
    pps_cfg_pause_cycles_ = 0;
    pps_auth_pulse_div_ = 0;
    pps_grant_rr_leaf_ = 0;
    pps_grant_rr_vf_ = 0;
    pps_grant_rr_vm_ = 0;
    crs_trigger_fifo_.clear();
    ensure_pps_side_tables();
    std::fill(leaf_inflight_bitmap_.begin(), leaf_inflight_bitmap_.end(), 0);
    std::fill(crs_fifo_bitmap_.begin(), crs_fifo_bitmap_.end(), 0);
    std::fill(leaf_crs_ram_.begin(), leaf_crs_ram_.end(),
              CRC_SPACE::CrsStatus::CRS_OFF);
    std::fill(leaf_qmu_crs_.begin(), leaf_qmu_crs_.end(),
              CRC_SPACE::CrsStatus::CRS_OFF);
    for (auto &v : leaf_pps_surplus_)
      v = sc_dt::sc_uint<32>(0);

    mqm_sched_ram_pps_tokens_reset();

    for (uint32_t i = 0; i < MAX_VMS; i++) {
      vm_token[i] = 0;
      vm_rate_cfg[i] = 0;
      vm_crs_status[i] = CRC_SPACE::CrsStatus::CRS_OFF;
      vm_grant_budget[i] = 0;
    }
    for (uint32_t i = 0; i < MAX_VFS; i++) {
      vf_token[i] = 0;
      vf_rate_cfg[i] = 0;
      vf_crs_status[i] = CRC_SPACE::CrsStatus::CRS_OFF;
      vf_grant_budget[i] = 0;
    }
    for (uint32_t i = 0; i < MAX_LEAFS; i++) {
      leaf_token[i] = 0;
      leaf_rate_cfg[i] = 0;
      leaf_crs_status[i] = CRC_SPACE::CrsStatus::CRS_OFF;
      leaf_grant_budget[i] = 0;
    }

    for (uint32_t i = 0; i < SD::kLeafSlots; ++i) {
      leaf_count[i] = 0;
      for (uint32_t up = 0; up < SD::kSchedUpLevels; ++up) {
        leaf_wfq_inqueues[i][up].clear();
        leaf_wfq_outqueues[i][up].clear();
      }
    }
    for (uint32_t i = 0; i < SD::kVfSlots; ++i) {
      vf_count[i] = 0;
      for (uint32_t up = 0; up < SD::kSchedUpLevels; ++up) {
        vf_wfq_inqueues[i][up].clear();
        vf_wfq_outqueues[i][up].clear();
      }
    }
    for (uint32_t i = 0; i < SD::kVmSlots; ++i) {
      vm_count[i] = 0;
      for (uint32_t up = 0; up < SD::kSchedUpLevels; ++up) {
        vm_wfq_inqueues[i][up].clear();
        vm_wfq_outqueues[i][up].clear();
      }
    }

    vm_valid = 0;
    vf_valid = 0;

    vm_vf_scan_interval = SS::kPpsNominalVmVfScanNs;
    leaf_scan_interval = SS::kPpsNominalLeafScanNs;

    dropped_packets = 0;
    shaped_packets = 0;
    ready_flag = true;
    pps_ready.write(true);
    mqm_reg.pps_credit_send_cnt = 0;
    mqm_reg.pps_crs_rev_cnt = 0;
  }
}

void PPS_CRDT_SHAP::Method_update_tokens() {
  if (!rst_n.read() || !ready_flag) {
    return;
  }
  detect_pps_cfg_change();
  if (pps_cfg_pause_cycles_ > 0u) {
    mqm_reg.pps_ready = 1u;
    return;
  }

  if (((mqm_reg.pps_shap_sys >> 31) & 1u) != 0u) {
    const uint32_t sys = mqm_reg.pps_shap_sys;
    const uint32_t ph = (sys >> 20) & 0xffu;
    const uint32_t denom =
        ph ? ph : SS::kPpsScanPhaseDefaultDenom;
    vm_vf_scan_interval = static_cast<sc_dt::sc_uint<16>>(
        (SS::kPpsNominalVmVfScanNs * SS::kPpsScanPhaseDefaultDenom + denom / 2u) /
        denom);
    if (vm_vf_scan_interval < SS::kPpsVmVfScanIntervalMinNs) {
      vm_vf_scan_interval = SS::kPpsVmVfScanIntervalMinNs;
    }
    leaf_scan_interval = static_cast<sc_dt::sc_uint<16>>(
        (SS::kPpsNominalLeafScanNs * SS::kPpsScanPhaseDefaultDenom + denom / 2u) /
        denom);
    if (leaf_scan_interval < SS::kPpsLeafScanIntervalMinNs) {
      leaf_scan_interval = SS::kPpsLeafScanIntervalMinNs;
    }
  }

  pps_vm_vf_cycle_counter_++;
  pps_leaf_cycle_counter_++;

  if (pps_vm_vf_cycle_counter_ >= sc_dt::sc_uint<64>(vm_vf_scan_interval)) {
    update_vm_vf_tokens();
    pps_vm_vf_cycle_counter_ = 0;
  }
  if (pps_leaf_cycle_counter_ >= sc_dt::sc_uint<64>(leaf_scan_interval)) {
    update_leaf_tokens();
    pps_leaf_cycle_counter_ = 0;
  }

  update_crs_status();
  refresh_grant_budgets();

  mqm_reg.pps_ready = 1u;
  MQM_TRACE_EVT("PPS", MT::STG_PPS_TOKEN, "tick", 0, 0, 0, 0, 0, 0, 0, false, 0,
                0, "slot_4");
}

void PPS_CRDT_SHAP::Method_pps_crdt_grant_tick() {
  if (!rst_n.read() || !ready_flag) {
    return;
  }
  if (((mqm_reg.pps_shap_sys >> 31) & 1u) == 0u) {
    return;
  }
  if (pps_cfg_pause_cycles_ > 0u) {
    pps_cfg_pause_cycles_--;
    return;
  }

  uint32_t m = mqm_reg.pps_auth_rate_m ? mqm_reg.pps_auth_rate_m : 1u;
  uint32_t n = mqm_reg.pps_auth_rate_n ? mqm_reg.pps_auth_rate_n : 1u;
  uint32_t N = n / m;
  if (N == 0u)
    N = 1u;
  pps_auth_pulse_div_++;
  if ((pps_auth_pulse_div_ % N) != 0u)
    return;

  (void)crdt_try_grant_or_propagate_one();
  MQM_TRACE_EVT("PPS", MT::STG_PPS_GRANT_SLOT, "tick", 0, 0, 0, 0, 0, 0, 0,
                false, 0, 0, "slot_16");
}

void PPS_CRDT_SHAP::update_vm_vf_tokens() {
  for (uint32_t i = 0; i < MAX_VMS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_pps_vm_c(
        i, static_cast<uint32_t>(vm_rate_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(vm_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.pps_shap_factor,
                               SS::kPpsShapFactorNominalVmVf);
    }
  }
  for (uint32_t i = 0; i < MAX_VFS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_pps_vf_c(
        i, static_cast<uint32_t>(vf_rate_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(vf_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.pps_shap_factor,
                               SS::kPpsShapFactorNominalVmVf, i);
    }
  }
}

void PPS_CRDT_SHAP::update_leaf_tokens() {
  for (uint32_t i = 0; i < MAX_LEAFS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_pps_leaf_c(
        i, static_cast<uint32_t>(leaf_rate_cfg[i].to_uint()), &rate, &md);
    if (rate > 0) {
      calculate_token_addition(leaf_token[i], sc_dt::sc_uint<32>(rate),
                               sc_dt::sc_uint<32>(md), mqm_reg.pps_shap_factor_lf,
                               SS::kPpsShapFactorNominalLeaf);
    }
  }
}

void PPS_CRDT_SHAP::calculate_token_addition(sc_dt::sc_uint<32> &token_balance,
                                             sc_dt::sc_uint<32> rate_cfg,
                                             sc_dt::sc_uint<32> max_depth,
                                             uint32_t factor_reg,
                                             uint32_t factor_nominal,
                                             uint32_t pps_vf_token_track_vf) {
  if (rate_cfg == 0) {
    return;
  }
  const uint32_t nom =
      factor_nominal ? factor_nominal : SS::kPpsShapFactorNominalVmVf;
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
  sc_dt::sc_uint<32> add_amt = tokens_to_add;
  if ((token_balance + tokens_to_add) <= max_depth) {
    token_balance += tokens_to_add;
  } else {
    if (token_balance < max_depth)
      add_amt = max_depth - token_balance;
    else
      add_amt = 0;
    token_balance = max_depth;
  }
  if (pps_vf_token_track_vf < MAX_VFS && add_amt > 0)
    mqm_sched_ram_pps_vf_token_apply_delta(
        pps_vf_token_track_vf,
        static_cast<int32_t>(add_amt.to_uint()));
}

void PPS_CRDT_SHAP::update_crs_status() {
  ensure_pps_side_tables();
  const uint32_t off_w = pps_off_watermark();
  const uint32_t scale = SS::kCrsRateVsTokenScaleDivisor;

  bool vf_need[MAX_VFS];
  bool vm_need[MAX_VMS];
  for (uint32_t i = 0; i < MAX_VFS; ++i)
    vf_need[i] = false;
  for (uint32_t i = 0; i < MAX_VMS; ++i)
    vm_need[i] = false;

  for (uint32_t lf = 0; lf < SD::kLeafSlots; ++lf) {
    if (leaf_qmu_crs_[lf] != CRC_SPACE::CrsStatus::CRS_ON)
      continue;
    const uint32_t su = static_cast<uint32_t>(leaf_pps_surplus_[lf].to_uint());
    if (su > off_w)
      continue;
    vf_need[SD::clamp_vf(static_cast<uint32_t>(leaf_parent_vf_[lf].to_uint()))] =
        true;
    vm_need[SD::clamp_vm(static_cast<uint32_t>(leaf_parent_vm_[lf].to_uint()))] =
        true;
  }

  for (uint32_t i = 0; i < MAX_VMS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_pps_vm_c(
        i, static_cast<uint32_t>(vm_rate_cfg[i].to_uint()), &rate, &md);
    const bool token_ok =
        rate == 0 || vm_token[i] > sc_dt::sc_uint<32>(rate / scale);
    vm_crs_status[i] =
        (token_ok && vm_need[i]) ? CRC_SPACE::CrsStatus::CRS_ON
                                  : CRC_SPACE::CrsStatus::CRS_OFF;
  }

  for (uint32_t i = 0; i < MAX_VFS; ++i) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_pps_vf_c(
        i, static_cast<uint32_t>(vf_rate_cfg[i].to_uint()), &rate, &md);
    const bool token_ok =
        rate == 0 || vf_token[i] > sc_dt::sc_uint<32>(rate / scale);
    vf_crs_status[i] =
        (token_ok && vf_need[i]) ? CRC_SPACE::CrsStatus::CRS_ON
                                  : CRC_SPACE::CrsStatus::CRS_OFF;
  }

  for (uint32_t lf = 0; lf < SD::kLeafSlots; ++lf) {
    uint32_t rate = 0, md = 0;
    mqm_sched_ram_resolve_pps_leaf_c(
        lf, static_cast<uint32_t>(leaf_rate_cfg[lf].to_uint()), &rate, &md);
    const bool token_ok =
        rate == 0 || leaf_token[lf] > sc_dt::sc_uint<32>(rate / scale);
    const uint32_t su = static_cast<uint32_t>(leaf_pps_surplus_[lf].to_uint());
    leaf_crs_status[lf] =
        (token_ok && leaf_qmu_crs_[lf] == CRC_SPACE::CrsStatus::CRS_ON &&
         su <= off_w)
            ? CRC_SPACE::CrsStatus::CRS_ON
            : CRC_SPACE::CrsStatus::CRS_OFF;
  }
}

void PPS_CRDT_SHAP::refresh_grant_budgets() {
  const uint32_t pps_vm = mqm_reg.pps_vm_shap_en;
  const uint32_t pps_vf = mqm_reg.pps_vf_shap_en;
  const uint32_t pps_lf = mqm_reg.pps_leaf_shap_en;

  for (uint32_t i = 0; i < SD::kVmSlots; ++i) {
    const bool vm_tokens =
        ((pps_vm & 1u) == 0u) || (vm_token[i] > 0);
    const bool can_grant =
        (vm_crs_status[i] == CRC_SPACE::CrsStatus::CRS_ON) && vm_tokens;
    vm_grant_budget[i] =
        can_grant ? (1 + SD::weight_to_extra_grant(mqm_sched_ram_grant_weight_vm(i)))
                  : 0;
  }
  for (uint32_t i = 0; i < SD::kVfSlots; ++i) {
    const bool vf_tokens =
        ((pps_vf & 1u) == 0u) || (vf_token[i] > 0);
    const bool can_grant =
        (vf_crs_status[i] == CRC_SPACE::CrsStatus::CRS_ON) && vf_tokens;
    vf_grant_budget[i] =
        can_grant ? (1 + SD::weight_to_extra_grant(mqm_sched_ram_grant_weight_vf(i)))
                  : 0;
  }
  for (uint32_t i = 0; i < SD::kLeafSlots; ++i) {
    const bool lf_tokens =
        ((pps_lf & 1u) == 0u) || (leaf_token[i] > 0);
    const bool can_grant =
        (leaf_crs_status[i] == CRC_SPACE::CrsStatus::CRS_ON) && lf_tokens;
    leaf_grant_budget[i] =
        can_grant
            ? (1 + SD::weight_to_extra_grant(mqm_sched_ram_grant_weight_leaf(i)))
            : 0;
  }
}
