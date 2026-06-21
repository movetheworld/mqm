#ifndef MQM_E2E_FLOW_H
#define MQM_E2E_FLOW_H

/*
 * 完整业务流程驱动：APB 挂树 → 门铃 → CRS → BPS/PPS 授权 → 入队 → 调度出队 → VPE。
 * 供 GTest FullBusinessFlow_* 用例调用；各阶段计数在 E2eFlowSnapshot 中留痕便于调试。
 */

#include "mqm_test_harness.h"
#include "../qmu.h"
#include <gtest/gtest.h>

/** 单条端到端流的可配参数（默认值对齐 test_mqm_functionality 用例 5）。 */
struct E2eFlowConfig {
  uint32_t leaf = 0;       /* 挂树 leaf（与 doorbell 解析 leaf 应对齐） */
  uint32_t vf = 1;
  uint32_t vm = 2;
  uint32_t vmg = 1;
  uint16_t func_id = 1;
  uint8_t up = 0;
  uint16_t qid = 9;
  bool ctrlq = true;       /* true：走 CMDQ 高优先，易贯通一级调度 */
  uint32_t seed_bps = 0x100;
  uint32_t pps_token_add = 4;
  uint32_t bps_grant_bytes = 0; /* 0 表示用 credit_init_value 默认 */
  uint64_t wait_after_db_ns = 200;
  uint64_t wait_after_grant_ns = 2000;
  bool inject_credits = true;
};

/** 流程起点的寄存器 / 输出快照（与结束后对比）。 */
struct E2eFlowSnapshot {
  uint32_t qmu_out_before = 0;
  uint32_t total_in_before = 0;
  uint32_t send_bps_before = 0;
  uint32_t send_pps_before = 0;
  uint32_t rcv_bps_before = 0;
  uint32_t rcv_pps_before = 0;
  uint32_t bps_surplus_before = 0;
  uint32_t pps_surplus_before = 0;

  static E2eFlowSnapshot capture(MqmTestBench &bench, uint32_t leaf) {
    E2eFlowSnapshot s;
    s.qmu_out_before = bench.sink.qmu_out_count;
    s.total_in_before = mqm_reg.qmu_total_in_cnt;
    s.send_bps_before = mqm_reg.qmu_send_bps_crs_cnt;
    s.send_pps_before = mqm_reg.qmu_send_pps_crs_cnt;
    s.rcv_bps_before = mqm_reg.qmu_rcv_bps_crdt_cnt;
    s.rcv_pps_before = mqm_reg.qmu_rcv_pps_crdt_cnt;
    const uint32_t lf = leaf % MAX_LEAFS;
    s.bps_surplus_before =
        bench.qmu()->bps_crbal_table_ram[lf].to_uint();
    s.pps_surplus_before = bench.qmu()->pps_surplus[lf].to_uint();
    return s;
  }
};

/** 端到端执行结果（供断言与日志）。 */
struct E2eFlowResult {
  DoorbellPayload db{};
  sc_dt::sc_uint<16> sched_leaf{0};
  E2eFlowSnapshot snap{};
  bool programmed = false;
  uint32_t vf = 0;
  uint32_t vm = 0;
  uint32_t vmg = 0;
};

inline bool program_hierarchy(MqmTestBench &bench, const E2eFlowConfig &cfg) {
  return bench.program_vf_vm(cfg.vf, cfg.vm) &&
         bench.program_vm_vmg(cfg.vm, cfg.vmg) &&
         bench.program_leaf_vf(cfg.leaf, cfg.vf);
}

/** 阶段 1–4：挂树、使能、门铃、CRS；阶段 5–6：授权回灌与调度（可选注入）。 */
inline bool run_full_business_flow(MqmTestBench &bench, const E2eFlowConfig &cfg,
                                   E2eFlowResult *out) {
  if (out == nullptr)
    return false;

  out->programmed = program_hierarchy(bench, cfg);
  if (!out->programmed)
    return false;

  out->vf = cfg.vf;
  out->vm = cfg.vm;
  out->vmg = cfg.vmg;
  out->db = MqmTestBench::make_db(cfg.func_id, cfg.up, cfg.qid, cfg.ctrlq);
  out->sched_leaf = MqmTestBench::sched_leaf_for(out->db);

  if (cfg.ctrlq) {
    /* CMDQ 路径：调度 leaf 由 ctrlq_leaf_id 决定，挂树 leaf 需与之一致。 */
    const uint32_t sched_lf = out->sched_leaf.to_uint();
    if (sched_lf != (cfg.leaf % MAX_LEAFS)) {
      if (!bench.program_leaf_vf(sched_lf, cfg.vf))
        return false;
    }
  } else {
    EXPECT_EQ(out->sched_leaf.to_uint(), cfg.leaf % MAX_LEAFS)
        << "非 CMDQ 时 func_id+up 应对齐 cfg.leaf";
  }

  bench.seed_bps_surplus(out->sched_leaf, cfg.seed_bps);
  bench.enable_bps_pps();
  mqm_reg.pps_token_add = cfg.pps_token_add;
  bench.prep_minimal_shaping(out->sched_leaf, cfg.func_id);

  out->snap = E2eFlowSnapshot::capture(bench, out->sched_leaf.to_uint());

  if (!bench.src.send_doorbell(out->db))
    return false;
  bench.advance_ns(cfg.wait_after_db_ns);

  if (cfg.inject_credits) {
    QueueData grant = MqmTestBench::make_grant(out->db, out->sched_leaf);
    grant.bps_grant_bytes = sc_dt::sc_uint<30>(cfg.bps_grant_bytes);
    if (!bench.inject_bps_credit(grant))
      return false;
    if (!bench.inject_pps_credit(grant))
      return false;
    bench.advance_ns(cfg.wait_after_grant_ns);
  }
  return true;
}

/** 阶段 7：EP4 包长反馈（出队后信用校准）。 */
inline bool send_ep4_packet_feedback(MqmTestBench &bench,
                                     const E2eFlowResult &flow,
                                     uint16_t pkt_len) {
  FeedbackPayload fb{};
  fb.fb_valid = true;
  fb.len = sc_dt::sc_uint<16>(pkt_len);
  fb.leaf_id = flow.sched_leaf;
  fb.func_id = sc_dt::sc_uint<16>(flow.db.func_id.to_uint());
  fb.chan_id = sc_dt::sc_uint<8>(0);
  fb.recircle_flag = false;

  tlm::tlm_generic_payload trans;
  sc_time delay = SC_ZERO_TIME;
  FeedbackPayload tmp = fb;
  trans.set_command(tlm::TLM_WRITE_COMMAND);
  trans.set_address(0);
  trans.set_data_ptr(reinterpret_cast<unsigned char *>(&tmp));
  trans.set_data_length(sizeof(tmp));
  bench.src.ep4_src_socket->b_transport(trans, delay);
  return trans.get_response_status() == tlm::TLM_OK_RESPONSE;
}

/** 对完整流程结果做标准断言（失败时 GTest 打印字段名）。 */
inline void expect_full_flow_success(const E2eFlowResult &flow,
                                     MqmTestBench &bench) {
  const E2eFlowSnapshot &s = flow.snap;
  const uint32_t lf = flow.sched_leaf.to_uint();

  EXPECT_GE(mqm_reg.qmu_total_in_cnt, s.total_in_before + 1u);
  EXPECT_GT(mqm_reg.qmu_send_bps_crs_cnt, s.send_bps_before);
  EXPECT_GT(mqm_reg.qmu_send_pps_crs_cnt, s.send_pps_before);
  EXPECT_GT(mqm_reg.qmu_rcv_bps_crdt_cnt, s.rcv_bps_before);
  EXPECT_GT(mqm_reg.qmu_rcv_pps_crdt_cnt, s.rcv_pps_before);

  EXPECT_GT(bench.qmu()->bps_crbal_table_ram[lf].to_uint(), s.bps_surplus_before);
  EXPECT_GT(bench.qmu()->pps_surplus[lf].to_uint(), s.pps_surplus_before);

  EXPECT_GT(bench.sink.qmu_out_count, s.qmu_out_before);
  EXPECT_EQ(bench.sink.last_qmu_qd.qid.to_uint(), flow.db.qid.to_uint());
  EXPECT_EQ(bench.sink.last_qmu_qd.ctrlq, flow.db.ctrlq);

#ifdef MQM_TEST_HOOKS
  EXPECT_EQ(bench.bps_leaf_parent_vf(lf), flow.vf);
  EXPECT_EQ(bench.bps_leaf_parent_vm(lf), flow.vm);
  EXPECT_EQ(bench.bps_leaf_parent_vmg(lf), flow.vmg);
#endif
}

#endif /* MQM_E2E_FLOW_H */
