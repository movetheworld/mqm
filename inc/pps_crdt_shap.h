#ifndef PPS_CRDT_SHAP_H
#define PPS_CRDT_SHAP_H

/*
 * ============================================================================
 * PPS_CRDT_SHAP — 包速率整形（PPS）SystemC 模块
 * ============================================================================
 * 规格 §3 / 图 3-42：三级（VM/VF/LEAF）单桶整形 + PPS_CRDT 按需发授权。
 *
 * 数据流
 *   pps_in_data（QMU 门铃 + 挂接关系）→ enque_scan → CRS FIFO → merge
 *   slot_16 enque_process：每 16 clk 一轮 VM/VF/LEAF 入队上收与下灌
 *   slot_16 crdt_grant_tick：按需尝试 1 次授权（leaf 出口）或 1 步层级下推
 *
 * 节拍
 *   slot_4：PPS_SHAP token 加注、CRS 汇总、grant_budget 刷新
 *   slot_16：入队处理 + CRDT 按需授权（N=n/m 分频）
 * ============================================================================
 */

#include "list_q.h"
#include "mqm_shap_detail.h"
#include "systemc.h"
#include "tlm.h"
#include "tlm_utils/simple_initiator_socket.h"
#include "tlm_utils/simple_target_socket.h"
#include "wqm.h"
#include <cstdint>
#include <deque>
#include <vector>

using namespace sc_core;

class QMU;

SC_MODULE(PPS_CRDT_SHAP) {
public:
  sc_in<bool> mqm_clk;
  sc_in<bool> rst_n;

  sc_in<bool> slot_4;
  sc_in<bool> slot_8;
  sc_in<bool> slot_16;
  sc_in<bool> slot_32;

  sc_fifo<QueueData> credit_status;

  sc_out<bool> pps_ready;
  sc_fifo<QueueData> pps_in_data;
  /** [0]=merge，[1]=leaf cross，[2]=vf cross，[3]=vm cross */
  sc_fifo<QueueData> enque_fifo[4];

  sc_biguint<1024> vm_valid;
  sc_biguint<1024> vf_valid;

  using PpsWfq = mqm_shap_detail::PpsWfqQueues;

  PpsWfq leaf_wfq_inqueues[MAX_LEAFS];
  PpsWfq leaf_wfq_outqueues[MAX_LEAFS];
  uint32_t leaf_count[MAX_LEAFS];

  PpsWfq vf_wfq_inqueues[1024];
  PpsWfq vf_wfq_outqueues[1024];
  uint32_t vf_count[1024];

  PpsWfq vm_wfq_inqueues[1024];
  PpsWfq vm_wfq_outqueues[1024];
  uint32_t vm_count[1024];

  SC_CTOR(PPS_CRDT_SHAP)
      : slot_4("slot_4"), slot_8("slot_8"), slot_16("slot_16"),
        slot_32("slot_32"), credit_status("credit_status"),
        pps_ready("pps_ready") {
    SC_THREAD(Thread_enque_scan);
    sensitive << mqm_clk.pos();
    dont_initialize();

    SC_THREAD(Thread_enque_process);
    sensitive << slot_16.pos();
    dont_initialize();

    SC_METHOD(Method_initialize_pps);
    sensitive << rst_n.neg();
    dont_initialize();

    SC_METHOD(Method_update_tokens);
    sensitive << slot_4.pos();
    dont_initialize();

    SC_METHOD(Method_pps_crdt_grant_tick);
    sensitive << slot_16.pos();
    dont_initialize();
  }

  void Thread_enque_scan();
  void Thread_enque_process();

  void Method_initialize_pps();
  void Method_update_tokens();
  void Method_pps_crdt_grant_tick();

  void sync_leaf_attach_from_qmu(const QMU &qmu);

  bool get_ready_status() const { return ready_flag; }

  /* ---- PPS_SHAP 单桶 token（VM/VF/LEAF 三级）---- */
  sc_dt::sc_uint<32> vm_token[MAX_VMS];
  sc_dt::sc_uint<32> vf_token[MAX_VFS];
  sc_dt::sc_uint<32> leaf_token[MAX_LEAFS];

  sc_dt::sc_uint<32> vm_rate_cfg[MAX_VMS];
  sc_dt::sc_uint<32> vf_rate_cfg[MAX_VFS];
  sc_dt::sc_uint<32> leaf_rate_cfg[MAX_LEAFS];

  CRC_SPACE::CrsStatus leaf_crs_status[MAX_LEAFS];
  CRC_SPACE::CrsStatus vf_crs_status[MAX_VFS];
  CRC_SPACE::CrsStatus vm_crs_status[MAX_VMS];

  sc_dt::sc_uint<16> vm_vf_scan_interval;
  sc_dt::sc_uint<16> leaf_scan_interval;

  sc_dt::sc_uint<32> dropped_packets;
  sc_dt::sc_uint<32> shaped_packets;
  bool ready_flag;

private:
  std::vector<uint8_t> leaf_inflight_bitmap_;
  std::vector<uint8_t> crs_fifo_bitmap_;
  std::deque<QueueData> crs_trigger_fifo_;

  std::vector<CRC_SPACE::CrsStatus> leaf_crs_ram_;
  std::vector<CRC_SPACE::CrsStatus> leaf_qmu_crs_;
  std::vector<sc_dt::sc_uint<32>> leaf_pps_surplus_;
  std::vector<sc_dt::sc_uint<10>> leaf_parent_vf_;
  std::vector<sc_dt::sc_uint<10>> leaf_parent_vm_;

  uint32_t pps_cfg_pause_cycles_{0};
  uint32_t pps_auth_pulse_div_{0};
  uint32_t pps_grant_rr_leaf_{0};
  uint32_t pps_grant_rr_vf_{0};
  uint32_t pps_grant_rr_vm_{0};
  uint32_t pps_shadow_cfg_hash_{0};
  bool pps_cfg_detect_init_{false};

  sc_dt::sc_uint<64> pps_vm_vf_cycle_counter_{0};
  sc_dt::sc_uint<64> pps_leaf_cycle_counter_{0};

  void ensure_pps_side_tables();
  bool try_push_crs_trigger(const QueueData &qd);
  void merge_crs_try_output();
  void detect_pps_cfg_change();

  void update_vm_vf_tokens();
  void update_leaf_tokens();
  void update_crs_status();
  void calculate_token_addition(sc_dt::sc_uint<32> &token_balance,
                                sc_dt::sc_uint<32> rate_cfg,
                                sc_dt::sc_uint<32> max_depth, uint32_t factor_reg,
                                uint32_t factor_nominal,
                                uint32_t pps_vf_token_track_vf = UINT32_MAX);
  void refresh_grant_budgets();

  /** CRDT 按需：优先 leaf 发授权，否则 VM→VF→LEAF 推进一步。返回是否执行了动作。 */
  bool crdt_try_grant_or_propagate_one();

  sc_dt::sc_uint<4> vm_grant_budget[1024];
  sc_dt::sc_uint<4> vf_grant_budget[1024];
  sc_dt::sc_uint<4> leaf_grant_budget[MAX_LEAFS];
};

#endif /* PPS_CRDT_SHAP_H */
