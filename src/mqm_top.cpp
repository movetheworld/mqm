/*
 * ============================================================================
 * mqm_top.cpp — MQM::TLM 回调、APB 窗口分派、timing_controller 与 RAM 初值
 * ============================================================================
 * kApbCfgBase..End 映射 mqm_reg；kApbRamBase..End 为 16KB 间接窗口。run_sched_cfg_indirect
 * 在写树 RAM 后触发 QMU 映射刷新。initialize_ram_contents 与 qmu::initialize_ram 配合。
 * ============================================================================
 */
#include "../inc/mqm_top.h"
#include "../inc/mqm_sched_ram.h"
#include "../inc/mqm_pipeline_trace.h"
#include <algorithm>

namespace MT = mqm_trace;
#include <cstdint>
#include <cstring>

namespace {
constexpr sc_dt::uint64 kApbCfgBase = 0x0000;
constexpr sc_dt::uint64 kApbCfgEnd =
    (static_cast<sc_dt::uint64>(MQM_MAP_SIZE) + 0xfffu) & ~0xfffULL;
constexpr sc_dt::uint64 kApbRamBase = kApbCfgEnd;
constexpr sc_dt::uint64 kApbRamEnd = kApbRamBase + 16384;
constexpr uint64_t kRamSizeBytes = 16384;

/* is_read_only_offset — 判断 APB 配置区偏移是否为只读状态寄存器。
 * 参数：off — mqm_reg 内字节偏移。
 * 返回：只读为 true。
 */
inline bool is_read_only_offset(std::size_t off) {
  switch (off) {
  case MQM_READY_OFS:
  case MQM_BPS_SHAP_READY_OFS:
  case MQM_PPS_READY_OFS:
  case MQM_PUBLIC_BD_NUM_OFS:
  case MQM_CHAN_SCH_STAT_OFS:
  case MQM_VF_LIST_STAT_OFS:
    return true;
  default:
    break;
  }
  return false;
}

/* is_counter_offset — 判断偏移是否为统计计数寄存器（可读清模式）。
 * 参数：off — mqm_reg 内字节偏移。
 * 返回：属于计数器区为 true。
 */
inline bool is_counter_offset(std::size_t off) {
  if ((off >= MQM_CREDIT_GENERATOR_CNT_OFS && off <= MQM_VF_CREDIT_CNT_OFS) ||
      (off >= MQM_LEAF_ID_RANGE_CNT_OFS && off <= MQM_CRSOFF_ID_RANGE_CNT_OFS) ||
      (off >= MQM_VF_TOKEN_C_CNT_OFS && off <= MQM_LEAF_TOKEN_E_CNT_OFS) ||
      (off >= MQM_PPS_CREDIT_SEND_CNT_OFS && off <= MQM_PPS_VM_TOKEN_C_CNT_OFS) ||
      (off >= MQM_QMU_TOTAL_IN_CNT_OFS &&
       off <= MQM_EPEG_DEQ_FB_NUM_CHAN15_CNT_OFS)) {
    return true;
  }
  return false;
}

} // namespace

/* run_sched_cfg_indirect — APB 间接访问调度 RAM；写树表后触发 QMU 映射刷新。
 * 参数：packed_addr — 间接地址包（含 ram_id/读写位）；d0/d1 — 入出 64bit 数据低/高半。
 */
void MQM::run_sched_cfg_indirect(uint32_t packed_addr, uint32_t &d0,
                                 uint32_t &d1) {
  const bool is_read = ((packed_addr >> 31) & 1u) != 0u;
  uint32_t t0 = d0;
  uint32_t t1 = d1;
  if (!mqm_sched_ram_dispatch(packed_addr, is_read, &t0, &t1)) {
    if (is_read) {
      d0 = 0u;
      d1 = 0u;
    }
    return;
  }
  d0 = t0;
  d1 = t1;
  if (!is_read) {
    const uint32_t rid = (packed_addr >> 20) & 0x7ffu;
    const bool is_tree =
        rid == MQM_SCHED_RAM_VM_VMG_TREE || rid == MQM_SCHED_RAM_VF_VM_TREE ||
        rid == MQM_SCHED_RAM_LEAF_VF_TREE || rid == MQM_SCHED_RAM_LEAF_CHAN_ID;
    if (is_tree) {
      sync_tree_attach_mirrors();
    }
  }
}

void MQM::sync_tree_attach_mirrors() {
  qmu_module->sync_from_sched_tree_ram();
  bps_crdt_shap_module->sync_leaf_attach_from_qmu(*qmu_module);
  pps_crdt_shap_module->sync_leaf_attach_from_qmu(*qmu_module);
}

/* run_QMU_cfg_indirect — QMU legacy 16KB 线性间接窗口访问。
 * 参数：packed_addr — 间接地址包；d0/d1 — 入出数据（d1 通常为 0）。
 */
void MQM::run_QMU_cfg_indirect(uint32_t packed_addr, uint32_t &d0,
                               uint32_t &d1) {
  const bool is_read = ((packed_addr >> 31) & 1u) != 0u;
  uint32_t t0 = d0;
  uint32_t t1 = d1;
  (void)mqm_sched_ram_QMU_legacy_access(packed_addr, is_read, &t0, &t1);
  d0 = t0;
  d1 = t1;
}

/* apb_transport — APB TLM 入口：配置区与 16KB RAM 区路由读写。
 * 参数：trans — TLM 事务；delay — 模拟传输延迟（出参累加）。
 */
void MQM::apb_transport(tlm::tlm_generic_payload &trans,
                        sc_core::sc_time &delay) {
  const tlm::tlm_command cmd = trans.get_command();
  const sc_dt::uint64 addr = trans.get_address();

  if (trans.get_data_ptr() == nullptr || trans.get_data_length() == 0) {
    apb_access_error.write(true);
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  if (cmd == tlm::TLM_WRITE_COMMAND) {
    if (addr >= kApbCfgBase && addr < kApbCfgEnd) {
      handle_apb_config(trans);
    } else if (addr >= kApbRamBase && addr < kApbRamEnd) {
      handle_indirect_access(trans);
    } else {
      apb_access_error.write(true);
      trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
      return;
    }
  } else if (cmd == tlm::TLM_READ_COMMAND) {
    if (addr >= kApbCfgBase && addr < kApbCfgEnd) {
      handle_apb_config(trans);
    } else if (addr >= kApbRamBase && addr < kApbRamEnd) {
      handle_indirect_access(trans);
    } else {
      apb_access_error.write(true);
      trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
      return;
    }
  } else {
    apb_access_error.write(true);
    trans.set_response_status(tlm::TLM_COMMAND_ERROR_RESPONSE);
    return;
  }

  if (trans.get_response_status() != tlm::TLM_GENERIC_ERROR_RESPONSE &&
      trans.get_response_status() != tlm::TLM_COMMAND_ERROR_RESPONSE) {
    trans.set_response_status(tlm::TLM_OK_RESPONSE);
  }
  delay += sc_time(10, SC_NS);
}

/* vpe_db_in_transport — 外部门铃 TLM 写口，转发至 QMU::vpe_db_transport。
 * 参数：trans — TLM 写事务；delay — 模拟延迟。
 */
namespace {
const sc_core::sc_time kMqmDoorbellIngressDelay(1, sc_core::SC_NS);
} // namespace

void MQM::vpe_db_in_transport(tlm::tlm_generic_payload &trans,
                              sc_core::sc_time &delay) {
  // Forward external doorbell write transaction to QMU.
  if (!qmu_module) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }
  if (trans.get_command() == tlm::TLM_WRITE_COMMAND &&
      trans.get_data_ptr() != nullptr &&
      trans.get_data_length() >= sizeof(DoorbellPayload)) {
    const DoorbellPayload *db =
        reinterpret_cast<const DoorbellPayload *>(trans.get_data_ptr());
    const uint32_t flow_id = MT::register_flow(
        static_cast<uint32_t>(db->func_id.to_uint()),
        static_cast<uint32_t>(db->qid.to_uint()), db->ctrlq);
    MQM_TRACE_EVT("MQM", MT::STG_HOST_DB_IN, "recv", flow_id,
                  static_cast<uint32_t>(db->func_id.to_uint()),
                  static_cast<uint32_t>(db->qid.to_uint()), 0, 0, 0, 0,
                  db->ctrlq, static_cast<int32_t>(db->cnt.to_uint()), 0,
                  "vpe_db_in");
  }
  delay += kMqmDoorbellIngressDelay;
  qmu_module->vpe_db_transport(trans, delay);
}

/* ep4_fb_transport — EP4 包长反馈 TLM 写口，转发至 QMU::update_ep4_afifo。
 * 参数：trans — TLM 写事务（载荷为 FeedbackPayload）；delay — 模拟延迟。
 */
void MQM::ep4_fb_transport(tlm::tlm_generic_payload &trans,
                           sc_core::sc_time &delay) {
  if (!qmu_module) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }
  const tlm::tlm_command cmd = trans.get_command();
  FeedbackPayload *const data =
      reinterpret_cast<FeedbackPayload *>(trans.get_data_ptr());
  const unsigned int len = trans.get_data_length();

  if (cmd == tlm::TLM_WRITE_COMMAND && data != nullptr &&
      len >= sizeof(FeedbackPayload)) {
    bool ret = qmu_module->update_ep4_afifo(*data);
    if (!ret) {
      trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
      return;
    }
  } else if (cmd == tlm::TLM_WRITE_COMMAND) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  trans.set_response_status(tlm::TLM_OK_RESPONSE);
  delay += sc_time(8, SC_NS);
}

/* epeg_bd_fb_transport — EPEG BD 反馈 TLM 写口，转发至 QMU::handle_bd_feedback。
 * 参数：trans — TLM 写事务（载荷为 BdFeedbackPayload）；delay — 模拟延迟。
 */
void MQM::epeg_bd_fb_transport(tlm::tlm_generic_payload &trans,
                               sc_core::sc_time &delay) {
  if (!qmu_module) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }
  const tlm::tlm_command cmd = trans.get_command();
  BdFeedbackPayload *const data =
      reinterpret_cast<BdFeedbackPayload *>(trans.get_data_ptr());
  const unsigned int len = trans.get_data_length();

  if (cmd == tlm::TLM_WRITE_COMMAND && data != nullptr &&
      len >= sizeof(BdFeedbackPayload)) {
    qmu_module->handle_bd_feedback(*data);
  } else if (cmd == tlm::TLM_WRITE_COMMAND) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  trans.set_response_status(tlm::TLM_OK_RESPONSE);
  delay += sc_time(8, SC_NS);
}

/*
 * handle_apb_config — 字节读写 mqm_reg；处理间接命令寄存器并分派 sched/qmu 间接访问。
 * 参数：trans — TLM 读写事务（地址在 kApbCfgBase..kApbCfgEnd）。
 */
void MQM::handle_apb_config(tlm::tlm_generic_payload &trans) {
  const sc_dt::uint64 addr = trans.get_address();
  unsigned char *const data = trans.get_data_ptr();
  const unsigned int len = trans.get_data_length();

  if (data == nullptr || len == 0u) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }
  if (addr > static_cast<sc_dt::uint64>(MQM_MAP_SIZE) ||
      addr + static_cast<sc_dt::uint64>(len) >
          static_cast<sc_dt::uint64>(MQM_MAP_SIZE)) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  auto *const base =
      reinterpret_cast<volatile std::uint8_t *>(&mqm_reg);
  const std::size_t base_off = static_cast<std::size_t>(addr);

  if (trans.get_command() == tlm::TLM_WRITE_COMMAND) {
    if (is_read_only_offset(base_off)) {
      trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
      mqm_reg.mqm_warning |= 1u;
      return;
    }
    const uint32_t dy_before = mqm_reg.dy_change_enable;
    for (unsigned i = 0; i < len; ++i) {
      base[base_off + i] = static_cast<std::uint8_t>(data[i]);
    }
    if (base_off <= MQM_DY_CHANGE_ENABLE_OFS &&
        MQM_DY_CHANGE_ENABLE_OFS + sizeof(uint32_t) <= base_off + len &&
        (dy_before & 1u) == 0u && (mqm_reg.dy_change_enable & 1u) != 0u) {
      sync_tree_attach_mirrors();
    }
    if (base_off == MQM_CRDT_INDIRECT_CLR_OFS) {
      mqm_reg.crdt_indirect_cmd = 0u;
    } else if (base_off == MQM_SHAP_INDIRECT_CLR_OFS) {
      mqm_reg.shap_indirect_cmd = 0u;
    } else if (base_off == MQM_PPS_INDIRECT_CLR_OFS) {
      mqm_reg.pps_indirect_cmd = 0u;
    } else if (base_off == MQM_QMU_INDIRECT_CLR_OFS) {
      mqm_reg.qmu_indirect_cmd = 0u;
    } else if (base_off == MQM_CRDT_INDIRECT_CMD_OFS &&
               (mqm_reg.crdt_indirect_cmd & 1u) != 0u) {
      mqm_reg.crdt_indirect_cmd = 1u;
      uint32_t d0 = mqm_reg.crdt_indirect_data_n_0;
      uint32_t d1 = mqm_reg.crdt_indirect_data_n_1;
      run_sched_cfg_indirect(mqm_reg.crdt_indirect_addr, d0, d1);
      mqm_reg.crdt_indirect_data_n_0 = d0;
      mqm_reg.crdt_indirect_data_n_1 = d1;
      mqm_reg.crdt_indirect_cmd = 0u;
    } else if (base_off == MQM_SHAP_INDIRECT_CMD_OFS &&
               (mqm_reg.shap_indirect_cmd & 1u) != 0u) {
      mqm_reg.shap_indirect_cmd = 1u;
      uint32_t d0 = mqm_reg.shap_indirect_data_n_0;
      uint32_t d1 = mqm_reg.shap_indirect_data_n_1;
      run_sched_cfg_indirect(mqm_reg.shap_indirect_addr, d0, d1);
      mqm_reg.shap_indirect_data_n_0 = d0;
      mqm_reg.shap_indirect_data_n_1 = d1;
      mqm_reg.shap_indirect_cmd = 0u;
    } else if (base_off == MQM_PPS_INDIRECT_CMD_OFS &&
               (mqm_reg.pps_indirect_cmd & 1u) != 0u) {
      mqm_reg.pps_indirect_cmd = 1u;
      uint32_t d0 = mqm_reg.pps_indirect_data_n_0;
      uint32_t d1 = mqm_reg.pps_indirect_data_n_1;
      run_sched_cfg_indirect(mqm_reg.pps_indirect_addr, d0, d1);
      mqm_reg.pps_indirect_data_n_0 = d0;
      mqm_reg.pps_indirect_data_n_1 = d1;
      mqm_reg.pps_indirect_cmd = 0u;
    } else if (base_off == MQM_QMU_INDIRECT_CMD_OFS &&
               (mqm_reg.qmu_indirect_cmd & 1u) != 0u) {
      mqm_reg.qmu_indirect_cmd = 1u;
      uint32_t d0 = mqm_reg.qmu_indirect_data_n_0;
      uint32_t d1 = mqm_reg.qmu_indirect_data_n_1;
      run_QMU_cfg_indirect(mqm_reg.qmu_indirect_addr, d0, d1);
      mqm_reg.qmu_indirect_data_n_0 = d0;
      mqm_reg.qmu_indirect_data_n_1 = d1;
      mqm_reg.qmu_indirect_cmd = 0u;
    }
  } else if (trans.get_command() == tlm::TLM_READ_COMMAND) {
    for (unsigned i = 0; i < len; ++i) {
      data[i] = static_cast<unsigned char>(base[base_off + i]);
    }
    if (((mqm_reg.count_mode | mqm_reg.shap_count_mode | mqm_reg.pps_count_mode |
          mqm_reg.qmu_count_mode) &
         1u) != 0u &&
        is_counter_offset(base_off)) {
      for (unsigned i = 0; i < len; ++i) {
        base[base_off + i] = 0u;
      }
    }
  } else {
    trans.set_response_status(tlm::TLM_COMMAND_ERROR_RESPONSE);
    return;
  }
}

/* handle_indirect_access — 16KB ram_contents 线性镜像读写（大表初值灌入）。
 * 参数：trans — TLM 读写事务（地址在 kApbRamBase..kApbRamEnd）。
 */
void MQM::handle_indirect_access(tlm::tlm_generic_payload &trans) {
  const uint64_t addr = trans.get_address();
  unsigned char *const data = trans.get_data_ptr();
  const unsigned int len = trans.get_data_length();
  if (data == nullptr) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  const uint64_t ram_addr = addr - kApbRamBase;
  if (ram_addr >= kRamSizeBytes) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }
  if (len > (kRamSizeBytes - ram_addr)) {
    trans.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
    return;
  }

  if (trans.get_command() == tlm::TLM_WRITE_COMMAND) {
    for (uint32_t i = 0; i < len; i++) {
      ram_contents[ram_addr + i] = data[i];
    }
  } else if (trans.get_command() == tlm::TLM_READ_COMMAND) {
    for (uint32_t i = 0; i < len; i++) {
      data[i] = ram_contents[ram_addr + i];
    }
  } else {
    trans.set_response_status(tlm::TLM_COMMAND_ERROR_RESPONSE);
  }
}

/* initialize_ram_contents — MQM 构造阶段：清零 ram_contents、mqm_reg 并初始化 sched_ram。
 * 无参数；末尾调用 QMU::sync_from_sched_tree_ram。
 */
void MQM::initialize_ram_contents() {
  std::fill_n(ram_contents, kRamSizeBytes, static_cast<uint8_t>(0));
  std::memset(reinterpret_cast<void *>(&mqm_reg), 0, sizeof(mqm_reg));
  mqm_reg.dy_change_enable = 1u;
  mqm_sched_ram_init_defaults();
  sync_tree_attach_mirrors();
}

/*
 * Thread_timing_controller — SC_THREAD：每 clk 产生 slot_4/8/16/32 时隙信号。
 * 无参数；slot_16 上升沿累加 credit_generator_cnt。
 */
// ----- SC_THREAD 进程实现（与 mqm_top.h 注册顺序一致）-----

void MQM::Thread_timing_controller() {
  // Thread for timing controller - runs continuously
  while (true) {
    // 32-bit circular shift controller implementation
    static unsigned int cycle_count = 0;

    // Generate timing signals based on cycle count
    slot_4.write((cycle_count % 4) == 0);
    slot_8.write((cycle_count % 8) == 0);
    slot_16.write((cycle_count % 16) == 0);
    slot_32.write((cycle_count % 32) == 0);

    if ((cycle_count % 16) == 0) {
      mqm_reg.credit_generator_cnt = mqm_reg.credit_generator_cnt + 1u;
      MQM_TRACE_EVT("MQM", MT::STG_TIMING_SLOT, "slot16", 0, 0, 0, 0, 0, 0, 0,
                    false, static_cast<int32_t>(cycle_count), 0, "timing");
    }

    cycle_count++;

    // Wait for next clock cycle
    wait();
  }
}

// =============================================================================
// 附录 T：MQM 顶层回调与地址窗口（// 行注释索引导读）
// =============================================================================
// T00 apb_transport — 配置区 vs 16KB RAM 区二分路由。
// T01 handle_apb_config — 字节写 mqm_reg；间接命令分派 sched/qmu。
// T02 handle_indirect_access — ram_contents 线性读写。
// T03 run_sched_cfg_indirect — mqm_sched_ram_dispatch 包装。
// T04 run_QMU_cfg_indirect — QMU legacy 窗口。
// T05 timing_controller — slot 信号与 credit_generator_cnt。
// T06 vpe_db_in_transport — 门铃入口转发 QMU。
// T07 ep4_fb_transport / epeg_bd_fb_transport — 反馈入口占位实现。
// T08 initialize_ram_contents — 清零 + sched_ram 默认 + QMU 树同步。
// T09 is_read_only_offset / is_counter_offset — APB 保护策略。
// T10 kApbCfgBase/kApbRamBase — 与 MQM_MAP_SIZE 对齐的地址常量。
// T11 cfgmt_module — 预留 CFGMT 桩，当前未例化。
// T12 绑定：bps/pps/qmu slot 与 fifo 在 SC_CTOR 内完成。
// T13 调试：apb_access_error 拉高时检查地址越界与只读违规。
// T14 结束：mqm_top.cpp 附录完结。
// =============================================================================
