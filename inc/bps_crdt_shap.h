#ifndef BPS_CRDT_SHAP_H
#define BPS_CRDT_SHAP_H

/*
 * ============================================================================
 * BPS_CRDT_SHAP — 字节速率整形（BPS）+ CRDT 授权 SystemC 模块
 * ============================================================================
 * 对外连接（MQM 顶层绑定）
 *   mqm_clk, rst_n；slot_4/8/16/32 与 QMU 同源时序控制器。
 *   bps_in_data：QMU crs_generation 的 BPS 侧 QueueData（crs、bps_surplus、树 id）。
 *   credit_status：额度回写 QMU（fifo 非阻塞语义）。
 *   enque_fifo[0..4]：merge 输出与 VM/VF/Leaf 交叉 FIFO。
 *
 * 线程 / 方法（敏感表见 SC_CTOR）
 *   SC_THREAD: Thread_enque_scan / Thread_enque_process / Thread_deque_process。
 *   SC_METHOD: Method_initialize_bps / Method_update_tokens / Method_bps_auth_generator_tick。
 *
 * 状态数组（公开，便于测试台断言）
 *   vmg_single_token + vm/vf/leaf CIR/EIR token；各层 rate_cfg；各层 crs_status。
 *
 * 私有
 *   CRS/XIR FIFO、飞行/占用位图、门铃侧表、merge_rr_phase_、授权分频与配置停顿。
 * 实现细节与数据流编号见 src/bps_crdt_shap.cpp 文件头「数据面要点」。
 * ============================================================================
 */

// BH0 SC_THREAD enque_scan — QMU → BPS 入口。
// BH1 SC_THREAD enque_process / deque_process — 整形管线主循环。
// BH2 SC_METHOD update_tokens / bps_auth_generator_tick — 节拍敏感方法。
// BH3 credit_status — sc_fifo 深度由 SystemC 默认构造决定，测试需足够余量。
// BH4 结束 bps_crdt_shap.h 行注释附录。

#include "systemc.h"
#include "tlm.h"
#include "tlm_utils/simple_initiator_socket.h"
#include "tlm_utils/simple_target_socket.h"
#include "wqm.h"
#include <cstdint>
#include <deque>
#include <vector>
#include "list_q.h"

using namespace sc_core;

class QMU;

// CRS (Credit Reservation Status) state

SC_MODULE(BPS_CRDT_SHAP) {
public:
  // Clock and Reset
  sc_in<bool> mqm_clk;
  sc_in<bool> rst_n;

  // Timing signals from TC
  sc_in<bool> slot_4;
  sc_in<bool> slot_8;
  sc_in<bool> slot_16;
  sc_in<bool> slot_32;

  // Output status signal
  sc_fifo<QueueData> credit_status;

  // Ready signal
  sc_fifo<QueueData> bps_in_data;
  sc_fifo<QueueData> enque_fifo[5];

  sc_uint<4> vmg_valid;
  sc_biguint<1024> vm_valid;
  sc_biguint<1024> vf_valid;

  std::vector<QueueData> leaf_wfq_inqueues[MAX_LEAFS][2][8];
  std::vector<QueueData> leaf_wfq_outqueues[MAX_LEAFS][2][8];
  uint32_t leaf_count[MAX_LEAFS];
  std::vector<QueueData> vf_wfq_inqueues[1024][2][8];
  std::vector<QueueData> vf_wfq_outqueues[1024][2][8];
  uint32_t vf_count[1024];
  std::vector<QueueData> vm_wfq_inqueues[1024][2][8];
  std::vector<QueueData> vm_wfq_outqueues[1024][2][8];
  uint32_t vm_count[1024];
  std::vector<QueueData> vmg_wfq_inqueues[4][2][8];
  uint32_t vmg_count[4];
  // Constructor
  SC_CTOR(BPS_CRDT_SHAP)
      : slot_4("slot_4"), slot_8("slot_8"), slot_16("slot_16"),
        slot_32("slot_32"), credit_status("credit_status") {
    // ----- SC_THREAD -----
    SC_THREAD(Thread_enque_scan);
    sensitive << mqm_clk.pos();
    dont_initialize();
    SC_THREAD(Thread_enque_process);
    sensitive << slot_16.pos();
    dont_initialize();
    SC_THREAD(Thread_deque_process);
    sensitive << mqm_clk.pos();
    dont_initialize();

    // ----- SC_METHOD -----
    SC_METHOD(Method_initialize_bps);
    sensitive << rst_n.neg();
    SC_METHOD(Method_update_tokens);
    sensitive << slot_4.pos();
    SC_METHOD(Method_bps_auth_generator_tick);
    sensitive << slot_16.pos();
  }

  // ----- SC_THREAD 进程入口 -----
  void Thread_enque_scan();
  void Thread_enque_process();
  void Thread_deque_process();

  // ----- SC_METHOD 进程入口 -----
  void Method_initialize_bps();
  void Method_update_tokens();
  void Method_bps_auth_generator_tick();
  /** 树 RAM 变更后从 QMU 映射镜像刷新 leaf 挂接侧表。 */
  void sync_leaf_attach_from_qmu(const QMU &qmu);

#ifdef MQM_TEST_HOOKS
  uint32_t test_leaf_parent_vf(uint32_t leaf) const {
    const uint32_t lf = leaf % MAX_LEAFS;
    return static_cast<uint32_t>(leaf_parent_vf_[lf].to_uint());
  }
  uint32_t test_leaf_parent_vm(uint32_t leaf) const {
    const uint32_t lf = leaf % MAX_LEAFS;
    return static_cast<uint32_t>(leaf_parent_vm_[lf].to_uint());
  }
  uint32_t test_leaf_parent_vmg(uint32_t leaf) const {
    const uint32_t lf = leaf % MAX_LEAFS;
    return static_cast<uint32_t>(leaf_parent_vmg_[lf].to_uint());
  }
  CRC_SPACE::CrsStatus test_leaf_qmu_crs(uint32_t leaf) const {
    const uint32_t lf = leaf % MAX_LEAFS;
    return leaf_qmu_crs_[lf];
  }
#endif

  /* ---- 整形 token 池（slot_4 update_tokens 累加，出队/授权时消耗，顶到 sched_ram 解析的桶深）---- */

  /** VMG 单路 token：授权产生器注入、vmg 出队时扣减；与 VMG CIR 速率/桶深配合。 */
  sc_dt::sc_uint<32> vmg_single_token[MAX_VMGS];
  /** VM 承诺速率（CIR）token 池：vm 出队消耗，update_vm_vf_tokens 按速率配置加注。 */
  sc_dt::sc_uint<32> vm_cir_token[MAX_VMS];
  /** VM 超额速率（EIR）token 池：CIR 用尽后可走 EIR 路径消耗。 */
  sc_dt::sc_uint<32> vm_eir_token[MAX_VMS];
  /** VF CIR token 池：vf 出队下灌 leaf 时消耗。 */
  sc_dt::sc_uint<32> vf_cir_token[MAX_VFS];
  /** VF EIR token 池：与 vf_cir 二选一消耗（由门铃 cir/eir 选择决定）。 */
  sc_dt::sc_uint<32> vf_eir_token[MAX_VFS];
  /** Leaf CIR token 池：leaf 出队发授权前消耗；XIR 入队门控亦查此池。 */
  sc_dt::sc_uint<32> leaf_cir_token[MAX_LEAFS];
  /** Leaf EIR token 池：leaf 选 EIR 时消耗。 */
  sc_dt::sc_uint<32> leaf_eir_token[MAX_LEAFS];

  /* ---- 速率配置影子（间接 RAM/legacy 未命中时的回退输入，resolve_* 查真实 rate/max_depth）---- */

  /** VMG 速率配置字：与 mqm_sched_ram_resolve_vmg_c 配合解析授权上限。 */
  sc_dt::sc_uint<32> vmg_rate_cfg[MAX_VMGS];
  /** VM CIR 速率配置（仿真侧影子，非 CE RAM 直映时的 legacy 输入）。 */
  sc_dt::sc_uint<32> vm_rate_cir_cfg[MAX_VMS];
  /** VM EIR 速率配置。 */
  sc_dt::sc_uint<32> vm_rate_eir_cfg[MAX_VMS];
  /** VF CIR 速率配置。 */
  sc_dt::sc_uint<32> vf_rate_cir_cfg[MAX_VFS];
  /** VF EIR 速率配置。 */
  sc_dt::sc_uint<32> vf_rate_eir_cfg[MAX_VFS];
  /** Leaf CIR 速率配置。 */
  sc_dt::sc_uint<32> leaf_rate_cir_cfg[MAX_LEAFS];
  /** Leaf EIR 速率配置。 */
  sc_dt::sc_uint<32> leaf_rate_eir_cfg[MAX_LEAFS];

  /* ---- CRS 判定结果（update_crs_status 写，refresh_grant_budgets 读；CRS_ON 才允许 grant）---- */

  /** Leaf 级 CRS：QMU 需求 + 盈余阈值 + leaf token 是否充足综合结果。 */
  CRC_SPACE::CrsStatus leaf_crs_status[MAX_LEAFS];
  /** VF 级 CRS：下属 leaf 有授权需求且 vf token 满足速率比较时为 ON。 */
  CRC_SPACE::CrsStatus vf_crs_status[MAX_VFS];
  /** VM 级 CRS：聚合 vm_need 与 vm CIR/EIR token。 */
  CRC_SPACE::CrsStatus vm_crs_status[MAX_VMS];
  /** VMG 级 CRS：聚合 vmg_need 与 vmg_single_token。 */
  CRC_SPACE::CrsStatus vmg_crs_status[MAX_VMGS];

private:
  /* ---- 文档 §2.4.2.1.2：CRS/XIR 触发与合流（按 leaf 索引，ensure_bps_side_tables 懒分配）---- */

  /** leaf 飞行位图：某 leaf 已在 enque_fifo[0] 合流输出、尚未 leaf 出队完成时为 1，防重复合流。 */
  std::vector<uint8_t> leaf_inflight_bitmap_;
  /** CRS 触发 FIFO 占用位图：该 leaf 已在 crs_trigger_fifo_ 中排队（同 leaf 去重）。 */
  std::vector<uint8_t> crs_fifo_bitmap_;
  /** XIR 触发 FIFO 占用位图：该 leaf 已在 xir_fifo_ 中排队（同 leaf 去重）。 */
  std::vector<uint8_t> xir_fifo_bitmap_;
  /** CRS 触发队列：QMU CRS 翻转且非 OFF 时入队，供 merge_rr 合流到 enque_fifo[0]。 */
  std::deque<QueueData> crs_trigger_fifo_;
  /** XIR 触发队列：CRS 非 OFF 且 leaf CIR/EIR token 可用时入队，与 CRS FIFO RR 交替合流。 */
  std::deque<QueueData> xir_trigger_fifo_;

  /** 本模块记录的 leaf 上次 CRS（与 QMU 快照比较，避免重复推 CRS FIFO）。 */
  std::vector<CRC_SPACE::CrsStatus> leaf_crs_ram_;
  /** QMU 门铃快照：enque_scan 写入的 crs，供 update_crs_status / 授权器判断需求。 */
  std::vector<CRC_SPACE::CrsStatus> leaf_qmu_crs_;
  /** QMU 门铃快照：bps_surplus（与 bps_crbal_table_ram 一致），盈余门控与授权阈值。 */
  std::vector<sc_dt::sc_uint<30>> leaf_bps_surplus_;
  /** 门铃携带的层级映射：该 leaf 所属 VF，聚合 vf_need 时用。 */
  std::vector<sc_dt::sc_uint<10>> leaf_parent_vf_;
  /** 门铃携带的层级映射：该 leaf 所属 VM。 */
  std::vector<sc_dt::sc_uint<10>> leaf_parent_vm_;
  /** 门铃携带的层级映射：该 leaf 所属 VMG，bps_auth_generator_tick RR 扫描用。 */
  std::vector<sc_dt::sc_uint<10>> leaf_parent_vmg_;

  /** CRS/XIR 合流 RR 相位：0 优先 CRS，1 优先 XIR（shap_merge_rr_output 严格交替）。 */
  uint32_t merge_rr_phase_{0};
  /** 整形 CSR 变更后的停顿拍数：非 0 时 update_tokens/授权 tick 暂停，避免改表与授权交叠。 */
  uint32_t bps_cfg_pause_cycles_{0};
  /** 授权产生器 slot_16 分频计数：与 bps_auth_rate_n/m 配合，每 N 拍尝试注入 vmg_single_token。 */
  uint32_t bps_auth_pulse_div_{0};
  /** VMG 授权 RR 起始下标：bps_auth_generator_tick 每成功注入一次后递增。 */
  uint32_t bps_auth_rr_vmg_{0};
  /** BPS 相关 CSR 异或指纹：detect_bps_cfg_change 与上次比较，变化则拉满停顿周期。 */
  uint32_t bps_shadow_cfg_hash_{0};
  /** 配置指纹是否已初始化：复位后首次 tick 只采样不触发停顿。 */
  bool bps_cfg_detect_init_{false};

  void ensure_bps_side_tables();
  bool try_push_crs_trigger(const QueueData &qd);
  bool try_push_xir_trigger(const QueueData &qd);
  void merge_rr_try_output();
  bool xir_mux_leaf_tokens_ok(const QueueData &qd, uint32_t leaf) const;
  void detect_bps_cfg_change();

  void update_vm_vf_tokens();
  void update_leaf_tokens();
  void update_crs_status(QueueData &bd);
  void calculate_token_addition(sc_dt::sc_uint<32> &token_balance,
                                sc_dt::sc_uint<32> rate_cfg,
                                sc_dt::sc_uint<32> max_depth, uint32_t factor_reg,
                                uint32_t factor_nominal);
  void refresh_grant_budgets();

  /** 解耦 deque_process / enque_process 主循环，降低嵌套深度。 */
  void deque_round_leaf(uint32_t &sch_leaf_id, QueueData &qd);
  void deque_round_vf(uint32_t &sch_vf_id, QueueData &qd);
  void deque_round_vm(uint32_t &sch_vm_id, QueueData &qd);
  void deque_round_vmg(uint32_t &sch_vmg_id, QueueData &qd);

  /** 各 VMG 本拍可出队次数预算（0/1）：由 refresh_grant_budgets 根据 vmg_crs_status
   *  与 vmg_single_token、bps_vmg_shap_en 刷新；deque_round_vmg 每 pop 成功减 1。 */
  sc_dt::sc_uint<4> vmg_grant_budget[MAX_VMGS];
  /** 各 VM 本拍可下灌 WFQ 次数预算（0 或 1+权重附加）：CRS_ON 且 CIR/EIR token
   *  可用时置位；deque_round_vm 消耗后下推 vf_wfq_outqueues。 */
  sc_dt::sc_uint<4> vm_grant_budget[1024];
  /** 各 VF 本拍可下灌 WFQ 次数预算（0 或 1+权重附加）：逻辑同 vm_grant_budget。 */
  sc_dt::sc_uint<4> vf_grant_budget[1024];
  /** 各 Leaf 本拍可向 QMU 写 credit_status 的出队预算（0 或 1+权重附加）：
   *  CRS_ON 且 leaf token 可用时允许 deque_round_leaf 弹出并下发 BPS 授权字节。 */
  sc_dt::sc_uint<4> leaf_grant_budget[MAX_LEAFS];
};

#endif /* BPS_CRDT_SHAP_H */

