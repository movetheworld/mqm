#ifndef QMU_H
#define QMU_H

/*
 * ============================================================================
 * QMU — 队列管理单元仿真：门铃解析、二级链表、CRS、BPS/PPS 额度表
 * ============================================================================
 * Thread_doorbell_parser / Thread_bps_credit_table；slot_4/16 上 Method_* 节拍进程。
 * 将门铃展开为 QueueData 并分送 BPS/PPS。
 * ============================================================================
 */

// QH0 DoorbellPayload — 门铃 AFIFO 载荷；与 QueueData 字段映射在 crs_generation。
// QH1 FeedbackPayload / BdFeedbackPayload — EP4/BD 反馈仿真结构。
// QH2 HwLeafLinkedList / QLinkList — QMU 内存级链表管理器公开成员。
// QH3 credit_generator — sc_fifo 连接 crs_generation 与 doorbell_parser。
// QH4 bps_crbal_table_ram / pps_surplus — 整形闭环核心 RAM。
// QH5 结束 qmu.h 行注释附录。

#include "list_leaf.h"
#include "list_q.h"
#include "systemc.h"
#include "tlm.h"
#include "tlm_utils/simple_initiator_socket.h"
#include "tlm_utils/simple_target_socket.h"
#include "wqm.h"
#include <cstddef>
#include <iostream>

// Doorbell transaction structure
struct DoorbellPayload {
  bool db_valid;
  sc_dt::sc_uint<8> port_id;
  sc_dt::sc_uint<16> func_id;
  sc_dt::sc_uint<3> up;
  sc_dt::sc_uint<16> qid;
  sc_dt::sc_uint<4> qtype;
  bool ctrlq;
  sc_dt::sc_uint<16> cnt;

  DoorbellPayload() : db_valid(false), cnt(0) {}
};

// Define output stream operator for DoorbellPayload
inline std::ostream &operator<<(std::ostream &os, const DoorbellPayload &db) {
  os << "DoorbellPayload(db_valid=" << db.db_valid << ", port_id=" << db.port_id
     << ", func_id=" << db.func_id << ", up=" << db.up << ", qid=" << db.qid
     << ", qtype=" << db.qtype << ", ctrlq=" << db.ctrlq << ", cnt=" << db.cnt
     << ")";
  return os;
}

// Feedback structures
struct FeedbackPayload {
  bool fb_valid;
  sc_dt::sc_uint<16> len;
  sc_dt::sc_uint<8> chan_id;
  sc_dt::sc_uint<16> leaf_id;
  sc_dt::sc_uint<16> func_id;
  bool recircle_flag;

  FeedbackPayload() : fb_valid(false), recircle_flag(false) {}
};

struct BdFeedbackPayload {
  bool enq_valid;
  bool deq_valid;
  sc_dt::sc_uint<16> bd_num;
  sc_dt::sc_uint<8> chan_id;
  sc_dt::sc_uint<16> func_id;

  BdFeedbackPayload() : enq_valid(false), deq_valid(false) {}
};

// Mapping tables
struct VfVmMapping {
  sc_dt::sc_uint<10> vm_id;
  bool valid;

  VfVmMapping() : vm_id(0), valid(false) {}
};

struct VmVmgMapping {
  sc_dt::sc_uint<10> vmg_id;
  bool valid;

  VmVmgMapping() : vmg_id(0), valid(false) {}
};

struct LeafVfMapping {
  sc_dt::sc_uint<10> vf_id;
  bool valid;

  LeafVfMapping() : vf_id(0), valid(false) {}
};

struct LeafVmMapping {
  sc_dt::sc_uint<10> vm_id;
  bool valid;

  LeafVmMapping() : vm_id(0), valid(false) {}
};

struct LeafChanMapping {
  sc_dt::sc_uint<4> chan_id;
  bool valid;

  LeafChanMapping() : chan_id(0), valid(false) {}
};

SC_MODULE(QMU) {
public:
  // Clock and Reset
  sc_core::sc_in<bool> mqm_clk;
  sc_core::sc_in<bool> rst_n;

  // Timing signals from TC
  sc_core::sc_in<bool> slot_4;
  sc_core::sc_in<bool> slot_8;
  sc_core::sc_in<bool> slot_16;
  sc_core::sc_in<bool> slot_32;

  // Credit status from BPS/PPS
  sc_core::sc_fifo_in<QueueData> bps_credit_status;
  sc_core::sc_fifo_in<QueueData> pps_credit_status;

  sc_fifo_out<QueueData> bps_request_port;
  sc_fifo_out<QueueData> pps_request_port;
  // Ready signal
  sc_core::sc_out<bool> qmu_ready;

  // TLM sockets
  tlm_utils::simple_target_socket<QMU> vpe_db_in_socket;
  tlm_utils::simple_initiator_socket<QMU> vpe_db_out_socket;

  // Constructor
  SC_CTOR(QMU)
      : slot_4("slot_4"), slot_8("slot_8"), slot_16("slot_16"),
        slot_32("slot_32"), bps_credit_status("bps_credit_status"),
        pps_credit_status("pps_credit_status"), qmu_ready("qmu_ready"),
        vpe_db_in_socket("vpe_db_in_socket"),
        vpe_db_out_socket("vpe_db_out_socket") {
    // Register TLM transport
    vpe_db_in_socket.register_b_transport(this, &QMU::vpe_db_transport);

    // ----- SC_THREAD（时钟域线程，相邻注册便于对照）-----
    SC_THREAD(Thread_doorbell_parser);
    sensitive << mqm_clk.pos();
    SC_THREAD(Thread_bps_credit_table);
    sensitive << mqm_clk.pos();

    // ----- SC_METHOD（敏感列表进程，相邻注册便于对照）-----
    SC_METHOD(Method_initialize_ram);
    sensitive << rst_n.neg();
    SC_METHOD(Method_host_db_afifo_commit);
    sensitive << mqm_clk.pos();
    dont_initialize();
    SC_METHOD(Method_sched_pipeline_advance);
    sensitive << mqm_clk.pos();
    dont_initialize();
    SC_METHOD(Method_crs_generation);
    sensitive << slot_16.pos();
    SC_METHOD(Method_queue_management);
    sensitive << slot_4.pos();
    SC_METHOD(Method_flow_calibration);
    sensitive << slot_4.pos();
    SC_METHOD(Method_chan_management);
    sensitive << mqm_clk.pos();
  }

  // TLM transport method
  void vpe_db_transport(tlm::tlm_generic_payload & trans,
                        sc_core::sc_time & delay);

  // ----- SC_THREAD 进程入口 -----
  void Thread_doorbell_parser();
  void Thread_bps_credit_table();

  // ----- SC_METHOD 进程入口 -----
  void Method_initialize_ram();
  /** RTL：ingress  staging → host_db_afifo 写口（clk 上升沿 1 拍延迟）。 */
  void Method_host_db_afifo_commit();
  /** RTL：L1 pick → L2 dequeue → VPE out 三级流水，每级 ≥1 clk。 */
  void Method_sched_pipeline_advance();
  void Method_crs_generation();
  void Method_queue_management();
  void Method_flow_calibration();
  void Method_chan_management();
  /** 从 sched_ram tree 表刷新 QMU 映射 RAM 镜像。 */
  void sync_from_sched_tree_ram();
  /** 取 leaf 对应 chan_id（4bit）；未配置返回 0。 */
  sc_dt::sc_uint<4> leaf_chan_id_of(uint32_t leaf_id) const;
  bool update_ep4_afifo(FeedbackPayload& fb_data);
  void handle_bd_feedback(const BdFeedbackPayload &bd_fb);
  // Internal state and storage using new list structures
  HwLeafLinkedList leaf_manager; // VF/LEAF level linked list manager (一级链表)
  QLinkList queue_manager;       // QID level linked list manager (二级链表)

  // AFIFO for cross-clock domain synchronization
  DoorbellPayload host_db_afifo[512];        // Host doorbell AFIFO
  FeedbackPayload ep4_fb_afifo[512];         // EP4 CDC AFIFO (EP4 写侧)
  FeedbackPayload ep4_fb_fifo[2048];           // EP4 同步 FIFO (TC 读侧)
  sc_dt::sc_uint<32> epeg_enq_fb_afifo[512]; // EPEG ENQ feedback AFIFO
  sc_dt::sc_uint<32> epeg_deq_fb_afifo[512]; // EPEG DEQ feedback AFIFO

  // VF/VM/VMG mapping RAM（sync 自 mqm_sched_ram tree 表，便于测试断言）
  VfVmMapping vf_vm_map_ram[MAX_VFS];
  VmVmgMapping vm_vmg_map_ram[MAX_VMS];
  LeafVfMapping leaf_vf_map_ram[MAX_LEAFS];
  LeafVmMapping leaf_vm_map_ram[MAX_LEAFS];
  LeafChanMapping leaf_chan_map_ram[MAX_LEAFS];

  // Packet counting RAM
  sc_dt::sc_uint<28>
      vf_pkt_cnt_ram[MAX_VFS]; // Per-VF packet count by func_id (28bit)
  sc_dt::sc_uint<28>
      leaf_pkt_cnt_ram[MAX_LEAFS]; // Per-leaf packet count (28bit)
  /** 已解析待授权/入队的 leaf 在途深度，供 CRS 与 leaf_pkt_cnt 合计队列值。 */
  sc_dt::sc_uint<28> leaf_pending_pkt_cnt_ram[MAX_LEAFS];
  sc_dt::sc_uint<16>
      bnic_queue_pkt_cnt_ram[16384]; // BNIC queue packet count (16bit)
  sc_dt::sc_uint<10>
      rnic_queue_pkt_cnt_ram[131072]; // RNIC queue packet count (10bit)
  sc_dt::sc_uint<1>
      cb_queue_pkt_cnt_ram[131072]; // Callback queue packet count (1bit)

  // Queue management RAM
  sc_dt::sc_uint<13> leaf_list_ram[MAX_LEAFS]; // LEAF list next pointer (13bit)
  sc_dt::sc_uint<1>
      leaf_list_flag_ram[MAX_LEAFS]; // LEAF list in-queue flag (1bit)

  // Queue list RAM (二级链表)
  sc_dt::sc_uint<15>
      queue_list_head_ram[MAX_LEAFS]; // QID list head pointer (15bit)
  sc_dt::sc_uint<15>
      queue_list_tail_ram[MAX_LEAFS]; // QID list tail pointer (15bit)
  sc_dt::sc_uint<15>
      queue_list_body_ram[16384]; // QID list next pointer (15bit)
  sc_dt::sc_uint<15> queue_list_cnt_ram[MAX_LEAFS]; // Queue count (15bit)
  sc_dt::sc_uint<1> queue_list_flag_ram[32768];     // QID in-queue flag (1bit)

  // Authorization and calibration RAM
  sc_dt::sc_uint<30>
      bps_crbal_table_ram[MAX_LEAFS]; // BPS credit balance table (30bit)

  // CRS status for each leaf
  CRC_SPACE::CrsStatus crs_status[MAX_LEAFS];

  // PPS 令牌盈余（与 mqm_regs.h pps_crs_fsm_th 迟滞比较，用于发往 PPS_CRDT 的 CRS）
  sc_dt::sc_uint<32> pps_surplus[MAX_LEAFS];

  // Channel management
  sc_dt::sc_uint<16> chan_bd_usage[NUM_CHANNELS]; // BD usage per channel
  sc_dt::sc_uint<16>
      chan_bd_threshold[NUM_CHANNELS];  // BD threshold per channel
  bool chan_flow_control[NUM_CHANNELS]; // Flow control per channel

  uint32_t vf_to_vm_id[MAX_VFS];
  uint32_t vm_to_vmg_id[MAX_VMS];
  /** leaf→vm 链式缓存（sync 自 sched_ram tree 表）。 */
  uint32_t leaf_to_vm_id[MAX_LEAFS];
  /** @deprecated 使用 leaf_vf_map_ram；保留 flat 索引供旧测试。 */
  uint32_t leaf_tree_vf_[MAX_LEAFS];
  // CMDQ special channel
  sc_dt::sc_uint<16> cmdq_head;
  sc_dt::sc_uint<16> cmdq_tail;
  sc_dt::sc_uint<16> max_cmdq_entries;

  // Statistics
  sc_dt::sc_uint<32> doorbell_in_count;  // Total doorbell input counter
  sc_dt::sc_uint<32> doorbell_out_count; // Total doorbell output counter
  sc_dt::sc_uint<32> host_ap_counter;    // HOST/AP independent counter
  sc_dt::sc_uint<32> ecc_error_count;    // ECC error counter
  bool ready_flag;

private:
  // Helper methods
  sc_dt::sc_uint<32> local_to_global_qid(sc_dt::sc_uint<16> local_qid,
                                         sc_dt::sc_uint<16> func_id,
                                         sc_dt::sc_uint<4> qtype);
  bool add_to_vf_list(const DoorbellPayload &db, bool ctrlq);
  bool add_to_queue_list(const DoorbellPayload &db);
  void try_promote_leaf_to_level1(sc_dt::sc_uint<16> leaf_id);
  void maybe_requeue_l1_after_pop(const LeafData &data, index_t group_id,
                                  sc_dt::sc_uint<16> leaf_id);
  bool host_port_backpressure_active() const;
  void sync_queue_list_cnt_ram(sc_dt::sc_uint<16> leaf_id);
  void update_credit_balance(sc_dt::sc_uint<16> leaf_id,
                             sc_dt::sc_uint<16> actual_len,
                             unsigned chan_id);
  bool surplus_gate_pass(const DoorbellPayload &db) const;
  bool process_doorbell_internal(const QueueData &db);
  void update_enqueue_pkt_counters(const DoorbellPayload &db);
  void try_promote_one_bucket(sc_dt::sc_uint<16> list_leaf);
  void sync_vf_list_stat();
  void sync_queue_list_hw_ram(sc_dt::sc_uint<16> leaf_id);
  void schedule_level1(); // CMDQ and channel scheduling
  bool schedule_level2_dequeue(QueueData &out); // L2 pop + 预扣，不发 VPE

  void handle_pkt_feedback(const FeedbackPayload &pkt_fb);
  void chan_bd_fc_replenish(unsigned chan_id);
  bool drain_ep4_afifo_to_sync_fifo();
  void update_ep4_feedback_path_empty();
  void update_flow_control();
  void update_bd_resources(const BdFeedbackPayload &bd_fb);
  void apply_bps_credit_to_surplus_table(const QueueData &bps_qd);
  void apply_pps_credit_surplus(const QueueData &pps_qd);
  CRC_SPACE::CrsStatus pps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id) const;
  void update_bps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id);
  sc_dt::sc_uint<28> leaf_crs_queue_depth(sc_dt::sc_uint<16> leaf_id) const;
  void scan_bps_crs_round_robin();
  bool pending_enqueue_push(const QueueData &qd);
  bool pending_enqueue_pop(QueueData &qd);
  void sync_chan_bd_threshold_from_regs();
  void refresh_qmu_fifo_status();

  // AFIFO management
  sc_dt::sc_uint<9> host_db_wr_ptr; // Write pointer for host_db_afifo
  sc_dt::sc_uint<9> host_db_rd_ptr; // Read pointer for host_db_afifo
  /** RTL ingress：TLM 先写 staging，下一 clk 提交 AFIFO。 */
  DoorbellPayload host_db_staging_{};
  bool host_db_staging_valid_{false};
  uint64_t host_db_staging_accept_ns_{0};
  uint64_t host_db_afifo_last_wr_ns_{0};
  sc_dt::sc_uint<9> ep4_afifo_wr_ptr; // Write pointer for ep4_fb_afifo
  sc_dt::sc_uint<9> ep4_afifo_rd_ptr; // Read pointer for ep4_fb_afifo
  sc_dt::sc_uint<11> ep4_fb_wr_ptr; // Write pointer for ep4_fb_fifo
  sc_dt::sc_uint<11> ep4_fb_rd_ptr; // Read pointer for ep4_fb_fifo
  bool afifo_full[5];               // Flags for AFIFO full condition
  bool afifo_empty[5];              // Flags for AFIFO empty condition
  /** 本 slot_4 内一级调度选中的 VF/leaf，供二级读 head 出队。 */
  QueueData lvl1_sched_pick_;
  bool lvl1_sched_valid_{false};
  uint64_t lvl1_pick_ns_{0};
  QueueData sched_l2_data_{};
  bool sched_l2_valid_{false};
  uint64_t sched_l2_done_ns_{0};
  sc_fifo<DoorbellPayload> credit_generator;
  /** 入队汇报 4 拍限速：非 0 时本拍不可再 process_doorbell_internal。 */
  sc_dt::sc_uint<4> enqueue_rate_cnt_{0};
  QueueData pending_enqueue_q_[32];
  uint32_t pending_enqueue_head_{0};
  uint32_t pending_enqueue_tail_{0};
  /** slot_16 每拍 RR 扫描 CRS 的起始 leaf（每拍扫 512，约 16 拍覆盖 8192 leaf）。 */
  sc_dt::sc_uint<16> crs_leaf_scan_rr_{0};

};

#endif /* QMU_H */
