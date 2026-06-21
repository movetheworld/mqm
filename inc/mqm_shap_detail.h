#ifndef MQM_SHAP_DETAIL_H
#define MQM_SHAP_DETAIL_H

/*
 * ============================================================================
 * mqm_shap_detail.h — BPS/PPS 共用的头文件内联库（namespace mqm_shap_detail）
 * ============================================================================
 * 职责划分：
 *   - 维度夹取：clamp_leaf / vf / vm / vmg / cireir / up，防止数组越界。
 *   - WFQ：pop_from_wfq 固定先 C 路 8×UP 再 E 路（与硬件 SP 优先级假设一致）。
 *   - Token：consume_dual_token 实现双速率「先 CIR 后 EIR」单包扣减。
 *   - 位图：bmp_get/set 对 leaf_id 打包 8bit 一字节，供飞行位与 FIFO 占用去重。
 *   - FIFO：shap_try_push_crs_fifo / xir_fifo、discard_stale、take_one_pending。
 *   - 合流：shap_merge_rr_output 严格交替 CRS/XIR，失败 nb_write 时回滚 front。
 *   - 层级交叉：shap_enque_pull_* / shap_enque_route_* 模板要求 Mod 暴露与
 *     BPS_CRDT_SHAP 相同成员名（便于两模块共享实现）。
 * 调试：可在 merge 或 push 路径临时打 leaf_id / fifo size 断言验证不变量。
 * ============================================================================
 */
#include "list_q.h"
#include "mqm_sched_ram.h"
#include "mqm_shap_sim_constants.h"
#include "systemc.h"
#include "wqm.h"
#include <cstdint>
#include <deque>
#include <vector>

namespace mqm_shap_detail {

constexpr uint32_t kSchedUpLevels = 8;
constexpr uint32_t kCireirLevels = 2;
constexpr uint32_t kLeafSlots = MAX_LEAFS;
constexpr uint32_t kVfSlots = 1024;
constexpr uint32_t kVmSlots = 1024;
constexpr uint32_t kVmgSlots = MAX_VMGS;
constexpr uint32_t kTriggerFifoMaxDepth = 512;

using WfqLaneQueues = std::vector<QueueData>[kCireirLevels][kSchedUpLevels];

inline uint32_t clamp_leaf(uint32_t leaf_id) { return leaf_id % kLeafSlots; }
inline uint32_t clamp_vf(uint32_t vf_id) { return vf_id % kVfSlots; }
inline uint32_t clamp_vm(uint32_t vm_id) { return vm_id % kVmSlots; }
inline uint32_t clamp_vmg(uint32_t vmg_id) { return vmg_id % kVmgSlots; }
inline uint32_t clamp_cireir(uint32_t value) { return value % kCireirLevels; }
inline uint32_t clamp_up(uint32_t up) { return up % kSchedUpLevels; }

inline uint32_t weight_to_extra_grant(uint32_t weight) {
  const uint32_t extra = weight / mqm_shap_sim::kGrantWeightChunkSize;
  const uint32_t cap = mqm_shap_sim::kGrantWeightExtraCap;
  return (extra > cap) ? cap : extra;
}

/** WFQ：先扫 C 桶全部 up，再扫 E 桶（SP 优先级隐含在队列顺序中）。 */
inline bool pop_from_wfq(WfqLaneQueues &queues, QueueData &qd) {
  for (uint32_t up = 0; up < kSchedUpLevels; ++up) {
    auto &high = queues[0][up];
    if (!high.empty()) {
      qd = high.front();
      high.erase(high.begin());
      return true;
    }
  }
  for (uint32_t up = 0; up < kSchedUpLevels; ++up) {
    auto &low = queues[1][up];
    if (!low.empty()) {
      qd = low.front();
      low.erase(low.begin());
      return true;
    }
  }
  return false;
}

/**
 * 双速率 token：优先扣 CIR 计数，否则扣 EIR 计数。
 * used_cir_out 非空时写出是否消耗 CIR（PPS 侧用于同步 pps_vf_token_c 镜像）。
 */
inline bool consume_dual_token(sc_dt::sc_uint<32> &cir, sc_dt::sc_uint<32> &eir,
                               bool *used_cir_out = nullptr) {
  if (cir > 0) {
    cir -= 1;
    if (used_cir_out)
      *used_cir_out = true;
    return true;
  }
  if (eir > 0) {
    eir -= 1;
    if (used_cir_out)
      *used_cir_out = false;
    return true;
  }
  return false;
}

inline void push_front_wfq(WfqLaneQueues &queues, const QueueData &qd,
                           uint32_t ce) {
  const uint32_t up = clamp_up(qd.up);
  queues[ce][up].insert(queues[ce][up].begin(), qd);
}

/** Leaf 级飞行/占用位图：每 bit 对应一个 leaf_id。 */
inline bool bmp_get(const std::vector<uint8_t> &b, uint32_t i) {
  const uint32_t by = i >> 3;
  const uint32_t bi = i & 7u;
  if (by >= b.size())
    return false;
  return (static_cast<uint32_t>(b[by]) >> bi) & 1u;
}

inline void bmp_set(std::vector<uint8_t> &b, uint32_t i, bool v) {
  const uint32_t by = i >> 3;
  const uint32_t bi = i & 7u;
  if (by >= b.size())
    return;
  if (v)
    b[by] = static_cast<uint8_t>(b[by] | static_cast<uint8_t>(1u << bi));
  else
    b[by] = static_cast<uint8_t>(b[by] & static_cast<uint8_t>(~(1u << bi)));
}

/**
 * 若 FIFO 队首对应的 leaf 仍处于「飞行」（已合流但未完成 dequeue），则丢弃队首，
 * 避免 CRS/XIR 触发在 leaf 挂起期间堆积无效项。
 */
inline void shap_discard_stale_fifo_heads(std::vector<uint8_t> &inflight_bm,
                                          std::deque<QueueData> &crs_q,
                                          std::vector<uint8_t> &crs_fifo_bm,
                                          std::deque<QueueData> &xir_q,
                                          std::vector<uint8_t> &xir_fifo_bm) {
  while (!crs_q.empty()) {
    const uint32_t lf = clamp_leaf(crs_q.front().leaf_id);
    if (!bmp_get(inflight_bm, lf))
      break;
    crs_q.pop_front();
    bmp_set(crs_fifo_bm, lf, false);
  }
  while (!xir_q.empty()) {
    const uint32_t lf = clamp_leaf(xir_q.front().leaf_id);
    if (!bmp_get(inflight_bm, lf))
      break;
    xir_q.pop_front();
    bmp_set(xir_fifo_bm, lf, false);
  }
}

/** 从触发 FIFO 取一条「当前不在飞行」的门铃；跳过仍飞行的队首。 */
inline bool shap_take_one_fifo_pending(std::vector<uint8_t> &inflight_bm,
                                       std::deque<QueueData> &fq,
                                       std::vector<uint8_t> &side_bm,
                                       QueueData &out) {
  while (!fq.empty()) {
    const uint32_t lf = clamp_leaf(fq.front().leaf_id);
    if (bmp_get(inflight_bm, lf)) {
      fq.pop_front();
      bmp_set(side_bm, lf, false);
      continue;
    }
    out = fq.front();
    fq.pop_front();
    bmp_set(side_bm, lf, false);
    return true;
  }
  return false;
}

inline bool shap_try_push_crs_fifo(std::deque<QueueData> &crs_q,
                                   std::vector<uint8_t> &crs_bm,
                                   const QueueData &qd) {
  const uint32_t lf = clamp_leaf(qd.leaf_id);
  if (mqm_sched_ram_vf_flr_enabled(
          static_cast<uint32_t>(qd.func_id.to_uint())))
    return false;
  if (qd.crs == CRC_SPACE::CrsStatus::CRS_OFF)
    return false;
  if (crs_q.size() >= kTriggerFifoMaxDepth)
    return false;
  if (bmp_get(crs_bm, lf))
    return false;
  crs_q.push_back(qd);
  bmp_set(crs_bm, lf, true);
  return true;
}

template <typename LeafTokPred>
inline bool shap_try_push_xir_fifo(std::deque<QueueData> &xir_q,
                                   std::vector<uint8_t> &xir_bm,
                                   const QueueData &qd, LeafTokPred &&leaf_tok) {
  const uint32_t lf = clamp_leaf(qd.leaf_id);
  if (mqm_sched_ram_vf_flr_enabled(
          static_cast<uint32_t>(qd.func_id.to_uint())))
    return false;
  if (qd.crs == CRC_SPACE::CrsStatus::CRS_OFF)
    return false;
  if (!leaf_tok(qd, lf))
    return false;
  if (xir_q.size() >= kTriggerFifoMaxDepth)
    return false;
  if (bmp_get(xir_bm, lf))
    return false;
  xir_q.push_back(qd);
  bmp_set(xir_bm, lf, true);
  return true;
}

/**
 * CRS 与 XIR 触发 RR 合流写入 merge_out（通常为 enque_fifo[0]）；
 * merge_phase 在成功写入后翻转，实现严格交替优先权。
 */
inline bool shap_merge_rr_output(std::vector<uint8_t> &inflight_bm,
                                 std::deque<QueueData> &crs_q,
                                 std::vector<uint8_t> &crs_bm,
                                 std::deque<QueueData> &xir_q,
                                 std::vector<uint8_t> &xir_bm,
                                 sc_fifo<QueueData> &merge_out,
                                 uint32_t &merge_phase,
                                 QueueData *merged = nullptr) {
  shap_discard_stale_fifo_heads(inflight_bm, crs_q, crs_bm, xir_q, xir_bm);
  const bool crs_first = (merge_phase == 0u);
  QueueData qd;
  bool from_crs = false;
  bool got = false;
  if (crs_first) {
    got = shap_take_one_fifo_pending(inflight_bm, crs_q, crs_bm, qd);
    if (got)
      from_crs = true;
    else if (shap_take_one_fifo_pending(inflight_bm, xir_q, xir_bm, qd)) {
      got = true;
      from_crs = false;
    }
  } else {
    got = shap_take_one_fifo_pending(inflight_bm, xir_q, xir_bm, qd);
    if (got)
      from_crs = false;
    else if (shap_take_one_fifo_pending(inflight_bm, crs_q, crs_bm, qd)) {
      got = true;
      from_crs = true;
    }
  }
  if (!got)
    return false;
  if (qd.crs == CRC_SPACE::CrsStatus::CRS_OFF)
    return false;
  const uint32_t lf = clamp_leaf(qd.leaf_id);
  if (bmp_get(inflight_bm, lf))
    return false;
  bmp_set(inflight_bm, lf, true);
  if (!merge_out.nb_write(qd)) {
    bmp_set(inflight_bm, lf, false);
    if (from_crs) {
      crs_q.push_front(qd);
      bmp_set(crs_bm, lf, true);
    } else {
      xir_q.push_front(qd);
      bmp_set(xir_bm, lf, true);
    }
    return false;
  }
  merge_phase ^= 1u;
  if (merged != nullptr) {
    *merged = qd;
  }
  return true;
}

/**
 * 层级间交叉 FIFO 搬运（VMG←VM←VF←Leaf）：Mod 须暴露与 BPS_CRDT_SHAP / PPS_CRDT_SHAP
 * 相同名字的成员（enque_fifo、*_wfq_inqueues、*_count、*_valid）。
 */
template <typename Mod>
inline void shap_enque_pull_vm_vf_leaf_round(Mod &m, uint32_t &sch_enq_vm_id,
                                             uint32_t &sch_enq_vf_id,
                                             uint32_t &sch_enq_leaf_id,
                                             QueueData &qd) {
  if (m.vm_count[sch_enq_vm_id]) {
    if (pop_from_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd)) {
      if (m.enque_fifo[3].nb_write(qd)) {
        if (m.vm_count[sch_enq_vm_id] > 0u)
          m.vm_count[sch_enq_vm_id]--;
      } else {
        push_front_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd,
                         clamp_cireir(qd.vm_cir_eir));
      }
    } else {
      m.vm_count[sch_enq_vm_id] = 0;
    }
    sch_enq_vm_id = (sch_enq_vm_id + 1) % kVmSlots;
  }

  if (m.vf_count[sch_enq_vf_id]) {
    if (pop_from_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd)) {
      if (m.enque_fifo[2].nb_write(qd)) {
        if (m.vf_count[sch_enq_vf_id] > 0u)
          m.vf_count[sch_enq_vf_id]--;
      } else {
        push_front_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd,
                         clamp_cireir(qd.vf_cir_eir));
      }
    } else {
      m.vf_count[sch_enq_vf_id] = 0;
    }
    sch_enq_vf_id = (sch_enq_vf_id + 1) % kVfSlots;
  }

  if (m.leaf_count[sch_enq_leaf_id]) {
    if (pop_from_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd)) {
      if (m.enque_fifo[1].nb_write(qd)) {
        if (m.leaf_count[sch_enq_leaf_id] > 0u)
          m.leaf_count[sch_enq_leaf_id]--;
      } else {
        push_front_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd,
                         clamp_cireir(qd.leaf_cir_eir));
      }
    } else {
      m.leaf_count[sch_enq_leaf_id] = 0;
    }
    sch_enq_leaf_id = (sch_enq_leaf_id + 1) % kLeafSlots;
  }
}

template <typename Mod>
inline void shap_enque_route_from_cross_fifos(Mod &m, QueueData &qd) {
  bool ret = m.enque_fifo[3].nb_read(qd);
  if (ret) {
    const uint32_t vmg_id = clamp_vmg(qd.vmg_id);
    const uint32_t ce = clamp_cireir(qd.vmg_cir_eir);
    const uint32_t up = clamp_up(qd.up);
    m.vmg_wfq_inqueues[vmg_id][ce][up].push_back(qd);
    m.vmg_valid[vmg_id] = 1;
    m.vmg_count[vmg_id]++;
  }
  ret = m.enque_fifo[2].nb_read(qd);
  if (ret) {
    const uint32_t vm_id = clamp_vm(qd.vm_id);
    const uint32_t ce = clamp_cireir(qd.vm_cir_eir);
    const uint32_t up = clamp_up(qd.up);
    m.vm_wfq_inqueues[vm_id][ce][up].push_back(qd);
    m.vm_valid[vm_id] = 1;
    m.vm_count[vm_id]++;
  }
  ret = m.enque_fifo[1].nb_read(qd);
  if (ret) {
    const uint32_t vf_id = clamp_vf(qd.vf_id);
    const uint32_t ce = clamp_cireir(qd.vf_cir_eir);
    const uint32_t up = clamp_up(qd.up);
    m.vf_wfq_inqueues[vf_id][ce][up].push_back(qd);
    m.vf_valid[vf_id] = 1;
    m.vf_count[vf_id]++;
  }
  ret = m.enque_fifo[0].nb_read(qd);
  if (ret) {
    const uint32_t leaf_id = clamp_leaf(qd.leaf_id);
    const uint32_t ce = clamp_cireir(qd.leaf_cir_eir);
    const uint32_t up = clamp_up(qd.up);
    m.leaf_wfq_inqueues[leaf_id][ce][up].push_back(qd);
    m.leaf_count[leaf_id]++;
  }
}

/** PPS 单桶 WFQ：仅 UP 维度，无 C/E 分叉。 */
using PpsWfqQueues = std::vector<QueueData>[kSchedUpLevels];

inline void push_front_pps_wfq(PpsWfqQueues &queues, const QueueData &qd) {
  const uint32_t up = clamp_up(qd.up);
  queues[up].insert(queues[up].begin(), qd);
}

inline bool pop_from_pps_wfq(PpsWfqQueues &queues, QueueData &qd) {
  for (uint32_t up = 0; up < kSchedUpLevels; ++up) {
    auto &lane = queues[up];
    if (!lane.empty()) {
      qd = lane.front();
      lane.erase(lane.begin());
      return true;
    }
  }
  return false;
}

inline bool consume_single_token(sc_dt::sc_uint<32> &token) {
  if (token == 0u)
    return false;
  token -= 1u;
  return true;
}

/** PPS：仅 CRS 触发合流（单桶整形无 XIR 路径）。 */
inline bool shap_merge_crs_only_output(std::vector<uint8_t> &inflight_bm,
                                       std::deque<QueueData> &crs_q,
                                       std::vector<uint8_t> &crs_bm,
                                       sc_fifo<QueueData> &merge_out,
                                       QueueData *merged = nullptr) {
  while (!crs_q.empty()) {
    const uint32_t lf = clamp_leaf(crs_q.front().leaf_id);
    if (!bmp_get(inflight_bm, lf))
      break;
    crs_q.pop_front();
    bmp_set(crs_bm, lf, false);
  }
  QueueData qd;
  if (!shap_take_one_fifo_pending(inflight_bm, crs_q, crs_bm, qd))
    return false;
  if (qd.crs == CRC_SPACE::CrsStatus::CRS_OFF)
    return false;
  const uint32_t lf = clamp_leaf(qd.leaf_id);
  if (bmp_get(inflight_bm, lf))
    return false;
  bmp_set(inflight_bm, lf, true);
  if (!merge_out.nb_write(qd)) {
    bmp_set(inflight_bm, lf, false);
    crs_q.push_front(qd);
    bmp_set(crs_bm, lf, true);
    return false;
  }
  if (merged != nullptr) {
    *merged = qd;
  }
  return true;
}

/**
 * PPS 三级（VM→VF→LEAF）交叉 FIFO 上收：从各级 inqueue 弹出到 enque_fifo[3..1]。
 */
template <typename Mod>
inline void shap_pps_enque_pull_vm_vf_leaf_round(Mod &m, uint32_t &sch_enq_vm_id,
                                                 uint32_t &sch_enq_vf_id,
                                                 uint32_t &sch_enq_leaf_id,
                                                 QueueData &qd) {
  if (m.vm_count[sch_enq_vm_id]) {
    if (pop_from_pps_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd)) {
      if (m.enque_fifo[3].nb_write(qd)) {
        if (m.vm_count[sch_enq_vm_id] > 0u)
          m.vm_count[sch_enq_vm_id]--;
      } else {
        push_front_pps_wfq(m.vm_wfq_inqueues[sch_enq_vm_id], qd);
      }
    } else {
      m.vm_count[sch_enq_vm_id] = 0;
    }
    sch_enq_vm_id = (sch_enq_vm_id + 1) % kVmSlots;
  }

  if (m.vf_count[sch_enq_vf_id]) {
    if (pop_from_pps_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd)) {
      if (m.enque_fifo[2].nb_write(qd)) {
        if (m.vf_count[sch_enq_vf_id] > 0u)
          m.vf_count[sch_enq_vf_id]--;
      } else {
        push_front_pps_wfq(m.vf_wfq_inqueues[sch_enq_vf_id], qd);
      }
    } else {
      m.vf_count[sch_enq_vf_id] = 0;
    }
    sch_enq_vf_id = (sch_enq_vf_id + 1) % kVfSlots;
  }

  if (m.leaf_count[sch_enq_leaf_id]) {
    if (pop_from_pps_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd)) {
      if (m.enque_fifo[1].nb_write(qd)) {
        if (m.leaf_count[sch_enq_leaf_id] > 0u)
          m.leaf_count[sch_enq_leaf_id]--;
      } else {
        push_front_pps_wfq(m.leaf_wfq_inqueues[sch_enq_leaf_id], qd);
      }
    } else {
      m.leaf_count[sch_enq_leaf_id] = 0;
    }
    sch_enq_leaf_id = (sch_enq_leaf_id + 1) % kLeafSlots;
  }
}

/** PPS 三级下灌：merge→leaf in；leaf cross→vf in；vf cross→vm in；vm cross→vm out。 */
template <typename Mod>
inline void shap_pps_enque_route_from_cross_fifos(Mod &m, QueueData &qd) {
  bool ret = m.enque_fifo[3].nb_read(qd);
  if (ret) {
    const uint32_t vm_id = clamp_vm(qd.vm_id);
    const uint32_t up = clamp_up(qd.up);
    m.vm_wfq_outqueues[vm_id][up].push_back(qd);
    m.vm_valid[vm_id] = 1;
  }
  ret = m.enque_fifo[2].nb_read(qd);
  if (ret) {
    const uint32_t vm_id = clamp_vm(qd.vm_id);
    const uint32_t up = clamp_up(qd.up);
    m.vm_wfq_inqueues[vm_id][up].push_back(qd);
    m.vm_valid[vm_id] = 1;
    m.vm_count[vm_id]++;
  }
  ret = m.enque_fifo[1].nb_read(qd);
  if (ret) {
    const uint32_t vf_id = clamp_vf(qd.vf_id);
    const uint32_t up = clamp_up(qd.up);
    m.vf_wfq_inqueues[vf_id][up].push_back(qd);
    m.vf_valid[vf_id] = 1;
    m.vf_count[vf_id]++;
  }
  ret = m.enque_fifo[0].nb_read(qd);
  if (ret) {
    const uint32_t leaf_id = clamp_leaf(qd.leaf_id);
    const uint32_t up = clamp_up(qd.up);
    m.leaf_wfq_inqueues[leaf_id][up].push_back(qd);
    m.leaf_count[leaf_id]++;
  }
}

} // namespace mqm_shap_detail

/*
 * =============================================================================
 * 附录：模板与内联函数依赖关系（mqm_shap_detail）
 * =============================================================================
 * clamp_*        — 所有下标进入 FIFO/WFQ 前应先夹取。
 * pop_from_wfq   — 被 shap_enque_pull_* 与 deque_round_* 间接使用。
 * consume_dual_token — deque_round_* 扣 leaf/vf/vm token；PPS VF 路径带 used_cir。
 * bmp_* / shap_discard_stale_fifo_heads — 飞行与双 FIFO 一致性。
 * shap_try_push_crs_fifo / shap_try_push_xir_fifo — enque_scan 入口。
 * shap_take_one_fifo_pending / shap_merge_rr_output — 合流与回滚。
 * shap_enque_pull_vm_vf_leaf_round / shap_enque_route_from_cross_fifos — 层级搬运。
 * =============================================================================
 */

// DH0 kTriggerFifoMaxDepth — CRS/XIR fifo 仿真深度上界。
// DH1 kSchedUpLevels / kCireirLevels — WFQ 维度常量。
// DH2 模板 Mod — 依赖 duck typing，勿改成员名而不更新模板。
// DH3 结束 mqm_shap_detail.h 行注释附录。

#endif
