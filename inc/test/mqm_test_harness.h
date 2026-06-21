#ifndef MQM_TEST_HARNESS_H
#define MQM_TEST_HARNESS_H

/*
 * MQM SystemC 业务测试台：APB 主设备 + 门铃源/宿 + DUT 绑定与常用操作封装。
 * 供 test_mqm_business（GTest）与后续扩展用例复用。
 */

#include "../mqm_top.h"
#include "../mqm_regs.h"
#include "../mqm_sched_ram.h"
#include "../mqm_pipeline_trace.h"
#include "../wqm.h"
#include <cstdint>
#include <cstring>
#include <memory>

struct TestApbMaster : sc_module {
  tlm_utils::simple_initiator_socket<TestApbMaster> socket;

  SC_CTOR(TestApbMaster) : socket("socket") {}

  bool write32(uint64_t addr, uint32_t value) {
    tlm::tlm_generic_payload trans;
    sc_time delay = SC_ZERO_TIME;
    unsigned char data[4];
    std::memcpy(data, &value, sizeof(value));
    trans.set_command(tlm::TLM_WRITE_COMMAND);
    trans.set_address(addr);
    trans.set_data_ptr(data);
    trans.set_data_length(sizeof(data));
    socket->b_transport(trans, delay);
    return trans.get_response_status() == tlm::TLM_OK_RESPONSE;
  }

  bool read32(uint64_t addr, uint32_t &value) {
    tlm::tlm_generic_payload trans;
    sc_time delay = SC_ZERO_TIME;
    unsigned char data[4] = {0};
    trans.set_command(tlm::TLM_READ_COMMAND);
    trans.set_address(addr);
    trans.set_data_ptr(data);
    trans.set_data_length(sizeof(data));
    socket->b_transport(trans, delay);
    std::memcpy(&value, data, sizeof(value));
    return trans.get_response_status() == tlm::TLM_OK_RESPONSE;
  }
};

struct DummySink : sc_module {
  tlm_utils::simple_target_socket<DummySink> db_sink_socket;
  tlm_utils::simple_target_socket<DummySink> qmu_db_sink_socket;
  tlm_utils::simple_target_socket<DummySink> int_sink_socket;
  uint32_t qmu_out_count = 0;
  QueueData last_qmu_qd{};

  SC_CTOR(DummySink)
      : db_sink_socket("db_sink_socket"),
        qmu_db_sink_socket("qmu_db_sink_socket"),
        int_sink_socket("int_sink_socket") {
    db_sink_socket.register_b_transport(this, &DummySink::db_b_transport);
    qmu_db_sink_socket.register_b_transport(this, &DummySink::qmu_b_transport);
    int_sink_socket.register_b_transport(this, &DummySink::db_b_transport);
  }

  void db_b_transport(tlm::tlm_generic_payload &trans, sc_time &delay) {
    trans.set_response_status(tlm::TLM_OK_RESPONSE);
    delay += sc_time(1, SC_NS);
  }

  void qmu_b_transport(tlm::tlm_generic_payload &trans, sc_time &delay) {
    if (trans.get_data_ptr() != nullptr &&
        trans.get_data_length() >= sizeof(QueueData)) {
      last_qmu_qd = *reinterpret_cast<const QueueData *>(trans.get_data_ptr());
      ++qmu_out_count;
    }
    trans.set_response_status(tlm::TLM_OK_RESPONSE);
    delay += sc_time(1, SC_NS);
  }
};

struct DummySource : sc_module {
  tlm_utils::simple_initiator_socket<DummySource> qmu_db_src_socket;
  tlm_utils::simple_initiator_socket<DummySource> top_db_src_socket;
  tlm_utils::simple_initiator_socket<DummySource> ep4_src_socket;
  tlm_utils::simple_initiator_socket<DummySource> bd_src_socket;

  SC_CTOR(DummySource)
      : qmu_db_src_socket("qmu_db_src_socket"),
        top_db_src_socket("top_db_src_socket"),
        ep4_src_socket("ep4_src_socket"), bd_src_socket("bd_src_socket") {}

  bool send_doorbell(const DoorbellPayload &db) {
    tlm::tlm_generic_payload trans;
    sc_time delay = SC_ZERO_TIME;
    DoorbellPayload tmp = db;
    trans.set_command(tlm::TLM_WRITE_COMMAND);
    trans.set_address(0);
    trans.set_data_ptr(reinterpret_cast<unsigned char *>(&tmp));
    trans.set_data_length(sizeof(tmp));
    top_db_src_socket->b_transport(trans, delay);
    if (delay > SC_ZERO_TIME) {
      sc_start(delay);
    }
    return trans.get_response_status() == tlm::TLM_OK_RESPONSE;
  }
};

/** 间接端口选择（CRDT / SHAP / PPS 三路口径一致，仅寄存器偏移不同）。 */
enum class SchedPort {
  Crdt,
  Shap,
  Pps,
};

struct SchedIndirectRegs {
  uint32_t cmd_ofs;
  uint32_t addr_ofs;
  uint32_t d0_ofs;
  uint32_t d1_ofs;
};

inline SchedIndirectRegs sched_regs_for(SchedPort port) {
  switch (port) {
  case SchedPort::Crdt:
    return {MQM_CRDT_INDIRECT_CMD_OFS, MQM_CRDT_INDIRECT_ADDR_OFS,
            MQM_CRDT_INDIRECT_DATA_N_0_OFS, MQM_CRDT_INDIRECT_DATA_N_1_OFS};
  case SchedPort::Shap:
    return {MQM_SHAP_INDIRECT_CMD_OFS, MQM_SHAP_INDIRECT_ADDR_OFS,
            MQM_SHAP_INDIRECT_DATA_N_0_OFS, MQM_SHAP_INDIRECT_DATA_N_1_OFS};
  case SchedPort::Pps:
    return {MQM_PPS_INDIRECT_CMD_OFS, MQM_PPS_INDIRECT_ADDR_OFS,
            MQM_PPS_INDIRECT_DATA_N_0_OFS, MQM_PPS_INDIRECT_DATA_N_1_OFS};
  }
  return {0, 0, 0, 0};
}

/** 单例测试台：sc_main 中构造一次，GTest 用例共享。 */
class MqmTestBench {
public:
  sc_clock clk{"mqm_clk", sc_time(1, SC_NS)};
  sc_signal<bool> rst_n{"rst_n"};

  MQM dut{"mqm_top"};
  TestApbMaster apb{"apb"};
  DummySink sink{"sink"};
  DummySource src{"src"};

  MqmTestBench() {
    dut.mqm_clk(clk);
    dut.rst_n(rst_n);
    apb.socket.bind(dut.apb_socket);
    dut.vpe_db_out_socket.bind(sink.db_sink_socket);
    dut.qmu_module->vpe_db_out_socket.bind(sink.qmu_db_sink_socket);
    dut.int_socket.bind(sink.int_sink_socket);
    src.qmu_db_src_socket.bind(dut.qmu_module->vpe_db_in_socket);
    src.top_db_src_socket.bind(dut.vpe_db_in_socket);
    src.ep4_src_socket.bind(dut.ep4_fb_socket);
    src.bd_src_socket.bind(dut.epeg_bd_fb_socket);
    reset();
  }

  void reset() {
    rst_n.write(false);
    sc_start(10, SC_NS);
    rst_n.write(true);
    sc_start(50, SC_NS);
  }

  void advance_ns(uint64_t ns) { sc_start(static_cast<double>(ns), SC_NS); }

  QMU *qmu() const { return dut.qmu_module.get(); }
  BPS_CRDT_SHAP *bps() const { return dut.bps_crdt_shap_module.get(); }
  PPS_CRDT_SHAP *pps() const { return dut.pps_crdt_shap_module.get(); }

  bool sched_write(SchedPort port, uint32_t ram_id, uint32_t index,
                   uint32_t d0, uint32_t d1 = 0u) {
    const SchedIndirectRegs r = sched_regs_for(port);
    if (!apb.write32(r.d0_ofs, d0))
      return false;
    if (!apb.write32(r.d1_ofs, d1))
      return false;
    const uint32_t packed = (ram_id << 20) | (index & 0x7ffu);
    if (!apb.write32(r.addr_ofs, packed))
      return false;
    if (!apb.write32(r.cmd_ofs, 1u))
      return false;
    uint32_t cmd = 1u;
    if (!apb.read32(r.cmd_ofs, cmd))
      return false;
    return (cmd & 1u) == 0u;
  }

  bool program_vf_vm(uint32_t vf, uint32_t vm) {
    return sched_write(SchedPort::Crdt, MQM_SCHED_RAM_VF_VM_TREE, vf, vm);
  }

  bool program_vm_vmg(uint32_t vm, uint32_t vmg) {
    return sched_write(SchedPort::Crdt, MQM_SCHED_RAM_VM_VMG_TREE, vm, vmg);
  }

  bool program_leaf_vf(uint32_t leaf, uint32_t vf) {
    const uint32_t lf = leaf % MAX_LEAFS;
    const uint32_t word = (lf >> 2) & 0x7ffu;
    const unsigned lane = static_cast<unsigned>(lf & 3u);
    uint64_t pack =
        mqm_sched_ram_read_leaf_vf_tree_raw(word) & 0xffffffffffffULL;
    const uint64_t lane_mask = 0xfffULL << (lane * 12);
    pack = (pack & ~lane_mask) |
           ((static_cast<uint64_t>(vf & 0xfffu)) << (lane * 12));
    const uint32_t d0 = static_cast<uint32_t>(pack & 0xffffffffu);
    const uint32_t d1 = static_cast<uint32_t>((pack >> 32) & 0xffffu);
    return sched_write(SchedPort::Crdt, MQM_SCHED_RAM_LEAF_VF_TREE, word, d0,
                       d1);
  }

  bool program_leaf_chan_word(uint32_t word_idx, uint32_t packed16) {
    return sched_write(SchedPort::Pps, MQM_SCHED_RAM_LEAF_CHAN_ID, word_idx,
                       packed16);
  }

  static sc_dt::sc_uint<16> sched_leaf_for(const DoorbellPayload &db) {
    if (db.ctrlq) {
      return static_cast<sc_dt::sc_uint<16>>(mqm_reg.ctrlq_leaf_id & 0xffffu) %
             MAX_LEAFS;
    }
    return (db.func_id + (db.up << 12)) % MAX_LEAFS;
  }

  static DoorbellPayload make_db(uint16_t func_id, uint8_t up, uint16_t qid,
                                 bool ctrlq = false) {
    DoorbellPayload db{};
    db.db_valid = true;
    db.port_id = 1;
    db.func_id = func_id;
    db.up = up;
    db.qid = qid;
    db.qtype = 0;
    db.ctrlq = ctrlq;
    db.cnt = 1;
    return db;
  }

  static QueueData make_grant(const DoorbellPayload &db,
                              sc_dt::sc_uint<16> leaf_id) {
    QueueData g{};
    g.qid = db.qid;
    g.func_id = db.func_id;
    g.vf_id = db.func_id;
    g.vm_id = 0;
    g.vmg_id = 0;
    g.up = db.up;
    g.qtype = db.qtype;
    g.ctrlq = db.ctrlq;
    g.cnt = db.cnt;
    g.leaf_id = leaf_id;
    g.valid = true;
    g.crs = CRC_SPACE::CrsStatus::CRS_ON;
    return g;
  }

  void seed_bps_surplus(sc_dt::sc_uint<16> leaf, uint32_t bytes) {
    qmu()->bps_crbal_table_ram[leaf] = sc_dt::sc_uint<30>(bytes);
  }

  void enable_bps_pps() {
    mqm_reg.crdt_en = 1u;
    mqm_reg.pps_shap_sys = (1u << 31);
  }

  void prep_minimal_shaping(sc_dt::sc_uint<16> leaf, uint16_t func_id) {
    BPS_CRDT_SHAP *b = bps();
    PPS_CRDT_SHAP *p = pps();
    b->vmg_rate_cfg[0] = 100;
    b->vmg_single_token[0] = 100;
    b->vm_rate_cir_cfg[0] = 100;
    b->vm_cir_token[0] = 100;
    b->vf_rate_cir_cfg[func_id % MAX_VFS] = 100;
    b->vf_cir_token[func_id % MAX_VFS] = 100;
    b->leaf_rate_cir_cfg[leaf] = 100;
    b->leaf_cir_token[leaf] = 100;
    p->vm_rate_cfg[0] = 100;
    p->vm_token[0] = 100;
    p->vf_rate_cfg[func_id % MAX_VFS] = 100;
    p->vf_token[func_id % MAX_VFS] = 100;
    p->leaf_rate_cfg[leaf] = 100;
    p->leaf_token[leaf] = 100;
  }

  bool inject_bps_credit(const QueueData &qd) {
    while (!bps()->credit_status.nb_write(qd)) {
      advance_ns(1);
    }
    MQM_TRACE_AUTH_PIPELINE("BPS", qd, -1, "[test_inject] ");
    return true;
  }

  bool inject_pps_credit(const QueueData &qd) {
    while (!pps()->credit_status.nb_write(qd)) {
      advance_ns(1);
    }
    MQM_TRACE_AUTH_PIPELINE("PPS", qd, -1, "[test_inject] ");
    return true;
  }

#ifdef MQM_TEST_HOOKS
  uint32_t bps_leaf_parent_vf(uint32_t leaf) const {
    return static_cast<uint32_t>(
        bps()->test_leaf_parent_vf(leaf % MAX_LEAFS));
  }
  uint32_t bps_leaf_parent_vm(uint32_t leaf) const {
    return static_cast<uint32_t>(
        bps()->test_leaf_parent_vm(leaf % MAX_LEAFS));
  }
  uint32_t bps_leaf_parent_vmg(uint32_t leaf) const {
    return static_cast<uint32_t>(
        bps()->test_leaf_parent_vmg(leaf % MAX_LEAFS));
  }
  CRC_SPACE::CrsStatus bps_leaf_qmu_crs(uint32_t leaf) const {
    return bps()->test_leaf_qmu_crs(leaf % MAX_LEAFS);
  }
#endif
};

extern MqmTestBench *g_mqm_bench;

#endif /* MQM_TEST_HARNESS_H */
