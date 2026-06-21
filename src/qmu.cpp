#include "../inc/qmu.h"
#include <iostream>
#include "../inc/mqm_regs.h"
#include "../inc/mqm_sched_ram.h"
#include "../inc/mqm_pipeline_trace.h"

namespace MT = mqm_trace;

namespace {
const sc_core::sc_time kQmuDoorbellIngressDelay(1, sc_core::SC_NS);
} // namespace

/*
 * QMU 流程总览（与《MQM_流程设计.md》对齐）
 * ------------------------------------------------------------
 * 1) 门铃写入：
 *    - vpe_db_transport() 负责把外部门铃写入 host_db_afifo。
 *    - 做长度检查、门限检查、写指针推进和状态寄存器刷新。
 *
 * 2) 门铃解析：
 *    - doorbell_parser() 在时钟驱动下消费 host_db_afifo。
 *    - 更新 leaf/queue 在途计数，并把门铃送入 credit_generator。
 *
 * 3) CRS 生成：
 *    - crs_generation() 在 slot_16 节拍上处理一条门铃请求。
 *    - 先计算 BPS CRS（empty/rel/abs 三阈值），再计算 PPS 迟滞 CRS。
 *    - 根据 crdt_en / pps_shap_sys / crs_force_normal 进行最终门控。
 *
 * 4) 授权回收与入队：
 *    - bps_credit_table() 同步读取 BPS/PPS 授权返回。
 *    - 双开模式下必须 leaf/qid/ctrlq 一致才允许 process_doorbell_internal()。
 *    - 授权同时会写回盈余表（BPS 字节盈余 + PPS 令牌盈余）。
 *
 * 5) 一级链表 / 二级链表：
 *    - add_to_vf_list() 管一级 leaf 链表，含 CMDQ 特殊路径。
 *    - add_to_queue_list() 管二级 qid 队列。
 *
 * 6) 调度与出队（RTL 三级流水，每级 ≥1 clk）：
 *    - queue_management() 每 slot_4 执行 schedule_level1（L1 选 leaf）。
 *    - Method_sched_pipeline_advance() 在 clk.pos：L2 出队预扣 → 下一拍 VPE 发送。
 *    - schedule_level1：CMDQ 严格优先 + 普通通道 SP/RR。
 *    - schedule_level2_dequeue：BPS/BD/PPS 预扣与计数递减，结果暂存 pre_vpe_out。
 *
 * 7) 反馈校准：
 *    - flow_calibration() 消费 EP4 反馈，修正 credit 与 BD 使用量。
 *    - handle_bd_feedback() 处理 BD 反馈并更新通道流控。
 *
 * 8) 寄存器一致性：
 *    - 代码内所有门限/使能策略都尽量以 mqm_reg 寄存器配置为准。
 *    - 关键计数行为通过 mqm_reg.*_cnt 对外暴露，便于联调观测。
 *
 * 调试建议：
 *    - 门铃 stuck：先查 host_db_afifo 空满与 doorbell_parser 是否每拍执行。
 *    - CRS 不翻转：对照 crs_empty_threshold / leaf_pkt_cnt_ram / bps_crbal_table_ram。
 *    - 整形无 credit：确认 BPS/PPS credit_status 双 fifo 与 bps_credit_table 配对读。
 * ------------------------------------------------------------
 */

/*
 * QMU 模块内仿真常量（与 qmu.h 中数组深度 / 成员宽度一致）
 * ----------------------------------------------------------------
 * kHostDbFifoDepth     host_db_afifo[512]；vpe_db_transport / doorbell_parser 环深
 * kEp4FbAfifoDepth     ep4_fb_afifo[512]；EP4 TLM 写侧 CDC 入口（update_ep4_afifo）
 * kEp4FbFifoDepth      ep4_fb_fifo[2048]；TC 侧同步 FIFO（flow_calibration 消费）
 * kLeafTreeVfUnset     sync_from_sched_tree_ram 中 leaf_tree_vf_[] 无有效 VF 时的哨兵
 * kLeafChanUnsetNibble mqm_sched_ram_leaf_chan_nibble==本值时 leaf_chan_map_ram[].valid=false
 * kCrsLeafScanPerSlot  Method_crs_generation(slot_16) 每拍 RR 调用 update_bps_crs_for_leaf 次数
 * kPendingEnqueueDepth pending_enqueue_q_[32]；bps_credit_table 入队限速溢出环（SCHEDULING_RATE）
 */
constexpr unsigned int kHostDbFifoDepth = 512;
constexpr unsigned int kEp4FbAfifoDepth = 512;
constexpr unsigned int kEp4FbFifoDepth = 2048;
constexpr uint32_t kLeafTreeVfUnset = 0xFFFFu;
constexpr uint32_t kLeafChanUnsetNibble = 0xFu;
constexpr unsigned kCrsLeafScanPerSlot = 512u;
constexpr unsigned kPendingEnqueueDepth = 32u;

namespace {

/* tree_vf_vm_from_ram — 从 VF→VM tree RAM 读单个 VF 的 VM 索引。 */
uint32_t tree_vf_vm_from_ram(uint32_t vf_id, bool *valid_out) {
  const uint32_t vf = vf_id % MAX_VFS;
  const uint32_t vm =
      static_cast<uint32_t>(mqm_sched_ram_read_vf_vm_tree_raw(vf));
  if (valid_out)
    *valid_out = (vm != 0u && vm < MAX_VMS);
  return (vm != 0u && vm < MAX_VMS) ? vm : 0u;
}

/* tree_leaf_vf_from_ram — 从 Leaf→VF tree RAM 原始字解出单个 leaf 的 VF 索引。 */
uint32_t tree_leaf_vf_from_ram(uint32_t leaf_id, bool *valid_out) {
  const uint32_t lf = leaf_id % MAX_LEAFS;
  const uint32_t w = (lf >> 2) & 0x7ffu;
  const unsigned lane = static_cast<unsigned>(lf & 3u);
  const uint64_t pack = mqm_sched_ram_read_leaf_vf_tree_raw(w);
  const uint32_t vf =
      static_cast<uint32_t>((pack >> static_cast<unsigned>(lane * 12)) &
                            0xfffu);
  if (valid_out)
    *valid_out = (vf != 0u && vf < MAX_VFS);
  return (vf != 0u && vf < MAX_VFS) ? vf : 0u;
}

/* has_valid_payload — 校验 TLM 事务载荷指针非空且长度不小于 min_len。
 * 参数：trans — TLM 通用载荷；min_len — 要求的最小字节数。
 * 返回：合法为 true。
 */
inline bool has_valid_payload(const tlm::tlm_generic_payload &trans,
                              unsigned int min_len) {
  return trans.get_data_ptr() != nullptr && trans.get_data_length() >= min_len;
}

/* make_leaf_id — 由 VF func_id 与 up 位拼出 leaf 索引（func_id + up<<12）。
 * 参数：func_id — 虚拟功能号；up — 上行端口编号（3bit）。
 */
inline sc_dt::sc_uint<16> make_leaf_id(sc_dt::sc_uint<16> func_id,
                                       sc_dt::sc_uint<3> up) {
  return (func_id + (up << 12));
}

/* resolve_leaf_id — 从门铃解析调度用 leaf_id；CMDQ 走 ctrlq_leaf_id，否则 make_leaf_id。
 * 参数：db — 门铃载荷。
 */
inline sc_dt::sc_uint<16> resolve_leaf_id(const DoorbellPayload &db) {
  if (db.ctrlq) {
    return static_cast<sc_dt::sc_uint<16>>(mqm_reg.ctrlq_leaf_id & 0xffffu) %
           MAX_LEAFS;
  }
  return make_leaf_id(db.func_id, db.up) % MAX_LEAFS;
}

/* surplus_leaf_for_gate — 授权盈余桶门控所用的 leaf，与调度 leaf 一致。 */
inline sc_dt::sc_uint<16> surplus_leaf_for_gate(const DoorbellPayload &db) {
  return resolve_leaf_id(db);
}

/* doorbell_from_queue_data — QueueData 转 DoorbellPayload，用于二级链表回放门铃。
 * 参数：qd — 队列节点数据。
 */
inline DoorbellPayload doorbell_from_queue_data(const QueueData &qd) {
  DoorbellPayload db;
  db.port_id = qd.port_id;
  db.func_id = qd.func_id;
  db.qid = qd.qid;
  db.qtype = qd.qtype;
  db.ctrlq = qd.ctrlq;
  db.up = qd.up;
  db.cnt = qd.cnt;
  db.db_valid = true;
  return db;
}

/* make_leaf_data — 由门铃与 leaf_id 构造一级链表节点 LeafData。
 * 参数：db — 门铃载荷；leaf_id — 目标 leaf 索引。
 */
inline LeafData make_leaf_data(const DoorbellPayload &db, sc_dt::sc_uint<16> leaf_id) {
  LeafData data;
  data.leaf_id = leaf_id;
  data.vf_id = db.func_id;
  data.func_id = db.func_id;
  data.qid = db.qid;
  data.up = db.up;
  data.qtype = db.qtype;
  data.ctrlq = db.ctrlq;
  data.cnt = db.cnt;
  data.valid = true;
  return data;
}

/* make_queue_data_from_db — 门铃转 QueueData，供二级链表入队。
 * 参数：db — 门铃载荷；leaf_id — 所属 leaf。
 */
inline QueueData make_queue_data_from_db(const DoorbellPayload &db,
                                         sc_dt::sc_uint<16> leaf_id) {
  QueueData qdata;
  qdata.qid = db.qid;
  qdata.func_id = db.func_id;
  qdata.qtype = db.qtype;
  qdata.ctrlq = db.ctrlq;
  qdata.valid = true;
  qdata.cnt = db.cnt;
  qdata.leaf_id = leaf_id;
  qdata.vm_id = 0;
  qdata.up = db.up;
  qdata.port_id = db.port_id;
  return qdata;
}

/* make_queue_data_from_leaf — LeafData 转 QueueData，供一级调度选中后出队。
 * 参数：data — 一级链表节点。
 */
inline QueueData make_queue_data_from_leaf(const LeafData &data) {
  QueueData qdata;
  qdata.qid = data.qid;
  qdata.func_id = data.func_id;
  qdata.qtype = data.qtype;
  qdata.ctrlq = data.ctrlq;
  qdata.valid = true;
  qdata.cnt = data.cnt;
  qdata.leaf_id = data.leaf_id;
  qdata.vm_id = data.vm_id;
  qdata.up = data.up;
  qdata.port_id = 0;
  return qdata;
}

/* half_u32_pair — 从 32bit 寄存器对中取低 16 或高 16 半字。
 * 参数：pair — 32bit 打包值；half_idx — 0 取低半字，非 0 取高半字。
 */
inline uint16_t half_u32_pair(uint32_t pair, unsigned half_idx) {
  return static_cast<uint16_t>(
      (half_idx != 0u) ? ((pair >> 16) & 0xffffu) : (pair & 0xffffu));
}

/* bd_predec_bds_for_chan — 读 chan_pre_dec_set_* 寄存器，返回该通道出队预扣 BD 数。
 * 参数：chan — 通道号（0..NUM_CHANNELS-1）。
 */
inline uint32_t bd_predec_bds_for_chan(unsigned chan) {
  if (chan >= NUM_CHANNELS) {
    return 0u;
  }
  uint32_t w = 0;
  switch (chan / 4u) {
  case 0:
    w = mqm_reg.chan_pre_dec_set_0123;
    break;
  case 1:
    w = mqm_reg.chan_pre_dec_set_4567;
    break;
  case 2:
    w = mqm_reg.chan_pre_dec_set_89ab;
    break;
  default:
    w = mqm_reg.chan_pre_dec_set_cdef;
    break;
  }
  return (w >> ((chan % 4u) * 8u)) & 0xffu;
}

/* credit_predec_for_chan — 读 credit_dec_value_* 寄存器，返回该通道 BPS 信用预扣字节数。
 * 参数：chan — 通道号（0..NUM_CHANNELS-1）。
 */
inline sc_dt::sc_uint<16> credit_predec_for_chan(unsigned chan) {
  uint32_t pair = 0;
  switch (chan / 2u) {
  case 0:
    pair = mqm_reg.credit_dec_value_01;
    break;
  case 1:
    pair = mqm_reg.credit_dec_value_23;
    break;
  case 2:
    pair = mqm_reg.credit_dec_value_45;
    break;
  case 3:
    pair = mqm_reg.credit_dec_value_67;
    break;
  case 4:
    pair = mqm_reg.credit_dec_value_89;
    break;
  case 5:
    pair = mqm_reg.credit_dec_value_ab;
    break;
  case 6:
    pair = mqm_reg.credit_dec_value_cd;
    break;
  default:
    pair = mqm_reg.credit_dec_value_ef;
    break;
  }
  const uint16_t v = half_u32_pair(pair, static_cast<unsigned>(chan & 1u));
  return sc_dt::sc_uint<16>(v);
}

/* ring_fifo_used — 计算环形 FIFO 当前已用深度（写指针相对读指针）。
 * 参数：wr — 写指针；rd — 读指针；depth — FIFO 深度。
 */
inline unsigned ring_fifo_used(unsigned wr, unsigned rd, unsigned depth) {
  if (wr >= rd) {
    return wr - rd;
  }
  return depth - (rd - wr);
}

/* host_db_afifo_prog_assert — 从 host_db_afifo_prog_cfg 提取将满上门限（bit25:16）。
 * 参数：cfg — 寄存器配置字。
 */
inline unsigned host_db_afifo_prog_assert(const uint32_t cfg) {
  return (cfg >> 16) & 0x3ffu;
}

/* host_db_afifo_prog_negate — 从 host_db_afifo_prog_cfg 提取将满下门限（bit9:0）。
 * 参数：cfg — 寄存器配置字。
 */
inline unsigned host_db_afifo_prog_negate(const uint32_t cfg) {
  return cfg & 0x3ffu;
}

/* host_db_afifo_full_state — 判断 host 门铃 AFIFO 是否处于将满/物理满（背压条件）。
 * 参数：wr_ptr — 写指针；rd_ptr — 读指针。
 * 返回：应背压为 true。
 */
inline bool host_db_afifo_full_state(sc_dt::sc_uint<9> wr_ptr,
                                     sc_dt::sc_uint<9> rd_ptr) {
  const unsigned wr_u = wr_ptr.to_uint();
  const unsigned rd_u = rd_ptr.to_uint();
  const unsigned u = ring_fifo_used(wr_u, rd_u, kHostDbFifoDepth);
  const uint32_t ac = mqm_reg.host_db_afifo_prog_cfg;
  unsigned al = host_db_afifo_prog_assert(ac);
  const unsigned nl = host_db_afifo_prog_negate(ac);
  if (al > kHostDbFifoDepth - 1u) {
    al = kHostDbFifoDepth - 1u;
  }
  const bool phys_full =
      ((wr_ptr + 1) % kHostDbFifoDepth) == rd_ptr;
  if (phys_full) {
    return true;
  }
  if (al == 0u) {
    return false;
  }
  if (nl > 0u && nl < al && u < nl) {
    return false;
  }
  return u >= al;
}
} // namespace

/* ep4_ring_fifo_used — EP4 反馈环形 FIFO 已用深度计算（同 ring_fifo_used 语义）。
 * 参数：wr — 写指针；rd — 读指针；depth — FIFO 深度。
 */
static unsigned ep4_ring_fifo_used(unsigned wr, unsigned rd, unsigned depth) {
  if (wr >= rd) {
    return wr - rd;
  }
  return depth - (rd - wr);
}

/* ep4_push_blocked_by_prog — 按 prog_cfg 将满门限判断 EP4 FIFO 下一写是否被阻塞。
 * 参数：wr_before — 写前指针；rd_ptr — 读指针；ac — 将满配置；depth — FIFO 深度。
 */
static bool ep4_push_blocked_by_prog(sc_dt::sc_uint<11> wr_before,
                                     sc_dt::sc_uint<11> rd_ptr, uint32_t ac,
                                     unsigned depth) {
  const sc_dt::sc_uint<11> wr_next = (wr_before + 1) % depth;
  const unsigned wr_n = wr_next.to_uint();
  const unsigned rd_u = rd_ptr.to_uint();
  const unsigned u = ep4_ring_fifo_used(wr_n, rd_u, depth);
  unsigned al = (ac >> 16) & 0x7ffu;
  const unsigned nl = ac & 0x7ffu;
  if (al > depth - 1u) {
    al = depth - 1u;
  }
  if (al == 0u) {
    return false;
  }
  if (nl > 0u && nl < al && u < nl) {
    return false;
  }
  return u >= al;
}

/* ep4_afifo_cannot_accept_write — EP4 CDC AFIFO 是否不可再写（物理满或 afifo prog 将满）。
 * 参数：wr_ptr — AFIFO 写指针；rd_ptr — AFIFO 读指针。
 */
static bool ep4_afifo_cannot_accept_write(sc_dt::sc_uint<9> wr_ptr,
                                          sc_dt::sc_uint<9> rd_ptr) {
  if (((wr_ptr + 1) % kEp4FbAfifoDepth) == rd_ptr) {
    return true;
  }
  const sc_dt::sc_uint<11> wr11 = wr_ptr;
  const sc_dt::sc_uint<11> rd11 = rd_ptr;
  if (ep4_push_blocked_by_prog(wr11, rd11, mqm_reg.ep4_fb_afifo_prog_cfg,
                               kEp4FbAfifoDepth)) {
    return true;
  }
  return false;
}

/* ep4_sync_fifo_cannot_accept_write — EP4 同步 FIFO 是否不可再写（物理满或 fifo prog 将满）。
 * 参数：wr_ptr — 同步 FIFO 写指针；rd_ptr — 同步 FIFO 读指针。
 */
static bool ep4_sync_fifo_cannot_accept_write(sc_dt::sc_uint<11> wr_ptr,
                                              sc_dt::sc_uint<11> rd_ptr) {
  if (((wr_ptr + 1) % kEp4FbFifoDepth) == rd_ptr) {
    return true;
  }
  if (ep4_push_blocked_by_prog(wr_ptr, rd_ptr, mqm_reg.ep4_fb_fifo_prog_cfg,
                               kEp4FbFifoDepth)) {
    return true;
  }
  return false;
}

/* sync_from_sched_tree_ram — 从 sched_ram tree 表刷新 QMU 映射 RAM 镜像。
 * 无参数；initialize_ram 末尾及树 RAM 变更后调用。
 */
void QMU::sync_from_sched_tree_ram() {
  for (uint32_t vf = 0; vf < MAX_VFS; ++vf) {
    bool ok = false;
    const uint32_t vm = tree_vf_vm_from_ram(vf, &ok);
    vf_to_vm_id[vf] = vm;
    vf_vm_map_ram[vf].vm_id = sc_dt::sc_uint<10>(vm & 0x3ffu);
    vf_vm_map_ram[vf].valid = ok;
  }

  for (uint32_t vm = 0; vm < MAX_VMS; ++vm) {
    const uint32_t vmg =
        static_cast<uint32_t>(mqm_sched_ram_read_vm_vmg_tree_raw(vm));
    vm_to_vmg_id[vm] = vmg;
    vm_vmg_map_ram[vm].vmg_id = sc_dt::sc_uint<10>(vmg & 0x3ffu);
    vm_vmg_map_ram[vm].valid = (vmg != 0u);
  }

  for (uint32_t leaf = 0; leaf < MAX_LEAFS; ++leaf) {
    bool vf_ok = false;
    const uint32_t vf_raw = tree_leaf_vf_from_ram(leaf, &vf_ok);
    if (vf_ok) {
      leaf_vf_map_ram[leaf].vf_id =
          sc_dt::sc_uint<10>(vf_raw & 0x3ffu);
      leaf_vf_map_ram[leaf].valid = true;
      leaf_tree_vf_[leaf] = vf_raw;
    } else {
      leaf_vf_map_ram[leaf].vf_id = 0;
      leaf_vf_map_ram[leaf].valid = false;
      leaf_tree_vf_[leaf] = kLeafTreeVfUnset;
    }

    bool vm_ok = false;
    uint32_t vm = 0;
    if (vf_ok) {
      vm = tree_vf_vm_from_ram(vf_raw, &vm_ok);
    }
    leaf_to_vm_id[leaf] = vm;
    leaf_vm_map_ram[leaf].vm_id = sc_dt::sc_uint<10>(vm & 0x3ffu);
    leaf_vm_map_ram[leaf].valid = vm_ok;

    const uint32_t ch_nib = mqm_sched_ram_leaf_chan_nibble(leaf) & 0xfu;
    leaf_chan_map_ram[leaf].chan_id = sc_dt::sc_uint<4>(ch_nib);
    leaf_chan_map_ram[leaf].valid = (ch_nib != kLeafChanUnsetNibble);
  }
}

sc_dt::sc_uint<4> QMU::leaf_chan_id_of(uint32_t leaf_id) const {
  const uint32_t lf = leaf_id % MAX_LEAFS;
  if (!leaf_chan_map_ram[lf].valid)
    return sc_dt::sc_uint<4>(0);
  return leaf_chan_map_ram[lf].chan_id;
}

/* vpe_db_transport — TLM 门铃写入口：校验后将 DoorbellPayload 写入 host_db_afifo。
 * 参数：trans — TLM 写事务；delay — 模拟传输延迟（出参累加）。
 */
void QMU::vpe_db_transport(tlm::tlm_generic_payload &trans,
                           sc_core::sc_time &delay) {
  // Handle incoming doorbell from VPE
  if (!rst_n.read() || !ready_flag) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  // 步骤1：解析门铃负载并做最小合法性校验。
  DoorbellPayload *const data_ptr =
      reinterpret_cast<DoorbellPayload *>(trans.get_data_ptr());
  if (!has_valid_payload(trans, sizeof(DoorbellPayload))) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  // 步骤2：根据寄存器门限判断 AFIFO 是否可写（物理空间 + prog_full 门限）。
  // host_db_afifo：物理满 (wr+1)%D==rd；将满门限 host_db_afifo_prog_cfg（bit25:16 上、bit9:0 下）
  const unsigned rd = host_db_rd_ptr.to_uint();
  const unsigned wr = host_db_wr_ptr.to_uint();
  const unsigned used = ring_fifo_used(wr, rd, kHostDbFifoDepth);
  const uint32_t afifo_cfg = mqm_reg.host_db_afifo_prog_cfg;
  unsigned assert_lvl = host_db_afifo_prog_assert(afifo_cfg);
  if (assert_lvl > kHostDbFifoDepth - 1u) {
    assert_lvl = kHostDbFifoDepth - 1u;
  }
  const bool phys_room =
      ((host_db_wr_ptr + 1) % kHostDbFifoDepth) != host_db_rd_ptr;
  const bool below_prog_assert =
      (assert_lvl == 0u) || (used < assert_lvl);

  if (phys_room && below_prog_assert) {
    if (host_db_staging_valid_) {
      trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
      return;
    }
    host_db_staging_ = *data_ptr;
    host_db_staging_valid_ = true;
    host_db_staging_accept_ns_ = MT::now_ns();
    trans.set_response_status(tlm::TLM_OK_RESPONSE);
  } else {
    // 步骤3-异常：不可写直接返回错误，交由上游重试或背压处理。
    std::cout << "AFIFO full" << std::endl;
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
  }
  delay += kQmuDoorbellIngressDelay;
}

/* Method_host_db_afifo_commit — RTL：staging 寄存器在 clk 上升沿 1 拍后写入 host_db_afifo。
 * 与 vpe_db_transport 分离，保证 AFIFO 写比 TLM 接受晚 1 个 clk。
 */
void QMU::Method_host_db_afifo_commit() {
  if (!rst_n.read() || !ready_flag || !host_db_staging_valid_) {
    return;
  }
  if (MT::now_ns() <= host_db_staging_accept_ns_) {
    return;
  }

  const unsigned rd = host_db_rd_ptr.to_uint();
  const unsigned wr = host_db_wr_ptr.to_uint();
  const unsigned used = ring_fifo_used(wr, rd, kHostDbFifoDepth);
  const uint32_t afifo_cfg = mqm_reg.host_db_afifo_prog_cfg;
  unsigned assert_lvl = host_db_afifo_prog_assert(afifo_cfg);
  if (assert_lvl > kHostDbFifoDepth - 1u) {
    assert_lvl = kHostDbFifoDepth - 1u;
  }
  const bool phys_room =
      ((host_db_wr_ptr + 1) % kHostDbFifoDepth) != host_db_rd_ptr;
  const bool below_prog_assert =
      (assert_lvl == 0u) || (used < assert_lvl);

  if (!phys_room || !below_prog_assert) {
    return;
  }

  host_db_afifo[host_db_wr_ptr] = host_db_staging_;
  const uint32_t func_u =
      static_cast<uint32_t>(host_db_staging_.func_id.to_uint());
  const uint32_t qid_u = static_cast<uint32_t>(host_db_staging_.qid.to_uint());
  const uint32_t flow_id = MT::lookup_flow(func_u, qid_u, host_db_staging_.ctrlq);
  MQM_TRACE_EVT("QMU", MT::STG_DB_AFIFO_WR, "write", flow_id, func_u, qid_u, 0,
                0, 0, 0, host_db_staging_.ctrlq,
                static_cast<int32_t>(host_db_staging_.cnt.to_uint()), 0,
                "afifo_push+1clk");

  doorbell_in_count++;
  mqm_reg.qmu_total_in_cnt = static_cast<uint32_t>(doorbell_in_count);

  host_db_wr_ptr = (host_db_wr_ptr + 1) % kHostDbFifoDepth;
  afifo_full[0] = host_db_afifo_full_state(host_db_wr_ptr, host_db_rd_ptr);
  afifo_empty[0] = false;
  host_db_staging_valid_ = false;
  host_db_afifo_last_wr_ns_ = MT::now_ns();
  refresh_qmu_fifo_status();
}

/* pending_enqueue_push — 入队汇报限速溢出时，将 QueueData 压入 32 深 pending 环。
 * 参数：qd — 待延迟入队的授权门铃。
 * 返回：始终 true（满则丢弃最旧条目）。
 */
bool QMU::pending_enqueue_push(const QueueData &qd) {
  uint32_t next = (pending_enqueue_tail_ + 1u) % kPendingEnqueueDepth;
  if (next == pending_enqueue_head_) {
    pending_enqueue_head_ = (pending_enqueue_head_ + 1u) % kPendingEnqueueDepth;
  }
  pending_enqueue_q_[pending_enqueue_tail_] = qd;
  pending_enqueue_tail_ = next;
  return true;
}

/* pending_enqueue_pop — 从 pending 环弹出一条待入队 QueueData。
 * 参数：qd — 出参，弹出的门铃数据。
 * 返回：非空弹出为 true。
 */
bool QMU::pending_enqueue_pop(QueueData &qd) {
  if (pending_enqueue_head_ == pending_enqueue_tail_) {
    return false;
  }
  qd = pending_enqueue_q_[pending_enqueue_head_];
  pending_enqueue_head_ = (pending_enqueue_head_ + 1u) % kPendingEnqueueDepth;
  return true;
}

/* local_to_global_qid — 按 qtype 与 VF 全局映射将 local qid 转为全局 qid。
 * 参数：local_qid — 本地队列号；func_id — VF 号；qtype — 队列类型（BNIC/RNIC/CB）。
 */
sc_dt::sc_uint<32> QMU::local_to_global_qid(sc_dt::sc_uint<16> local_qid,
                                            sc_dt::sc_uint<16> func_id,
                                            sc_dt::sc_uint<4> qtype) {
  const uint32_t vf_ix =
      static_cast<uint32_t>(func_id.to_uint()) % MAX_VFS;
  uint32_t gbase = 0u, gsz = 0u;
  mqm_sched_ram_read_vf_global_qid_map(vf_ix, &gbase, &gsz);
  const uint32_t lq = static_cast<uint32_t>(local_qid.to_uint());
  switch (qtype) {
  case 0:
    return local_qid + QID_GLOBAL_BASE_BNIC;
  case 1:
    if (gsz > 0u && lq < gsz) {
      return sc_dt::sc_uint<32>(gbase + lq);
    }
    return local_qid;
  case 2:
    if (gsz > 0u && lq < gsz) {
      return sc_dt::sc_uint<32>(gbase + lq);
    }
    return local_qid + QID_GLOBAL_BASE_CALLBACK;
  default:
    return local_qid;
  }
}

/* leaf_crs_queue_depth — 计算 leaf CRS 用的队列深度（在途 + pending）。
 * 参数：leaf_id — leaf 索引。
 */
sc_dt::sc_uint<28> QMU::leaf_crs_queue_depth(sc_dt::sc_uint<16> leaf_id) const {
  leaf_id = leaf_id % MAX_LEAFS;
  return leaf_pkt_cnt_ram[leaf_id] + leaf_pending_pkt_cnt_ram[leaf_id];
}

/* update_bps_crs_for_leaf — 按 empty/rel/abs 三阈值与队列深度更新 leaf 的 BPS CRS 状态。
 * 参数：leaf_id — 待更新 leaf 索引。
 */
void QMU::update_bps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id) {
  leaf_id = leaf_id % MAX_LEAFS;

  const uint32_t empty_credit_threshold = mqm_reg.crs_empty_threshold;
  const uint32_t back_log_off_th = mqm_reg.crs_rel_off_th;
  const uint32_t back_off_th = mqm_reg.crs_abs_off_th;
  const sc_dt::sc_uint<28> queue_depth = leaf_crs_queue_depth(leaf_id);

  if (queue_depth == 0u) {
    if (bps_crbal_table_ram[leaf_id] >
        sc_dt::sc_uint<30>(empty_credit_threshold)) {
      crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_OFF;
    } else {
      crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_ON;
    }
    return;
  }

  const sc_dt::sc_uint<32> surplus_u32 =
      sc_dt::sc_uint<32>(bps_crbal_table_ram[leaf_id]);
  const sc_dt::sc_uint<32> depth_u32 = sc_dt::sc_uint<32>(queue_depth);
  if (surplus_u32 > depth_u32 + sc_dt::sc_uint<32>(back_log_off_th)) {
    crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_OFF;
    return;
  }

  if (bps_crbal_table_ram[leaf_id] > sc_dt::sc_uint<30>(back_off_th)) {
    crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_OFF;
  } else {
    crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_ON;
  }
}

/* apply_bps_credit_to_surplus_table — BPS 授权字节回灌 bps_crbal_table_ram（带上限裁剪）。
 * 参数：bps_qd — BPS 授权返回 QueueData（含 bps_grant_bytes）。
 */
void QMU::apply_bps_credit_to_surplus_table(const QueueData &bps_qd) {
  if ((mqm_reg.crdt_en & 1u) == 0u) {
    return;
  }
  const sc_dt::sc_uint<16> lf =
      static_cast<sc_dt::sc_uint<16>>(
          static_cast<uint32_t>(bps_qd.leaf_id.to_uint()) % MAX_LEAFS);
  uint32_t add_u = bps_qd.bps_grant_bytes.to_uint();
  if (add_u == 0u) {
    add_u = mqm_reg.credit_init_value;
    if (add_u == 0u) {
      add_u = 0x5dcu;
    }
  }
  uint64_t bal =
      static_cast<uint64_t>(bps_crbal_table_ram[lf].to_uint()) + add_u;
  if (bal > static_cast<uint64_t>(0x3fffffff)) {
    bal = static_cast<uint64_t>(0x3fffffff);
  }
  bps_crbal_table_ram[lf] = sc_dt::sc_uint<30>(static_cast<uint32_t>(bal));
  update_bps_crs_for_leaf(lf);
}

/* apply_pps_credit_surplus — PPS 授权令牌回灌 pps_surplus（加 pps_token_add，带上限）。
 * 参数：pps_qd — PPS 授权返回 QueueData。
 */
void QMU::apply_pps_credit_surplus(const QueueData &pps_qd) {
  if (((mqm_reg.pps_shap_sys >> 31) & 1u) == 0u) {
    return;
  }
  const sc_dt::sc_uint<16> lf =
      static_cast<sc_dt::sc_uint<16>>(
          static_cast<uint32_t>(pps_qd.leaf_id.to_uint()) % MAX_LEAFS);
  const uint32_t add_u =
      mqm_reg.pps_token_add ? mqm_reg.pps_token_add : 2u;
  uint64_t bal = static_cast<uint64_t>(pps_surplus[lf].to_uint()) + add_u;
  if (bal > static_cast<uint64_t>(0xffffffffu)) {
    bal = static_cast<uint64_t>(0xffffffffu);
  }
  pps_surplus[lf] = sc_dt::sc_uint<32>(static_cast<uint32_t>(bal));
}

/* pps_crs_for_leaf — 按 pps_crs_fsm_th 迟滞比较 pps_surplus，生成发往 PPS 的 CRS。
 * 参数：leaf_id — leaf 索引。
 */
CRC_SPACE::CrsStatus QMU::pps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id) const {
  const unsigned lf = static_cast<unsigned>(leaf_id) % MAX_LEAFS;
  const bool pps_sys_on = ((mqm_reg.pps_shap_sys >> 31) & 1u) != 0u;

  if (!pps_sys_on) {
    return crs_status[lf];
  }
  if (crs_status[lf] == CRC_SPACE::CrsStatus::CRS_OFF) {
    return CRC_SPACE::CrsStatus::CRS_OFF;
  }

  const uint32_t th = mqm_reg.pps_crs_fsm_th;
  uint32_t off_w = (th >> 16) & 0xffffu;
  uint32_t on_w = th & 0xffffu;
  if (off_w == 0u) {
    off_w = 0xffffu;
  }
  if (on_w >= off_w) {
    on_w = (off_w > 1u) ? (off_w - 1u) : 0u;
  }
  const uint32_t s = static_cast<uint32_t>(pps_surplus[lf].to_uint());
  if (s >= off_w) {
    return CRC_SPACE::CrsStatus::CRS_OFF;
  }
  if (s <= on_w) {
    return CRC_SPACE::CrsStatus::CRS_ON;
  }
  return crs_status[lf];
}

/* update_credit_balance — EP4 包长校准：bps_crbal_table -= (actual_len - 出队预扣值)。
 * 参数：leaf_id — 目标 leaf；actual_len — EP4 实测包长；chan_id — 用于查预扣值。
 */
void QMU::update_credit_balance(sc_dt::sc_uint<16> leaf_id,
                                sc_dt::sc_uint<16> actual_len,
                                unsigned chan_id) {
  if (leaf_id >= MAX_LEAFS) {
    return;
  }

  const sc_dt::sc_uint<16> pre =
      (chan_id < NUM_CHANNELS) ? credit_predec_for_chan(chan_id)
                               : sc_dt::sc_uint<16>(0);
  const int32_t delta = static_cast<int32_t>(actual_len.to_uint()) -
                        static_cast<int32_t>(pre.to_uint());
  int64_t bal = static_cast<int64_t>(bps_crbal_table_ram[leaf_id].to_uint());
  bal -= static_cast<int64_t>(delta);
  if (bal < 0) {
    bal = 0;
  }
  if (bal > static_cast<int64_t>(0x3fffffff)) {
    bal = static_cast<int64_t>(0x3fffffff);
  }
  bps_crbal_table_ram[leaf_id] = sc_dt::sc_uint<30>(static_cast<uint32_t>(bal));
  update_bps_crs_for_leaf(leaf_id);
}

/* sync_chan_bd_threshold_from_regs — 从 private_bd_* 刷新各通道 BD 流控门限。
 * 无参数。
 */
void QMU::sync_chan_bd_threshold_from_regs() {
  const uint32_t pairs[8] = {mqm_reg.private_bd_01, mqm_reg.private_bd_23,
                             mqm_reg.private_bd_45, mqm_reg.private_bd_67,
                             mqm_reg.private_bd_89, mqm_reg.private_bd_ab,
                             mqm_reg.private_bd_cd, mqm_reg.private_bd_ef};
  for (unsigned p = 0; p < 8u; ++p) {
    const unsigned base = p * 2u;
    if (base < NUM_CHANNELS) {
      chan_bd_threshold[base] =
          sc_dt::sc_uint<16>(half_u32_pair(pairs[p], 0));
    }
    if (base + 1u < NUM_CHANNELS) {
      chan_bd_threshold[base + 1u] =
          sc_dt::sc_uint<16>(half_u32_pair(pairs[p], 1));
    }
  }
}

/* refresh_qmu_fifo_status — 刷新 qmu_fifo_status 中 host/EP4 空满与反压位。
 * 无参数。
 */
void QMU::refresh_qmu_fifo_status() {
  uint32_t st = mqm_reg.qmu_fifo_status;
  st &= ~0x8Du;
  if (host_db_rd_ptr == host_db_wr_ptr) {
    st |= 1u;
  }
  if (host_db_afifo_full_state(host_db_wr_ptr, host_db_rd_ptr)) {
    st |= 2u;
  }
  if (ep4_afifo_rd_ptr == ep4_afifo_wr_ptr &&
      ep4_fb_rd_ptr == ep4_fb_wr_ptr) {
    st |= (1u << 6);
  }
  if (ep4_afifo_cannot_accept_write(ep4_afifo_wr_ptr, ep4_afifo_rd_ptr)) {
    st |= (1u << 7);
  }
  mqm_reg.qmu_fifo_status = st;
}

/* update_flow_control — 按 chan_bd_usage 与门限更新各通道流控标志。
 * 无参数。
 */
void QMU::update_flow_control() {
  const bool fc_en = (mqm_reg.chan_bd_fc_en & 1u) != 0u;
  for (uint32_t i = 0; i < NUM_CHANNELS; ++i) {
    if (!fc_en) {
      chan_flow_control[i] = false;
      continue;
    }
    chan_flow_control[i] = chan_bd_usage[i] >= chan_bd_threshold[i];
  }
}

/* scan_bps_crs_round_robin — slot_16 每拍 RR 扫描 kCrsLeafScanPerSlot 个 leaf 的 BPS CRS。
 * 无参数；更新 crs_leaf_scan_rr_ 游标。
 */
void QMU::scan_bps_crs_round_robin() {
  for (unsigned i = 0; i < kCrsLeafScanPerSlot; ++i) {
    update_bps_crs_for_leaf(crs_leaf_scan_rr_);
    crs_leaf_scan_rr_ = (crs_leaf_scan_rr_ + 1u) % MAX_LEAFS;
  }
}

/* surplus_gate_pass — 入队前 BPS/PPS 双盈余桶门控判定。
 * 参数：db — 门铃载荷（用于定位 leaf）。
 * 返回：两侧盈余均满足为 true。
 */
bool QMU::surplus_gate_pass(const DoorbellPayload &db) const {
  const sc_dt::sc_uint<16> sl = surplus_leaf_for_gate(db);
  const bool bps_req = (mqm_reg.crdt_en & 1u) != 0u;
  const bool pps_req = ((mqm_reg.pps_shap_sys >> 31) & 1u) != 0u;
  if (bps_req && bps_crbal_table_ram[sl] <= sc_dt::sc_uint<30>(0)) {
    return false;
  }
  if (pps_req && pps_surplus[sl] <= sc_dt::sc_uint<32>(0)) {
    return false;
  }
  return true;
}

/* update_enqueue_pkt_counters — 授权通过后递增 VF/leaf/QID 各级在途包计数 RAM。
 * 参数：db — 已通过盈余门控的门铃。
 */
void QMU::update_enqueue_pkt_counters(const DoorbellPayload &db) {
  const uint32_t vf_idx =
      static_cast<uint32_t>(db.func_id.to_uint()) % MAX_VFS;
  vf_pkt_cnt_ram[vf_idx] = vf_pkt_cnt_ram[vf_idx] + 1u;

  const sc_dt::sc_uint<16> leaf_id = resolve_leaf_id(db);
  if (leaf_id < MAX_LEAFS) {
    leaf_pkt_cnt_ram[leaf_id] = leaf_pkt_cnt_ram[leaf_id] + 1u;
  }

  if (db.qtype == 0) {
    if (db.qid < 16384) {
      bnic_queue_pkt_cnt_ram[db.qid] =
          bnic_queue_pkt_cnt_ram[db.qid] + 1u;
    }
  } else if (db.qtype == 1) {
    const uint32_t rlim = ((mqm_reg.rnc_init_mode & 1u) != 0u)
                              ? QID_GLOBAL_RNIC_WINDOW_128K
                              : QID_GLOBAL_RNIC_WINDOW_256K;
    if (static_cast<uint32_t>(db.qid) < rlim && db.qid < 131072) {
      rnic_queue_pkt_cnt_ram[db.qid] =
          rnic_queue_pkt_cnt_ram[db.qid] + 1u;
    }
  } else if (db.qid < 131072) {
    cb_queue_pkt_cnt_ram[db.qid] = cb_queue_pkt_cnt_ram[db.qid] + 1u;
  }
}

/* sync_vf_list_stat — 汇总各 leaf 组链表深度，写入 mqm_reg.vf_list_stat。
 * 无参数。
 */
void QMU::sync_vf_list_stat() {
  uint32_t total = 0u;
  for (index_t g = 0; g < MAX_LEAF_GROUPS; ++g) {
    total += static_cast<uint32_t>(leaf_manager.get_count(g).to_uint());
  }
  mqm_reg.vf_list_stat = total;
}

/* sync_queue_list_hw_ram — 将 queue_manager 二级链表 head/tail/cnt 同步到 queue_list_*_ram。
 * 参数：leaf_id — 目标 leaf 桶索引。
 */
void QMU::sync_queue_list_hw_ram(sc_dt::sc_uint<16> leaf_id) {
  if (leaf_id >= MAX_LEAFS) {
    return;
  }
  const index_t group = static_cast<index_t>(leaf_id.to_uint());
  sync_queue_list_cnt_ram(leaf_id);
  const index_t head = queue_manager.get_head_ptr(group);
  const index_t tail = queue_manager.get_tail_ptr(group);
  const uint32_t head_u =
      (head == NULL_Q_INDEX) ? 0u : static_cast<uint32_t>(head.to_uint());
  const uint32_t tail_u =
      (tail == NULL_Q_INDEX) ? 0u : static_cast<uint32_t>(tail.to_uint());
  queue_list_head_ram[leaf_id] =
      static_cast<sc_dt::sc_uint<15>>(head_u & 0x7fffu);
  queue_list_tail_ram[leaf_id] =
      static_cast<sc_dt::sc_uint<15>>(tail_u & 0x7fffu);
}

/* process_doorbell_internal — 授权通过后入队主路径：计数、盈余门控、挂一/二级链表。
 * 参数：qd — BPS/PPS 授权返回的 QueueData。
 * 返回：二级链表入队成功为 true。
 */
bool QMU::process_doorbell_internal(const QueueData &qd) {
  DoorbellPayload db;
  db.port_id = qd.port_id;
  db.func_id = qd.func_id;
  db.qid = qd.qid;
  db.qtype = qd.qtype;
  db.ctrlq = qd.ctrlq;
  db.up = qd.up;
  db.cnt = qd.cnt;
  db.db_valid = true;

  const sc_dt::sc_uint<16> crs_leaf = resolve_leaf_id(db);

  // 规格步骤①：入队汇报到达，更新 VF/QID 在途计数。
  update_enqueue_pkt_counters(db);

  // 规格步骤②③：双盈余桶门控，FAIL 则本拍不入队。
  if (!surplus_gate_pass(db)) {
    MQM_TRACE_EVT("QMU", MT::STG_ENQUEUE, "gate_fail", 0,
                  static_cast<uint32_t>(db.func_id.to_uint()),
                  static_cast<uint32_t>(db.qid.to_uint()),
                  static_cast<uint32_t>(crs_leaf.to_uint()), 0, 0, 0, db.ctrlq,
                  0, 0, "surplus_gate");
    if (crs_leaf < MAX_LEAFS && leaf_pending_pkt_cnt_ram[crs_leaf] > 0u) {
      leaf_pending_pkt_cnt_ram[crs_leaf] =
          leaf_pending_pkt_cnt_ram[crs_leaf] - 1u;
    }
    update_bps_crs_for_leaf(crs_leaf);
    return false;
  }

  if (db.ctrlq) {
    if (add_to_vf_list(db, db.ctrlq)) {
      if ((cmdq_tail + 1) % max_cmdq_entries != cmdq_head) {
        cmdq_tail = (cmdq_tail + 1) % max_cmdq_entries;
      }
    }
  } else {
    const sc_dt::sc_uint<16> leaf_id = resolve_leaf_id(db);
    const sc_dt::sc_uint<8> channel_id = leaf_chan_id_of(
        static_cast<uint32_t>(leaf_id.to_uint()));
    if (channel_id < NUM_CHANNELS && !chan_flow_control[channel_id]) {
      (void)add_to_vf_list(db, db.ctrlq);
    }
  }

  // 规格步骤⑤：盈余 PASS 后才挂二级 qlist。
  const bool enqueued = add_to_queue_list(db);
  MQM_TRACE_EVT(
      "QMU", MT::STG_ENQUEUE, enqueued ? "ok" : "fail", 0,
      static_cast<uint32_t>(db.func_id.to_uint()),
      static_cast<uint32_t>(db.qid.to_uint()),
      static_cast<uint32_t>(crs_leaf.to_uint()), 0, 0, 0, db.ctrlq,
      enqueued ? 1 : 0, 0, "process_doorbell_internal");
  if (crs_leaf < MAX_LEAFS && leaf_pending_pkt_cnt_ram[crs_leaf] > 0u) {
    leaf_pending_pkt_cnt_ram[crs_leaf] =
        leaf_pending_pkt_cnt_ram[crs_leaf] - 1u;
  }
  update_bps_crs_for_leaf(crs_leaf);
  return enqueued;
}

/* add_to_vf_list — 将 leaf 挂入一级 VF/通道链表（CMDQ 组 0，普通通道组 chan+1）。
 * 参数：db — 门铃载荷；ctrlq — 是否 CMDQ 路径。
 * 返回：入队成功为 true。
 */
bool QMU::add_to_vf_list(const DoorbellPayload &db, bool ctrlq) {
  sc_dt::sc_uint<16> leaf_id = resolve_leaf_id(db);

  if (!ctrlq) {
    const sc_dt::sc_uint<16> cmdq_leaf =
        static_cast<sc_dt::sc_uint<16>>(mqm_reg.ctrlq_leaf_id & 0xffffu) %
        MAX_LEAFS;
    if (leaf_id == cmdq_leaf) {
      return false;
    }
  }

  if (leaf_list_flag_ram[leaf_id]) {
    return false;
  }

  LeafData data = make_leaf_data(db, leaf_id);
  if (ctrlq) {
    if (!leaf_manager.push_back(0, data)) {
      return false;
    }
    leaf_list_flag_ram[leaf_id] = true;
    sync_vf_list_stat();
    return true;
  }

  sc_dt::sc_uint<4> channel_id = leaf_chan_id_of(leaf_id);
  index_t group_id = channel_id + 1;
  if (!leaf_manager.push_back(group_id, data)) {
    return false;
  }
  leaf_list_flag_ram[leaf_id] = true;
  sync_vf_list_stat();
  return true;
}

/* add_to_queue_list — 将 qid 挂入对应 leaf 的二级队列链表。
 * 参数：db — 门铃载荷。
 * 返回：入队成功为 true（qid 已在队则 false）。
 */
bool QMU::add_to_queue_list(const DoorbellPayload &db) {
  const sc_dt::sc_uint<16> leaf_id = resolve_leaf_id(db);
  const uint32_t qid_u =
      static_cast<uint32_t>(db.qid.to_uint()) % 32768u;
  if (queue_list_flag_ram[qid_u] != 0u) {
    return false;
  }

  QueueData qdata = make_queue_data_from_db(db, leaf_id);
  if (!queue_manager.push_back(static_cast<index_t>(leaf_id.to_uint()), qdata)) {
    return false;
  }
  queue_list_flag_ram[qid_u] = 1u;
  sync_queue_list_hw_ram(leaf_id);
  return true;
}

/* sync_queue_list_cnt_ram — 将 queue_manager 桶深度写入 queue_list_cnt_ram。
 * 参数：leaf_id — 目标 leaf 桶索引。
 */
void QMU::sync_queue_list_cnt_ram(sc_dt::sc_uint<16> leaf_id) {
  if (leaf_id >= MAX_LEAFS) {
    return;
  }
  const sc_dt::sc_uint<32> cnt =
      queue_manager.get_count(static_cast<index_t>(leaf_id.to_uint()));
  queue_list_cnt_ram[leaf_id] =
      static_cast<sc_dt::sc_uint<15>>(cnt > 0x7fffu ? 0x7fffu : cnt.to_uint());
}

/* try_promote_one_bucket — 盈余恢复后尝试将某 leaf 二级 head 提升到一级链表。
 * 参数：list_leaf — 待提升的 leaf 索引。
 */
void QMU::try_promote_one_bucket(sc_dt::sc_uint<16> list_leaf) {
  list_leaf = list_leaf % MAX_LEAFS;
  if (leaf_list_flag_ram[list_leaf]) {
    return;
  }
  if (queue_manager.get_count(static_cast<index_t>(list_leaf.to_uint())) == 0) {
    return;
  }

  const QueueData head =
      queue_manager.peek_front(static_cast<index_t>(list_leaf.to_uint()));
  if (!head.valid) {
    return;
  }

  const DoorbellPayload db = doorbell_from_queue_data(head);
  if (!surplus_gate_pass(db)) {
    return;
  }

  if (db.ctrlq) {
    (void)add_to_vf_list(db, true);
    return;
  }

  const sc_dt::sc_uint<4> channel_id = leaf_chan_id_of(list_leaf);
  if (channel_id < NUM_CHANNELS && chan_flow_control[channel_id]) {
    return;
  }
  (void)add_to_vf_list(db, false);
}

/* try_promote_leaf_to_level1 — 授权回灌后提升 credit_leaf 桶，并顺带尝试 CMDQ leaf。
 * 参数：credit_leaf — 刚获得盈余的 leaf 索引。
 */
void QMU::try_promote_leaf_to_level1(sc_dt::sc_uint<16> credit_leaf) {
  credit_leaf = credit_leaf % MAX_LEAFS;
  try_promote_one_bucket(credit_leaf);
  const sc_dt::sc_uint<16> cmdq_leaf =
      static_cast<sc_dt::sc_uint<16>>(mqm_reg.ctrlq_leaf_id & 0xffffu) %
      MAX_LEAFS;
  if (cmdq_leaf != credit_leaf) {
    try_promote_one_bucket(cmdq_leaf);
  }
}

/* maybe_requeue_l1_after_pop — 一级 pop 后若 leaf 仍有二级队列且盈余足够，重新挂一级。
 * 参数：data — 刚 pop 的 leaf 节点；group_id — 一级组号；leaf_id — leaf 索引。
 */
void QMU::maybe_requeue_l1_after_pop(const LeafData &data, index_t group_id,
                                     sc_dt::sc_uint<16> leaf_id) {
  DoorbellPayload db;
  db.func_id = data.func_id;
  db.qid = data.qid;
  db.qtype = data.qtype;
  db.ctrlq = data.ctrlq;
  db.up = data.up;
  db.cnt = data.cnt;
  db.db_valid = true;
  if (!surplus_gate_pass(db)) {
    return;
  }
  if (queue_manager.get_count(static_cast<index_t>(leaf_id.to_uint())) == 0) {
    return;
  }
  if (leaf_list_flag_ram[leaf_id]) {
    return;
  }
  if (!leaf_manager.push_back(group_id, data)) {
    return;
  }
  leaf_list_flag_ram[leaf_id] = true;
  sync_vf_list_stat();
}

/* host_port_backpressure_active — 查询 host 门铃 AFIFO 是否处于背压（将满/满）。
 * 返回：应暂停一级调度为 true。
 */
bool QMU::host_port_backpressure_active() const {
  return host_db_afifo_full_state(host_db_wr_ptr, host_db_rd_ptr);
}

/* chan_bd_fc_replenish — recircle==0 时向 chan_bd_fc 归还出队预扣的 BD（减 chan_bd_usage）。
 * 参数：chan_id — 通道号。
 */
void QMU::chan_bd_fc_replenish(unsigned chan_id) {
  if (chan_id >= NUM_CHANNELS) {
    return;
  }
  const uint32_t bd_n = bd_predec_bds_for_chan(chan_id);
  uint32_t cur = static_cast<uint32_t>(chan_bd_usage[chan_id].to_uint());
  if (cur >= bd_n) {
    cur -= bd_n;
  } else {
    cur = 0u;
  }
  chan_bd_usage[chan_id] = static_cast<sc_dt::sc_uint<16>>(cur);
}

/* handle_pkt_feedback — EP4 包长反馈入口：校准 BPS 信用；非 recircle 时补 BD。
 * 参数：pkt_fb — EP4 反馈载荷（len/leaf/chan/recircle）。
 */
void QMU::handle_pkt_feedback(const FeedbackPayload &pkt_fb) {
  if (pkt_fb.leaf_id >= MAX_LEAFS) {
    return;
  }
  const unsigned ch = static_cast<unsigned>(pkt_fb.chan_id) & 0xfu;
  update_credit_balance(pkt_fb.leaf_id, pkt_fb.len, ch);
  if (!pkt_fb.recircle_flag) {
    chan_bd_fc_replenish(ch);
  }
}

/* handle_bd_feedback — EPEG BD 反馈入口：更新 BD 用量并尝试解除通道流控。
 * 参数：bd_fb — BD 入队/出队反馈载荷。
 */
void QMU::handle_bd_feedback(const BdFeedbackPayload &bd_fb) {
  // Handle BD feedback for resource adjustment
  sc_dt::sc_uint<8> channel_id = bd_fb.chan_id;

  if (channel_id < NUM_CHANNELS) {
    // Update BD resource accounting based on feedback
    update_bd_resources(bd_fb);

    // Check if we can release flow control based on BD availability
    if (bd_fb.deq_valid && chan_flow_control[channel_id]) {
      if (chan_bd_usage[channel_id] < chan_bd_threshold[channel_id]) {
        chan_flow_control[channel_id] = false;
      }
    }
  }
}

/* update_bd_resources — 按 enq/deq 标志增减指定通道 chan_bd_usage。
 * 参数：bd_fb — BD 反馈（chan_id、bd_num、enq_valid/deq_valid）。
 */
void QMU::update_bd_resources(const BdFeedbackPayload &bd_fb) {
  sc_dt::sc_uint<8> channel_id = bd_fb.chan_id;

  if (channel_id >= NUM_CHANNELS)
    return;

  if (bd_fb.enq_valid) {
    // Reserve BD resources
    chan_bd_usage[channel_id] += bd_fb.bd_num;
  }

  if (bd_fb.deq_valid) {
    // Release BD resources
    if (chan_bd_usage[channel_id] >= bd_fb.bd_num) {
      chan_bd_usage[channel_id] -= bd_fb.bd_num;
    } else {
      chan_bd_usage[channel_id] = 0;
    }
  }
}

/* schedule_level1 — 一级调度：CMDQ 严格优先，否则按 SP/RR 在 16 通道选 leaf。
 * 无参数；结果写入 lvl1_sched_pick_ / lvl1_sched_valid_。
 */
void QMU::schedule_level1() {
  if (host_port_backpressure_active()) {
    return;
  }

  if (cmdq_head != cmdq_tail) {
    if (leaf_manager.get_count(0) > 0) {
      LeafData data = leaf_manager.pop_front(0);
      const sc_dt::sc_uint<16> leaf_id = data.leaf_id % MAX_LEAFS;
      leaf_list_flag_ram[leaf_id] = false;
      maybe_requeue_l1_after_pop(data, 0, leaf_id);
      lvl1_sched_pick_ = make_queue_data_from_leaf(data);
      lvl1_sched_valid_ = true;
      lvl1_pick_ns_ = MT::now_ns();
      MQM_TRACE_QD("QMU", MT::STG_SCHED_L1, "pick", 0, lvl1_sched_pick_, 0, 0,
                    "cmdq+slot4");
    }
    cmdq_head = (cmdq_head + 1) % max_cmdq_entries;
    return;
  }

  static sc_dt::sc_uint<4> current_channel = 0;
  const uint32_t sp_cfg = mqm_reg.mqm_chan_sp_cfg & 0x1ffffu;
  bool scheduled_chan = false;

  for (int prio = 1; prio >= 0 && !scheduled_chan; --prio) {
    for (uint32_t i = 0; i < NUM_CHANNELS; i++) {
      sc_dt::sc_uint<4> chan_idx = (current_channel + i) % NUM_CHANNELS;
      const uint32_t sp_bit =
          (sp_cfg >> static_cast<uint32_t>(chan_idx)) & 1u;
      if (static_cast<int>(sp_bit) != prio) {
        continue;
      }
      if (chan_flow_control[chan_idx]) {
        continue;
      }
      const index_t group_id = chan_idx + 1;
      if (leaf_manager.get_count(group_id) == 0) {
        continue;
      }
      LeafData data = leaf_manager.pop_front(group_id);
      const sc_dt::sc_uint<16> leaf_id = data.leaf_id % MAX_LEAFS;
      leaf_list_flag_ram[leaf_id] = false;
      maybe_requeue_l1_after_pop(data, group_id, leaf_id);
      lvl1_sched_pick_ = make_queue_data_from_leaf(data);
      lvl1_sched_valid_ = true;
      lvl1_pick_ns_ = MT::now_ns();
      MQM_TRACE_QD("QMU", MT::STG_SCHED_L1, "pick", 0, lvl1_sched_pick_,
                    static_cast<int32_t>(chan_idx.to_uint()), 0, "channel+slot4");
      current_channel = chan_idx;
      scheduled_chan = true;
      break;
    }
  }
}

/* schedule_level2_dequeue — 二级出队：BPS/BD/PPS 预扣、计数递减（RTL 流水级，本拍不发 VPE）。
 * 参数：out — 出参，弹出的 QueueData。
 * 返回：成功出队为 true。
 */
bool QMU::schedule_level2_dequeue(QueueData &out) {
  if (!lvl1_sched_valid_) {
    return false;
  }

  const sc_dt::sc_uint<16> leaf_id = lvl1_sched_pick_.leaf_id % MAX_LEAFS;
  const index_t leaf_group = static_cast<index_t>(leaf_id.to_uint());
  if (queue_manager.get_count(leaf_group) == 0) {
    lvl1_sched_valid_ = false;
    return false;
  }

  QueueData data = queue_manager.pop_front(leaf_group);
  if (!data.valid) {
    lvl1_sched_valid_ = false;
    return false;
  }

  const uint32_t qid_u =
      static_cast<uint32_t>(data.qid.to_uint()) % 32768u;
  queue_list_flag_ram[qid_u] = 0u;
  sync_queue_list_hw_ram(leaf_id);

  const sc_dt::sc_uint<16> qid_idx = data.qid;

  // 关键顺序（文档 §12）：先做 BPS 预扣，再 BD 预扣，再 PPS 令牌预扣。
  if (!data.ctrlq) {
    const sc_dt::sc_uint<16> sched_leaf = data.leaf_id % MAX_LEAFS;
    if (sched_leaf < MAX_LEAFS) {
      const unsigned cid =
          static_cast<unsigned>(leaf_chan_id_of(sched_leaf).to_uint());
      if (cid < NUM_CHANNELS) {
        const sc_dt::sc_uint<16> pre = credit_predec_for_chan(cid);
        if (bps_crbal_table_ram[sched_leaf] >= pre) {
          bps_crbal_table_ram[sched_leaf] =
              bps_crbal_table_ram[sched_leaf] - pre;
        } else {
          bps_crbal_table_ram[sched_leaf] = 0;
        }
      }
    }
  }

  if (!data.ctrlq) {
    const sc_dt::sc_uint<16> sched_leaf = data.leaf_id % MAX_LEAFS;
    if (sched_leaf < MAX_LEAFS) {
      const unsigned cid =
          static_cast<unsigned>(leaf_chan_id_of(sched_leaf).to_uint());
      if (cid < NUM_CHANNELS) {
        const uint32_t bd_n = bd_predec_bds_for_chan(cid);
        uint32_t u = static_cast<uint32_t>(chan_bd_usage[cid].to_uint()) + bd_n;
        if (u > 0xffffu) {
          u = 0xffffu;
        }
        chan_bd_usage[cid] = static_cast<sc_dt::sc_uint<16>>(u);
      }
    }
  }

  if (!data.ctrlq) {
    const sc_dt::sc_uint<16> sched_leaf_pps = data.leaf_id % MAX_LEAFS;
    if (sched_leaf_pps < MAX_LEAFS) {
      const uint32_t tok = mqm_reg.pps_token_add ? mqm_reg.pps_token_add : 2u;
      uint32_t ps =
          static_cast<uint32_t>(pps_surplus[sched_leaf_pps].to_uint());
      if (ps >= tok) {
        ps -= tok;
      } else {
        ps = 0u;
      }
      pps_surplus[sched_leaf_pps] = sc_dt::sc_uint<32>(ps);
    }
  }

  if (data.qtype == 0) {
    if (qid_idx < 16384 && bnic_queue_pkt_cnt_ram[qid_idx] > 0) {
      bnic_queue_pkt_cnt_ram[qid_idx]--;
    }
  } else if (data.qtype == 1) {
    if (qid_idx < 131072 && rnic_queue_pkt_cnt_ram[qid_idx] > 0) {
      rnic_queue_pkt_cnt_ram[qid_idx]--;
    }
  } else {
    if (qid_idx < 131072 && cb_queue_pkt_cnt_ram[qid_idx] > 0) {
      cb_queue_pkt_cnt_ram[qid_idx]--;
    }
  }

  {
    const sc_dt::sc_uint<16> crs_leaf = data.leaf_id % MAX_LEAFS;
    if (crs_leaf < MAX_LEAFS && leaf_pkt_cnt_ram[crs_leaf] > 0u) {
      leaf_pkt_cnt_ram[crs_leaf] = leaf_pkt_cnt_ram[crs_leaf] - 1u;
    }
    update_bps_crs_for_leaf(crs_leaf);
  }

  lvl1_sched_valid_ = false;
  out = data;
  return true;
}

/* Method_sched_pipeline_advance — RTL 调度流水：L1→L2→VPE 每级至少 1 clk。
 * 优先级：先完成末级 VPE 发送，再 L2 出队，避免同拍合并。
 */
void QMU::Method_sched_pipeline_advance() {
  if (!rst_n.read() || !qmu_ready.read()) {
    return;
  }

  if (sched_l2_valid_ && MT::now_ns() > sched_l2_done_ns_) {
    QueueData data = sched_l2_data_;
    MQM_TRACE_QD("QMU", MT::STG_VPE_OUT, "send", 0, data, 0, 0, "vpe_db_out+1clk");
    tlm::tlm_generic_payload tlm_payload;
    tlm_payload.set_address(0);
    tlm_payload.set_data_ptr(reinterpret_cast<unsigned char *>(&data));
    tlm_payload.set_data_length(sizeof(data));
    sc_time delay = SC_ZERO_TIME;
    vpe_db_out_socket->b_transport(tlm_payload, delay);
    sched_l2_valid_ = false;
    doorbell_out_count++;
    mqm_reg.qmu_total_out_cnt = static_cast<uint32_t>(doorbell_out_count);
    return;
  }

  if (lvl1_sched_valid_ && !sched_l2_valid_ &&
      MT::now_ns() > lvl1_pick_ns_) {
    QueueData data;
    if (schedule_level2_dequeue(data)) {
      sched_l2_data_ = data;
      sched_l2_valid_ = true;
      sched_l2_done_ns_ = MT::now_ns();
      MQM_TRACE_QD("QMU", MT::STG_SCHED_L2, "dequeue", 0, data, 0, 0,
                    "pre_vpe_out+1clk");
    }
  }
}

/* update_ep4_feedback_path_empty — 刷新 afifo_empty[1]（EP4 afifo 与 sync fifo 皆空为 true）。
 * 无参数。
 */
void QMU::update_ep4_feedback_path_empty() {
  afifo_empty[1] = (ep4_afifo_rd_ptr == ep4_afifo_wr_ptr) &&
                   (ep4_fb_rd_ptr == ep4_fb_wr_ptr);
}

/* drain_ep4_afifo_to_sync_fifo — 将 EP4 CDC AFIFO 头项搬入同步 FIFO（每拍最多 1 条）。
 * 返回：成功搬移为 true。
 */
bool QMU::drain_ep4_afifo_to_sync_fifo() {
  if (ep4_afifo_rd_ptr == ep4_afifo_wr_ptr) {
    return false;
  }
  if (ep4_sync_fifo_cannot_accept_write(ep4_fb_wr_ptr, ep4_fb_rd_ptr)) {
    return false;
  }
  ep4_fb_fifo[ep4_fb_wr_ptr] = ep4_fb_afifo[ep4_afifo_rd_ptr];
  ep4_afifo_rd_ptr =
      static_cast<sc_dt::sc_uint<9>>((ep4_afifo_rd_ptr + 1) % kEp4FbAfifoDepth);
  ep4_fb_wr_ptr =
      static_cast<sc_dt::sc_uint<11>>((ep4_fb_wr_ptr + 1) % kEp4FbFifoDepth);
  return true;
}

/* update_ep4_afifo — EP4 TLM 写侧：将反馈载荷写入 ep4_fb_afifo（CDC 入口）。
 * 参数：fb_data — EP4 反馈（len/leaf/chan/recircle 等）。
 * 返回：写入成功为 true，满则 false。
 */
bool QMU::update_ep4_afifo(FeedbackPayload &fb_data) {
  if (ep4_afifo_cannot_accept_write(ep4_afifo_wr_ptr, ep4_afifo_rd_ptr)) {
    return false;
  }

  const sc_dt::sc_uint<9> next_wr =
      static_cast<sc_dt::sc_uint<9>>((ep4_afifo_wr_ptr + 1) % kEp4FbAfifoDepth);
  ep4_fb_afifo[ep4_afifo_wr_ptr] = fb_data;
  ep4_afifo_wr_ptr = next_wr;
  update_ep4_feedback_path_empty();
  refresh_qmu_fifo_status();
  return true;
}

// =============================================================================
// SC 进程入口（Thread_* / Method_*，与 qmu.h 中 SC_THREAD/SC_METHOD 注册顺序一致）
// =============================================================================

/*
 * Thread_doorbell_parser — SC_THREAD：每拍消费 host_db_afifo 门铃，更新 pending 计数并送入 credit_generator。
 * 无参数；FLR 期间丢弃业务但仍推进读指针。
 */
void QMU::Thread_doorbell_parser() {
  while (true) {
    if (!rst_n.read() || !ready_flag) {
      wait();
      continue;
    }
    // 流程步骤（文档 §3）：门铃解析入口，AFIFO 非空才消费本拍请求。
    if (host_db_rd_ptr != host_db_wr_ptr && !afifo_empty[0]) {
      if (MT::now_ns() <= host_db_afifo_last_wr_ns_) {
        wait();
        continue;
      }
      // Read from AFIFO
      DoorbellPayload db = host_db_afifo[host_db_rd_ptr];

      // vf_flr_en：FLR 期间丢弃业务推进（仍消费 AFIFO，避免堵死）。
      if (mqm_sched_ram_vf_flr_enabled(
              static_cast<uint32_t>(db.func_id.to_uint()))) {
        host_db_rd_ptr = (host_db_rd_ptr + 1) % kHostDbFifoDepth;
        afifo_empty[0] = (host_db_rd_ptr == host_db_wr_ptr);
        afifo_full[0] = host_db_afifo_full_state(host_db_wr_ptr, host_db_rd_ptr);
        refresh_qmu_fifo_status();
        wait();
        continue;
      }

      sc_dt::sc_uint<32> global_qid =
          local_to_global_qid(db.qid, db.func_id, db.qtype);
      (void)global_qid;

      const sc_dt::sc_uint<16> crs_leaf = resolve_leaf_id(db);
      if (crs_leaf < MAX_LEAFS) {
        leaf_pending_pkt_cnt_ram[crs_leaf] =
            leaf_pending_pkt_cnt_ram[crs_leaf] + 1u;
      }

      // 入队计数改在授权通过后的 process_doorbell_internal（规格步骤①）。
      credit_generator.nb_write(db);
      const uint32_t func_u = static_cast<uint32_t>(db.func_id.to_uint());
      const uint32_t qid_u = static_cast<uint32_t>(db.qid.to_uint());
      const uint32_t flow_id = MT::lookup_flow(func_u, qid_u, db.ctrlq);
      MQM_TRACE_EVT("QMU", MT::STG_DB_PARSER, "parse", flow_id, func_u, qid_u,
                    static_cast<uint32_t>(crs_leaf.to_uint()), 0, 0, 0,
                    db.ctrlq, 0, 0, "credit_gen_push+1clk");
      MQM_TRACE_EVT("QMU", MT::STG_CREDIT_GEN_WR, "write", flow_id, func_u,
                    qid_u, static_cast<uint32_t>(crs_leaf.to_uint()), 0, 0, 0,
                    db.ctrlq, 0, 0, "credit_gen+1clk");

      // 步骤6：门铃消费完成，推进读指针并刷新 FIFO 状态位。
      host_db_rd_ptr = (host_db_rd_ptr + 1) % kHostDbFifoDepth;
      afifo_empty[0] = (host_db_rd_ptr == host_db_wr_ptr);
      afifo_full[0] = host_db_afifo_full_state(host_db_wr_ptr, host_db_rd_ptr);
      refresh_qmu_fifo_status();
    }
    wait();
  }
}

/*
 * Thread_bps_credit_table — SC_THREAD：读 BPS/PPS 授权返回，回灌盈余表，双开一致时触发入队。
 * 无参数；含 4 拍入队限速与 32 深 pending 环形队列。
 */
void QMU::Thread_bps_credit_table() {
  while (1) {
    QueueData bps_db;
    QueueData pps_db;
    const bool bps_req = (mqm_reg.crdt_en & 1u) != 0u;
    const bool pps_req = ((mqm_reg.pps_shap_sys >> 31) & 1u) != 0u;

    bool ret_bps = false;
    bool ret_pps = false;
    // 流程步骤（文档 §7）：读取 BPS/PPS 的授权返回。
    if (bps_req) {
      ret_bps = bps_credit_status.nb_read(bps_db);
      if (ret_bps) {
        mqm_reg.qmu_rcv_bps_crdt_cnt = mqm_reg.qmu_rcv_bps_crdt_cnt + 1u;
        MQM_TRACE_QD("QMU", MT::STG_BPS_CRDT_RET, "recv", 0, bps_db,
                      static_cast<int32_t>(bps_db.bps_grant_bytes.to_uint()), 0,
                      "bps_credit_status");
      }
    }
    if (pps_req) {
      ret_pps = pps_credit_status.nb_read(pps_db);
      if (ret_pps) {
        mqm_reg.qmu_rcv_pps_crdt_cnt = mqm_reg.qmu_rcv_pps_crdt_cnt + 1u;
        MQM_TRACE_QD("QMU", MT::STG_PPS_CRDT_RET, "recv", 0, pps_db, 0, 0,
                      "pps_credit_status");
      }
    }

    const bool bps_ok = !bps_req || ret_bps;
    const bool pps_ok = !pps_req || ret_pps;

    // 步骤7：先写回盈余表，再执行入队门控（规格②③读桶为最新值）。
    sc_dt::sc_uint<16> lf_bps_wake = 0;
    sc_dt::sc_uint<30> bps_surplus_before = 0;
    if (bps_req && ret_bps) {
      lf_bps_wake = static_cast<sc_dt::sc_uint<16>>(
          static_cast<uint32_t>(bps_db.leaf_id.to_uint()) % MAX_LEAFS);
      bps_surplus_before = bps_crbal_table_ram[lf_bps_wake];
      apply_bps_credit_to_surplus_table(bps_db);
    }
    sc_dt::sc_uint<16> lf_pps_wake = 0;
    sc_dt::sc_uint<32> pps_surplus_before = 0;
    if (pps_req && ret_pps) {
      lf_pps_wake = static_cast<sc_dt::sc_uint<16>>(
          static_cast<uint32_t>(pps_db.leaf_id.to_uint()) % MAX_LEAFS);
      pps_surplus_before = pps_surplus[lf_pps_wake];
      apply_pps_credit_surplus(pps_db);
    }

    // 步骤6：满足“通过后入队”才推进队列；双开时必须两侧返回同一门铃。
    if (bps_ok && pps_ok) {
      QueueData enqueue_qd;
      bool have_enqueue = false;
      if (bps_req && pps_req) {
        if (ret_bps && ret_pps) {
          const sc_dt::sc_uint<16> leaf_b = static_cast<sc_dt::sc_uint<16>>(
              static_cast<uint32_t>(bps_db.leaf_id.to_uint()) % MAX_LEAFS);
          const sc_dt::sc_uint<16> leaf_p = static_cast<sc_dt::sc_uint<16>>(
              static_cast<uint32_t>(pps_db.leaf_id.to_uint()) % MAX_LEAFS);
          if (leaf_b == leaf_p && bps_db.qid == pps_db.qid &&
              bps_db.ctrlq == pps_db.ctrlq) {
            enqueue_qd = bps_db;
            have_enqueue = true;
          }
        }
      } else if (bps_req) {
        if (ret_bps) {
          enqueue_qd = bps_db;
          have_enqueue = true;
        }
      } else if (pps_req) {
        if (ret_pps) {
          enqueue_qd = pps_db;
          have_enqueue = true;
        }
      }

      if (have_enqueue) {
        if (enqueue_rate_cnt_ == 0u) {
          (void)process_doorbell_internal(enqueue_qd);
          enqueue_rate_cnt_ = SCHEDULING_RATE;
        } else {
          (void)pending_enqueue_push(enqueue_qd);
        }
      }
    }

    if (bps_req && ret_bps && bps_surplus_before <= sc_dt::sc_uint<30>(0) &&
        bps_crbal_table_ram[lf_bps_wake] > sc_dt::sc_uint<30>(0)) {
      try_promote_leaf_to_level1(lf_bps_wake);
    }
    if (pps_req && ret_pps && pps_surplus_before <= sc_dt::sc_uint<32>(0) &&
        pps_surplus[lf_pps_wake] > sc_dt::sc_uint<32>(0)) {
      try_promote_leaf_to_level1(lf_pps_wake);
    }

    if (enqueue_rate_cnt_ > 0u) {
      enqueue_rate_cnt_ = enqueue_rate_cnt_ - 1u;
    }
    if (enqueue_rate_cnt_ == 0u) {
      QueueData pending_qd;
      if (pending_enqueue_pop(pending_qd)) {
        (void)process_doorbell_internal(pending_qd);
        enqueue_rate_cnt_ = SCHEDULING_RATE;
      }
    }

    wait();
  }
}

/* Method_initialize_ram — 复位负沿：清零链表 RAM、AFIFO 指针、映射表、统计与默认寄存器。
 * 无参数；由 rst_n 负沿 SC_METHOD 触发。
 */
void QMU::Method_initialize_ram() {
  if (!rst_n.read()) {
    // Initialize all queue structures to default values
    for (uint32_t i = 0; i < MAX_VFS; i++) {
      vf_pkt_cnt_ram[i] = 0;
      queue_list_head_ram[i] = 0;
      queue_list_tail_ram[i] = 0;

      // Initialize VF-VM mapping
      vf_vm_map_ram[i].vm_id = 0;
      vf_vm_map_ram[i].valid = false;
      vf_to_vm_id[i] = 0;
    }
    for (uint32_t i = 0; i < MAX_VMS; i++) {
      vm_to_vmg_id[i] = 0;
      vm_vmg_map_ram[i].vmg_id = 0;
      vm_vmg_map_ram[i].valid = false;
    }
    for (uint32_t i = 0; i < MAX_LEAFS; i++) {
      leaf_tree_vf_[i] = kLeafTreeVfUnset;
      leaf_to_vm_id[i] = 0;
      leaf_vf_map_ram[i].vf_id = 0;
      leaf_vf_map_ram[i].valid = false;
      leaf_vm_map_ram[i].vm_id = 0;
      leaf_vm_map_ram[i].valid = false;
      leaf_chan_map_ram[i].chan_id = 0;
      leaf_chan_map_ram[i].valid = false;
    }

    for (int i = 0; i < 16384; i++) { // BNIC queue range
      bnic_queue_pkt_cnt_ram[i] = 0;
    }

    for (int i = 0; i < 131072; i++) { // RNIC and Callback queue range
      rnic_queue_pkt_cnt_ram[i] = 0;
      cb_queue_pkt_cnt_ram[i] = 0;
    }

    for (uint32_t i = 0; i < MAX_LEAFS; i++) {
      leaf_pkt_cnt_ram[i] = 0;
      leaf_pending_pkt_cnt_ram[i] = 0;
      bps_crbal_table_ram[i] = 0;
      crs_status[i] = CRC_SPACE::CrsStatus::CRS_OFF;
      pps_surplus[i] = 0;

      leaf_list_flag_ram[i] = 0;

      // Initialize queue list
      queue_list_cnt_ram[i] = 0;
    }

    for (int i = 0; i < 32768; i++) { // Queue list flags
      queue_list_flag_ram[i] = 0;
    }

    for (int i = 0; i < 16384; i++) { // Queue list body
      queue_list_body_ram[i] = 0;
    }

    for (uint32_t i = 0; i < NUM_CHANNELS; i++) {
      chan_bd_usage[i] = 0;
      chan_bd_threshold[i] = 0xFFFF; // Default high threshold
      chan_flow_control[i] = false;
    }
    for (int i = 0; i < 512; i++) {
      epeg_enq_fb_afifo[i] = 0;
      epeg_deq_fb_afifo[i] = 0;
    }

    // Initialize FIFO pointers
    host_db_wr_ptr = 0;
    host_db_rd_ptr = 0;
    host_db_staging_valid_ = false;
    host_db_staging_accept_ns_ = 0;
    host_db_afifo_last_wr_ns_ = 0;
    ep4_afifo_wr_ptr = 0;
    ep4_afifo_rd_ptr = 0;
    ep4_fb_wr_ptr = 0;
    ep4_fb_rd_ptr = 0;
    lvl1_sched_valid_ = false;
    lvl1_pick_ns_ = 0;
    sched_l2_valid_ = false;
    sched_l2_done_ns_ = 0;
    enqueue_rate_cnt_ = 0;
    pending_enqueue_head_ = 0;
    pending_enqueue_tail_ = 0;
    crs_leaf_scan_rr_ = 0;

    for (int i = 0; i < 5; i++) {
      afifo_full[i] = false;
      afifo_empty[i] = true;
    }

    cmdq_head = 0;
    cmdq_tail = 0;
    max_cmdq_entries = 2048;

    doorbell_in_count = 0;
    doorbell_out_count = 0;
    mqm_reg.qmu_total_in_cnt = 0;
    mqm_reg.qmu_total_out_cnt = 0;
    mqm_reg.qmu_rcv_bps_crdt_cnt = 0;
    mqm_reg.qmu_rcv_pps_crdt_cnt = 0;
    mqm_reg.qmu_send_bps_crs_cnt = 0;
    mqm_reg.qmu_send_pps_crs_cnt = 0;
    host_ap_counter = 0;
    ecc_error_count = 0;
    ready_flag = true;

    qmu_ready.write(true);

    mqm_reg.ctrlq_leaf_id = 0x1ff0u;
    mqm_reg.crs_empty_threshold = 0x600u;
    mqm_reg.crs_abs_off_th = 0x2328u;
    mqm_reg.crs_rel_off_th = 0x1194u;
    mqm_reg.rnc_init_mode = 1u;
    mqm_reg.mqm_chan_sp_cfg = 0x10000u;
    mqm_reg.chan_bd_fc_en = 1u;
    const uint32_t def_dec = 0x05dc05dcu;
    mqm_reg.credit_dec_value_01 = def_dec;
    mqm_reg.credit_dec_value_23 = def_dec;
    mqm_reg.credit_dec_value_45 = def_dec;
    mqm_reg.credit_dec_value_67 = def_dec;
    mqm_reg.credit_dec_value_89 = def_dec;
    mqm_reg.credit_dec_value_ab = def_dec;
    mqm_reg.credit_dec_value_cd = def_dec;
    mqm_reg.credit_dec_value_ef = def_dec;
    mqm_reg.host_db_afifo_prog_cfg =
        (0x1f8u << 16) | 0x1f8u; // 上门限/下门限默认 0x1f8（mqm_regs.h）
    mqm_reg.crdt_en = 1u; // bit0: 允许下发授权，默认 1（mqm_regs.h）
    // pps_shap_sys：bit31 系统级 PPS 使能 + 注释中的默认子域
    mqm_reg.pps_shap_sys =
        (1u << 31) | (0x13u << 20) | (0xau << 12) | 0x18u;
    mqm_reg.crs_force_normal = 0u;
    mqm_reg.credit_init_value = 0x5dcu;
    mqm_reg.credit_crbal_max_th = 0x3fffffffu;
    mqm_reg.bps_shap_factor_vf = 0xcccu;
    mqm_reg.bps_shap_factor_vmg = 0x347u;
    mqm_reg.bps_shap_factor_leaf = 0x547au;
    mqm_reg.bps_vf_shap_en = 3u;
    mqm_reg.bps_vm_shap_en = 3u;
    mqm_reg.bps_vmg_shap_en = 1u;
    mqm_reg.bps_leaf_shap_en = 3u;
    mqm_reg.bps_auth_rate_n = 1u;
    mqm_reg.bps_auth_rate_m = 1u;
    mqm_reg.pps_shap_factor = 0x60fu;
    mqm_reg.pps_shap_factor_lf = 0x2a08u;
    mqm_reg.pps_vf_shap_en = 1u;
    mqm_reg.pps_vm_shap_en = 1u;
    mqm_reg.pps_leaf_shap_en = 1u;
    mqm_reg.pps_auth_rate_n = 1u;
    mqm_reg.pps_auth_rate_m = 1u;
    mqm_reg.pps_token_add = 2u;
    // pps_crs_fsm_th：高 16bit 关 CRS 水线，低 16bit 开 CRS 水线（须 high > low）
    mqm_reg.pps_crs_fsm_th = (0x1000u << 16) | 0x100u;
    mqm_reg.bw_time_config = 0x50775d80u;
    mqm_reg.dy_change_enable = 1u;
    mqm_reg.count_mode = 3u;
    mqm_reg.shap_count_mode = 3u;
    mqm_reg.pps_count_mode = 3u;
    mqm_reg.qmu_count_mode = 3u;
    const uint32_t pre_bd = 0x20202020u;
    mqm_reg.chan_pre_dec_set_0123 = pre_bd;
    mqm_reg.chan_pre_dec_set_4567 = pre_bd;
    mqm_reg.chan_pre_dec_set_89ab = pre_bd;
    mqm_reg.chan_pre_dec_set_cdef = pre_bd;
    const uint32_t priv_set = 0x00800080u;
    mqm_reg.private_bd_num_set_01 = priv_set;
    mqm_reg.private_bd_num_set_23 = priv_set;
    mqm_reg.private_bd_num_set_45 = priv_set;
    mqm_reg.private_bd_num_set_67 = priv_set;
    mqm_reg.private_bd_num_set_89 = priv_set;
    mqm_reg.private_bd_num_set_ab = priv_set;
    mqm_reg.private_bd_num_set_cd = priv_set;
    mqm_reg.private_bd_num_set_ef = priv_set;
    mqm_reg.mqm_host_db_fifo_prog_cfg = (0x1f4u << 16) | 0x1f4u;
    mqm_reg.ap_db_afifo_prog_cfg = (0x78u << 16) | 0x78u;
    mqm_reg.mqm_ap_db_fifo_prog_cfg = (0x78u << 16) | 0x78u;
    mqm_reg.ep4_fb_afifo_prog_cfg = (0x78u << 16) | 0x78u;
    mqm_reg.ep4_fb_fifo_prog_cfg = (0x7f0u << 16) | 0x7f0u;
    mqm_reg.epeg_enq_fb_afifo_prog_cfg = (0x7f0u << 16) | 0x7f0u;
    mqm_reg.epeg_deq_fb_afifo_prog_cfg = (0x7f0u << 16) | 0x7f0u;
    mqm_reg.credit_proc_fifo_prog_cfg = (0xeu << 16) | 0xeu;
    mqm_reg.qmu_fifo_status = 0x11549u;
    sync_chan_bd_threshold_from_regs();
    refresh_qmu_fifo_status();

    // Initialize the leaf manager with 17 groups (0 for CMDQ, 1-16 for regular
    // channels)
    for (int i = 0; i < 17; i++) {
      leaf_manager.create_group(i);
    }

    // Initialize the queue manager：二级链表按 leaf_id 分桶（与 queue_list_head_ram 语义一致）
    for (int i = 0; i < 8192; i++) {
      queue_manager.create_group(i);
    }

    sync_from_sched_tree_ram();
  }
}

/*
 * Method_crs_generation — slot_16 SC_METHOD：RR 扫 CRS、消费 credit_generator，分送 BPS/PPS 请求。
 * 无参数；填充 QueueData 的 vf/vm/vmg 映射与 crs 状态。
 */
void QMU::Method_crs_generation() {
  if (!rst_n.read() || !qmu_ready.read())
    return;

  scan_bps_crs_round_robin();

  // 步骤1：尝试读取一条待判定门铃；无请求则本拍返回。
  DoorbellPayload db;
  bool ret = credit_generator.nb_read(db);
  if (!ret) {
    return;
  }
  sc_dt::sc_uint<16> leaf_id = resolve_leaf_id(db);

  update_bps_crs_for_leaf(leaf_id);

  // 步骤2：构造统一 QueueData，携带层级映射与 CRS 判定输入。
  QueueData data;
  data.qid = db.qid;
  data.leaf_id = leaf_id;
  data.func_id = db.func_id;
  data.port_id = db.port_id;
  const uint32_t leaf_u = static_cast<uint32_t>(leaf_id.to_uint());
  const uint32_t func_u = static_cast<uint32_t>(db.func_id.to_uint()) % MAX_VFS;

  uint32_t vf_id = func_u;
  bool hierarchy_ok = true;
  if (leaf_vf_map_ram[leaf_u].valid) {
    vf_id = static_cast<uint32_t>(leaf_vf_map_ram[leaf_u].vf_id.to_uint());
  }

  uint32_t vm_id = 0;
  if (leaf_vm_map_ram[leaf_u].valid) {
    vm_id = leaf_to_vm_id[leaf_u];
  } else if (vf_id < MAX_VFS && vf_vm_map_ram[vf_id].valid) {
    vm_id = vf_to_vm_id[vf_id];
  } else if (leaf_vf_map_ram[leaf_u].valid) {
    hierarchy_ok = false;
  }

  uint32_t vmg_id = 0;
  if (vm_id < MAX_VMS && vm_vmg_map_ram[vm_id].valid) {
    vmg_id = vm_to_vmg_id[vm_id];
  } else if (leaf_vf_map_ram[leaf_u].valid && vm_id != 0u) {
    hierarchy_ok = false;
  }

  data.vf_id = vf_id;
  data.vm_id = vm_id;
  data.vmg_id = vmg_id;
  data.qtype = db.qtype;
  data.up = db.up;
  data.ctrlq = db.ctrlq;
  data.valid = true;
  data.cnt = db.cnt;
  // TODO: cir/eir 的映射策略进一步细化。
  data.vf_cir_eir = 0;
  data.vm_cir_eir = 0;
  data.vmg_cir_eir = 0;
  data.leaf_cir_eir = 0;

  data.bps_surplus = bps_crbal_table_ram[leaf_id];
  data.pps_surplus = pps_surplus[leaf_id];
  data.crs = crs_status[leaf_id];
  const bool bps_crdt_on = (mqm_reg.crdt_en & 1u) != 0u;
  const bool pps_sys_on = ((mqm_reg.pps_shap_sys >> 31) & 1u) != 0u;
  QueueData bps_data = data;
  QueueData pps_data = data;
  // 再做 PPS 侧迟滞 CRS 判定。
  pps_data.crs = pps_crs_for_leaf(leaf_id);
  pps_data.pps_surplus = pps_surplus[leaf_id];
  // 步骤3：按调试/使能位做最终 CRS 门控（force_normal/crdt_en/pps_sys_on）。
  if ((mqm_reg.crs_force_normal & 1u) != 0u) {
    bps_data.crs = CRC_SPACE::CrsStatus::CRS_ON;
    pps_data.crs = CRC_SPACE::CrsStatus::CRS_ON;
  }
  if (!bps_crdt_on) {
    bps_data.crs = CRC_SPACE::CrsStatus::CRS_OFF;
  }
  if (!pps_sys_on) {
    pps_data.crs = CRC_SPACE::CrsStatus::CRS_OFF;
  }
  if (!hierarchy_ok) {
    bps_data.crs = CRC_SPACE::CrsStatus::CRS_OFF;
    pps_data.crs = CRC_SPACE::CrsStatus::CRS_OFF;
  }
  // 流程步骤（文档 §6）：最终把请求分别送往 BPS/PPS。
  // 步骤4：把判定结果分别送往 BPS/PPS 请求口。
  const bool bps_ok = bps_request_port.nb_write(bps_data);
  const bool pps_ok = pps_request_port.nb_write(pps_data);
  const uint32_t flow_id = MT::lookup_flow(
      static_cast<uint32_t>(db.func_id.to_uint()),
      static_cast<uint32_t>(db.qid.to_uint()), db.ctrlq);
  MQM_TRACE_QD("QMU", MT::STG_CRS_GEN, "emit", flow_id, bps_data,
                static_cast<int32_t>(bps_data.crs), 0, "crs_gen");
  if (bps_ok) {
    mqm_reg.qmu_send_bps_crs_cnt = mqm_reg.qmu_send_bps_crs_cnt + 1u;
    MQM_TRACE_QD("QMU", MT::STG_BPS_REQ, "send", flow_id, bps_data,
                  static_cast<int32_t>(bps_data.crs), 0, "bps_request_port");
  }
  if (pps_ok) {
    mqm_reg.qmu_send_pps_crs_cnt = mqm_reg.qmu_send_pps_crs_cnt + 1u;
    MQM_TRACE_QD("QMU", MT::STG_PPS_REQ, "send", flow_id, pps_data,
                  static_cast<int32_t>(pps_data.crs), 0, "pps_request_port");
  }
  if (!bps_ok || !pps_ok) {
    mqm_reg.mqm_warning |= 1u;
  }
}

/* Method_queue_management — slot_4 SC_METHOD：仅触发一级调度 pick（RTL 流水后续级在 clk 推进）。
 * 无参数；绑定 slot_4.pos()。
 */
void QMU::Method_queue_management() {
  if (!rst_n.read() || !qmu_ready.read())
    return;
  if (lvl1_sched_valid_ || sched_l2_valid_) {
    return;
  }
  schedule_level1();
}

/* Method_flow_calibration — slot_4 流量校准：afifo→fifo 搬移，读 1 条反馈并修正信用/BD。
 * 无参数；绑定 slot_4.pos()，对应文档 §2.4.1.5 pkt_len_calibration。
 */
void QMU::Method_flow_calibration() {
  if (!rst_n.read() || !ready_flag) {
    return;
  }

  (void)drain_ep4_afifo_to_sync_fifo();

  if (ep4_fb_rd_ptr == ep4_fb_wr_ptr) {
    update_ep4_feedback_path_empty();
    refresh_qmu_fifo_status();
    return;
  }

  const FeedbackPayload pkt_fb = ep4_fb_fifo[ep4_fb_rd_ptr];
  if (pkt_fb.fb_valid && pkt_fb.leaf_id < MAX_LEAFS) {
    handle_pkt_feedback(pkt_fb);
    MQM_TRACE_EVT("QMU", MT::STG_EP4_FB, "calibrate", 0, 0, 0,
                  static_cast<uint32_t>(pkt_fb.leaf_id.to_uint()), 0, 0, 0,
                  false, static_cast<int32_t>(pkt_fb.len.to_uint()), 0,
                  "flow_calibration");
  }

  ep4_fb_rd_ptr =
      static_cast<sc_dt::sc_uint<11>>((ep4_fb_rd_ptr + 1) % kEp4FbFifoDepth);
  update_ep4_feedback_path_empty();
  refresh_qmu_fifo_status();
}

/* Method_chan_management — 每 clk 刷新通道 BD 阈值与流控状态。
 * 无参数；内部调用 update_flow_control()。
 */
void QMU::Method_chan_management() {
  // Handle channel management
  if (!rst_n.read() || !ready_flag)
    return;

  update_flow_control();
}

// =============================================================================
// 附录 Q：QMU.cpp 过程索引（与文件头 1)—8) 总览对应）
// =============================================================================
// Q00 vpe_db_transport — 门铃 TLM 写口。
// Q01 Thread_doorbell_parser — 门铃解析。
// Q02 Method_crs_generation — slot_16 CRS。
// Q03 Thread_bps_credit_table — 授权回收。
// Q04 Method_queue_management — slot_4 调度出队。
// Q09 Method_flow_calibration — EP4 反馈。
// Q11 Method_chan_management — 通道流控。
// Q16 Method_initialize_ram — 复位。
// Q34 结束。

