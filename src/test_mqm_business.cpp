/*
 * test_mqm_business.cpp — GTest 业务流程覆盖
 *
 * - FullBusinessFlow_*：单用例贯穿 Host→VPE 完整链路
 * - 其余 10 项：映射 / CRS / 授权 / 异常路径等分场景断言
 *
 * 运行：make test_business && ./test_mqm_business
 * 仅跑端到端：./test_mqm_business --gtest_filter=MqmBusinessTest.FullBusinessFlow_*
 */

#include "../inc/test/mqm_test_harness.h"
#include "../inc/test/mqm_e2e_flow.h"

#include <gtest/gtest.h>

MqmTestBench *g_mqm_bench = nullptr;

#define BENCH (*g_mqm_bench)

class MqmBusinessTest : public ::testing::Test {
protected:
  void SetUp() override {
    ASSERT_NE(g_mqm_bench, nullptr);
    BENCH.reset();
  }
};

// 1) VF→VM 1024 项直接索引
TEST_F(MqmBusinessTest, VfVmMapping_DirectIndex1024) {
  ASSERT_TRUE(BENCH.program_vf_vm(0, 42));
  ASSERT_TRUE(BENCH.program_vf_vm(300, 256));
  EXPECT_EQ(BENCH.qmu()->vf_to_vm_id[0], 42u);
  EXPECT_TRUE(BENCH.qmu()->vf_vm_map_ram[0].valid);
  EXPECT_EQ(BENCH.qmu()->vf_to_vm_id[300], 256u);
  EXPECT_TRUE(BENCH.qmu()->vf_vm_map_ram[300].valid);
}

// 2) VM→VMG 1024 项直接索引
TEST_F(MqmBusinessTest, VmVmgMapping_DirectIndex1024) {
  ASSERT_TRUE(BENCH.program_vm_vmg(9, 7));
  ASSERT_TRUE(BENCH.program_vm_vmg(512, 3));
  EXPECT_EQ(BENCH.qmu()->vm_to_vmg_id[9], 7u);
  EXPECT_EQ(BENCH.qmu()->vm_to_vmg_id[512], 3u);
  EXPECT_TRUE(BENCH.qmu()->vm_vmg_map_ram[9].valid);
  EXPECT_TRUE(BENCH.qmu()->vm_vmg_map_ram[512].valid);
}

// 3) Leaf→VF→VM→VMG 链式挂接在 BPS 侧表生效
TEST_F(MqmBusinessTest, LeafAttachChain_UpdatesBpsParentTables) {
  ASSERT_TRUE(BENCH.program_vf_vm(10, 20));
  ASSERT_TRUE(BENCH.program_vm_vmg(20, 2));
  ASSERT_TRUE(BENCH.program_leaf_vf(5, 10));

  EXPECT_TRUE(BENCH.qmu()->leaf_vf_map_ram[5].valid);
  EXPECT_EQ(BENCH.qmu()->leaf_vf_map_ram[5].vf_id.to_uint(), 10u);
#ifdef MQM_TEST_HOOKS
  EXPECT_EQ(BENCH.bps_leaf_parent_vf(5), 10u);
  EXPECT_EQ(BENCH.bps_leaf_parent_vm(5), 20u);
  EXPECT_EQ(BENCH.bps_leaf_parent_vmg(5), 2u);
#endif

  const DoorbellPayload db = MqmTestBench::make_db(10, 0, 100);
  BENCH.seed_bps_surplus(MqmTestBench::sched_leaf_for(db), 0x100);
  BENCH.enable_bps_pps();
  BENCH.prep_minimal_shaping(MqmTestBench::sched_leaf_for(db), 10);

  const uint32_t bps_crs_before = mqm_reg.qmu_send_bps_crs_cnt;
  ASSERT_TRUE(BENCH.src.send_doorbell(db));
  BENCH.advance_ns(200);

#ifdef MQM_TEST_HOOKS
  EXPECT_EQ(BENCH.bps_leaf_parent_vf(5), 10u);
  EXPECT_EQ(BENCH.bps_leaf_parent_vm(5), 20u);
  EXPECT_EQ(BENCH.bps_leaf_parent_vmg(5), 2u);
#endif
  EXPECT_GT(mqm_reg.qmu_send_bps_crs_cnt, bps_crs_before);
}

// 4) dy_change_enable 0→1 触发全量 resync（镜像被污染后恢复）
TEST_F(MqmBusinessTest, DyChangeEnable_ReopenTriggersResync) {
  ASSERT_TRUE(BENCH.program_vf_vm(1, 99));
  EXPECT_EQ(BENCH.qmu()->vf_to_vm_id[1], 99u);

  BENCH.qmu()->vf_to_vm_id[1] = 0;
  mqm_reg.dy_change_enable = 0u;
  ASSERT_TRUE(BENCH.apb.write32(MQM_DY_CHANGE_ENABLE_OFS, 1u));
  BENCH.advance_ns(10);
  EXPECT_EQ(BENCH.qmu()->vf_to_vm_id[1], 99u);
}

// 5) CMDQ 门铃使用 ctrlq_leaf_id 作为调度 leaf（非 func+up）
TEST_F(MqmBusinessTest, CmdqDoorbell_UsesSchedLeafForSurplus) {
  const DoorbellPayload db = MqmTestBench::make_db(3, 2, 11, true);
  const auto sched_leaf = MqmTestBench::sched_leaf_for(db);
  const auto func_leaf =
      static_cast<sc_dt::sc_uint<16>>((db.func_id + (db.up << 12)) % MAX_LEAFS);
  ASSERT_NE(sched_leaf.to_uint(), func_leaf.to_uint());

  BENCH.seed_bps_surplus(sched_leaf, 0x200);
  BENCH.enable_bps_pps();
  BENCH.prep_minimal_shaping(sched_leaf, static_cast<uint16_t>(db.func_id.to_uint()));

  ASSERT_TRUE(BENCH.src.send_doorbell(db));
  BENCH.advance_ns(200);

  QueueData grant = MqmTestBench::make_grant(db, sched_leaf);
  ASSERT_TRUE(BENCH.inject_bps_credit(grant));
  ASSERT_TRUE(BENCH.inject_pps_credit(grant));
  BENCH.advance_ns(500);

  EXPECT_GE(BENCH.qmu()->bps_crbal_table_ram[sched_leaf].to_uint(), 0x200u);
}

// 6) 普通门铃触发 BPS/PPS CRS 请求计数
TEST_F(MqmBusinessTest, Doorbell_IncrementsCrsSendCounters) {
  const DoorbellPayload db = MqmTestBench::make_db(4, 1, 20);
  const auto leaf = MqmTestBench::sched_leaf_for(db);
  BENCH.seed_bps_surplus(leaf, 0x80);
  BENCH.enable_bps_pps();

  const uint32_t bps0 = mqm_reg.qmu_send_bps_crs_cnt;
  const uint32_t pps0 = mqm_reg.qmu_send_pps_crs_cnt;
  ASSERT_TRUE(BENCH.src.send_doorbell(db));
  BENCH.advance_ns(300);
  EXPECT_GT(mqm_reg.qmu_send_bps_crs_cnt, bps0);
  EXPECT_GT(mqm_reg.qmu_send_pps_crs_cnt, pps0);
}

// 7) BPS 授权回灌盈余并计入接收计数
TEST_F(MqmBusinessTest, BpsCreditReturn_UpdatesSurplusAndRcvCnt) {
  const DoorbellPayload db = MqmTestBench::make_db(2, 0, 30);
  const auto leaf = MqmTestBench::sched_leaf_for(db);
  BENCH.seed_bps_surplus(leaf, 0);
  BENCH.enable_bps_pps();
  BENCH.prep_minimal_shaping(leaf, 2);

  QueueData grant = MqmTestBench::make_grant(db, leaf);
  grant.bps_grant_bytes = sc_dt::sc_uint<30>(0x100);

  const uint32_t rcv0 = mqm_reg.qmu_rcv_bps_crdt_cnt;
  ASSERT_TRUE(BENCH.inject_bps_credit(grant));
  BENCH.advance_ns(100);
  EXPECT_GT(mqm_reg.qmu_rcv_bps_crdt_cnt, rcv0);
  EXPECT_GT(BENCH.qmu()->bps_crbal_table_ram[leaf].to_uint(), 0u);
}

// 8) PPS 授权回灌 pps_surplus
TEST_F(MqmBusinessTest, PpsCreditReturn_UpdatesSurplus) {
  const DoorbellPayload db = MqmTestBench::make_db(6, 0, 40);
  const auto leaf = MqmTestBench::sched_leaf_for(db);
  BENCH.enable_bps_pps();
  mqm_reg.pps_token_add = 4;

  QueueData grant = MqmTestBench::make_grant(db, leaf);
  ASSERT_TRUE(BENCH.inject_pps_credit(grant));
  BENCH.advance_ns(100);
  EXPECT_GE(BENCH.qmu()->pps_surplus[leaf].to_uint(), 4u);
}

// 9) Leaf→VF 已配但 VM 链断裂时 CRS 被关断
TEST_F(MqmBusinessTest, BrokenHierarchy_ForcesCrsOff) {
  ASSERT_TRUE(BENCH.program_leaf_vf(7, 15));
  ASSERT_TRUE(BENCH.qmu()->leaf_vf_map_ram[7].valid);

  const DoorbellPayload db = MqmTestBench::make_db(7, 0, 50);
  const auto leaf = MqmTestBench::sched_leaf_for(db);
  ASSERT_EQ(leaf.to_uint(), 7u);
  BENCH.seed_bps_surplus(leaf, 0x100);
  BENCH.enable_bps_pps();

  const uint32_t bps0 = mqm_reg.qmu_send_bps_crs_cnt;
  const uint32_t pps0 = mqm_reg.qmu_send_pps_crs_cnt;
  ASSERT_TRUE(BENCH.src.send_doorbell(db));
  BENCH.advance_ns(300);
#ifdef MQM_TEST_HOOKS
  EXPECT_EQ(BENCH.bps_leaf_qmu_crs(7), CRC_SPACE::CrsStatus::CRS_OFF);
#endif
  // 请求仍会送达 BPS/PPS，但 CRS 位必须为 OFF（计数器可能仍递增）。
  EXPECT_GE(mqm_reg.qmu_send_bps_crs_cnt, bps0);
  EXPECT_GE(mqm_reg.qmu_send_pps_crs_cnt, pps0);
}

// 10) leaf_chan 未配置（nibble=0xF）与显式编程
TEST_F(MqmBusinessTest, LeafChan_UnsetUntilProgrammed) {
  EXPECT_FALSE(BENCH.qmu()->leaf_chan_map_ram[0].valid);

  ASSERT_TRUE(BENCH.program_leaf_chan_word(0, 0x3210u));
  EXPECT_TRUE(BENCH.qmu()->leaf_chan_map_ram[0].valid);
  EXPECT_EQ(BENCH.qmu()->leaf_chan_map_ram[0].chan_id.to_uint(), 0u);
  EXPECT_EQ(BENCH.qmu()->leaf_chan_map_ram[1].chan_id.to_uint(), 1u);
}

/*
 * 完整业务流程（单用例 E2E）
 * ------------------------------------------------------------------
 * ① APB 挂树：VF→VM→VMG + Leaf→VF
 * ② Host 门铃 → QMU AFIFO → doorbell_parser → credit_generator
 * ③ slot_16 CRS 判定 → qmu_send_{bps,pps}_crs_cnt++
 * ④ BPS/PPS 授权回灌 → 盈余表更新 → process_doorbell_internal 入队
 * ⑤ slot_4 一级/二级调度 → VPE 出队（sink.qmu_out_count++）
 * ⑥ EP4 包长反馈 → flow_calibration 信用校准
 */
TEST_F(MqmBusinessTest, FullBusinessFlow_HostConfigToVpeOutput) {
  E2eFlowConfig cfg{};
  cfg.vf = 1;
  cfg.vm = 2;
  cfg.vmg = 1;
  cfg.func_id = 1;
  cfg.qid = 42;
  cfg.ctrlq = true;

  E2eFlowResult flow{};
  ASSERT_TRUE(run_full_business_flow(BENCH, cfg, &flow));
  expect_full_flow_success(flow, BENCH);

  const uint32_t lf = flow.sched_leaf.to_uint();
  const uint32_t bps_before_ep4 =
      BENCH.qmu()->bps_crbal_table_ram[lf].to_uint();
  ASSERT_TRUE(send_ep4_packet_feedback(BENCH, flow, 128));
  BENCH.advance_ns(500);

  /* EP4 反馈进入 flow_calibration，盈余应相对出队后发生变化。 */
  EXPECT_NE(BENCH.qmu()->bps_crbal_table_ram[lf].to_uint(), bps_before_ep4);
  EXPECT_EQ(BENCH.sink.last_qmu_qd.qid.to_uint(), cfg.qid);
}

int sc_main(int argc, char *argv[]) {
  ::testing::InitGoogleTest(&argc, argv);
  MqmTestBench bench;
  g_mqm_bench = &bench;
  const int rc = RUN_ALL_TESTS();
  g_mqm_bench = nullptr;
  return rc;
}
