#ifndef MQM_TOP_H
#define MQM_TOP_H

/*
 * ============================================================================
 * MQM — 仿真顶层：子模块例化、TLM Socket、时序控制器与 APB 配置入口
 * ============================================================================
 * Thread_timing_controller() 产生 slot_4/8/16/32；apb / vpe_db / ep4 / bd 四类
 * b_transport 将测试台激励映射到 qmu_reg 与间接 RAM。MQM_CFGMT 为占位桩。
 * ============================================================================
 */

// MH0 apb_socket — 配置与间接 RAM 统一入口（见 mqm_top.cpp）。
// MH1 vpe_db_in_socket / vpe_db_out_socket — Host 门铃进、VPE 门铃出。
// MH2 ep4_fb_socket / epeg_bd_fb_socket — 反馈仿真入口。
// MH3 int_socket — 中断线占位。
// MH4 pps_ready_sig — PPS 就绪 wired 到子模块 sc_out。
// MH5 ram_contents — 16KB 影子 RAM，仅仿真。
// MH6 结束 mqm_top.h 行注释附录。

#include "systemc.h"
#include "tlm.h"
#include "tlm_utils/simple_initiator_socket.h"
#include "tlm_utils/simple_target_socket.h"

#include "bps_crdt_shap.h"
#include "mqm_regs.h"
#include "pps_crdt_shap.h"
#include "qmu.h"
#include "wqm.h"

// Interrupt types
enum InterruptType { INT_FATAL_ERROR, INT_WARNING };

SC_MODULE(MQM) {
public:
  // Clock and Reset
  sc_core::sc_in<bool> mqm_clk;
  sc_core::sc_in<bool> rst_n;

  // APB Interface
  tlm_utils::simple_target_socket<MQM> apb_socket;

  // VPE Doorbell Interfaces
  tlm_utils::simple_target_socket<MQM> vpe_db_in_socket;
  tlm_utils::simple_initiator_socket<MQM> vpe_db_out_socket;

  // Feedback Interfaces
  tlm_utils::simple_target_socket<MQM> ep4_fb_socket;
  tlm_utils::simple_target_socket<MQM> epeg_bd_fb_socket;

  // Interrupt Interface
  tlm_utils::simple_initiator_socket<MQM> int_socket;

  // Sub-modules
  std::unique_ptr<QMU> qmu_module;
  std::unique_ptr<BPS_CRDT_SHAP> bps_crdt_shap_module;
  std::unique_ptr<PPS_CRDT_SHAP> pps_crdt_shap_module;

  // TODO: Add MQM_CFGMT module when implemented
  std::unique_ptr<class MQM_CFGMT> cfgmt_module;

  // Timing Controller signals
  sc_signal<bool> slot_4;
  sc_signal<bool> slot_8;
  sc_signal<bool> slot_16;
  sc_signal<bool> slot_32;

  // Internal signals for communication between modules
  sc_signal<bool> mqm_ready;
  sc_signal<bool> apb_access_error;
  sc_signal<bool> ecc_error_1bit;
  sc_signal<bool> ecc_error_2bit;
  sc_signal<bool> pps_ready_sig;

  // Statistics registers
  sc_signal<sc_dt::sc_uint<32>> db_in_total_count;
  sc_signal<sc_dt::sc_uint<32>> host_counter;
  sc_signal<sc_dt::sc_uint<32>> ap_counter;

  // Constructor
  SC_CTOR(MQM)
      : apb_socket("apb_socket"), vpe_db_in_socket("vpe_db_in_socket"),
        vpe_db_out_socket("vpe_db_out_socket"), ep4_fb_socket("ep4_fb_socket"),
        epeg_bd_fb_socket("epeg_bd_fb_socket"), int_socket("int_socket"),
        slot_4("slot_4"), slot_8("slot_8"), slot_16("slot_16"),
        slot_32("slot_32"), mqm_ready("mqm_ready"),
        apb_access_error("apb_access_error"), ecc_error_1bit("ecc_error_1bit"),
        ecc_error_2bit("ecc_error_2bit"), pps_ready_sig("pps_ready_sig"),
        db_in_total_count("db_in_total_count"), host_counter("host_counter"),
        ap_counter("ap_counter") {
    // Initialize sub-modules
    qmu_module = std::make_unique<QMU>("qmu_module");
    bps_crdt_shap_module =
        std::make_unique<BPS_CRDT_SHAP>("bps_crdt_shap_module");
    pps_crdt_shap_module =
        std::make_unique<PPS_CRDT_SHAP>("pps_crdt_shap_module");

    // TODO: Initialize cfgmt module when implemented
    // cfgmt_module = std::make_unique<MQM_CFGMT>("cfgmt_module");

    // Bind clocks and resets
    qmu_module->mqm_clk(mqm_clk);
    qmu_module->rst_n(rst_n);

    bps_crdt_shap_module->mqm_clk(mqm_clk);
    bps_crdt_shap_module->rst_n(rst_n);

    pps_crdt_shap_module->mqm_clk(mqm_clk);
    pps_crdt_shap_module->rst_n(rst_n);
    pps_crdt_shap_module->pps_ready(pps_ready_sig);

    // Connect timing signals
    qmu_module->slot_4(slot_4);
    qmu_module->slot_8(slot_8);
    qmu_module->slot_16(slot_16);
    qmu_module->slot_32(slot_32);

    bps_crdt_shap_module->slot_4(slot_4);
    bps_crdt_shap_module->slot_8(slot_8);
    bps_crdt_shap_module->slot_16(slot_16);
    bps_crdt_shap_module->slot_32(slot_32);

    pps_crdt_shap_module->slot_4(slot_4);
    pps_crdt_shap_module->slot_8(slot_8);
    pps_crdt_shap_module->slot_16(slot_16);
    pps_crdt_shap_module->slot_32(slot_32);

    // Connect inter-module signals
    qmu_module->qmu_ready(mqm_ready);
    qmu_module->bps_credit_status(bps_crdt_shap_module->credit_status);
    qmu_module->pps_credit_status(pps_crdt_shap_module->credit_status);
    
    qmu_module->pps_request_port(pps_crdt_shap_module->pps_in_data);
    qmu_module->bps_request_port(bps_crdt_shap_module->bps_in_data);
    // Register socket callbacks
    apb_socket.register_b_transport(this, &MQM::apb_transport);
    vpe_db_in_socket.register_b_transport(this, &MQM::vpe_db_in_transport);
    ep4_fb_socket.register_b_transport(this, &MQM::ep4_fb_transport);
    epeg_bd_fb_socket.register_b_transport(this, &MQM::epeg_bd_fb_transport);

    // Initialize timing controller
    SC_THREAD(Thread_timing_controller);
    sensitive << mqm_clk.pos();

    initialize_ram_contents();
  }

  // TLM transport implementations
  void apb_transport(tlm::tlm_generic_payload & trans,
                     sc_core::sc_time & delay);
  void vpe_db_in_transport(tlm::tlm_generic_payload & trans,
                           sc_core::sc_time & delay);
  void ep4_fb_transport(tlm::tlm_generic_payload & trans,
                        sc_core::sc_time & delay);
  void epeg_bd_fb_transport(tlm::tlm_generic_payload & trans,
                            sc_core::sc_time & delay);

  // ----- SC_THREAD 进程入口 -----
  void Thread_timing_controller();

  // Configuration and initialization methods
  void handle_apb_config(tlm::tlm_generic_payload & trans);
  void initialize_ram_contents();
  void handle_indirect_access(tlm::tlm_generic_payload & trans);

  void run_sched_cfg_indirect(uint32_t packed_addr, uint32_t &d0,
                              uint32_t &d1);
  void run_QMU_cfg_indirect(uint32_t packed_addr, uint32_t &d0,
                            uint32_t &d1);
  /** 树 RAM 变更或 dy_change_enable 重新打开后，刷新 QMU/BPS/PPS 挂接镜像。 */
  void sync_tree_attach_mirrors();

private:
  // Storage for RAM contents (simulated)
  uint8_t ram_contents[16384]; // Simulated RAM
};

// Definition for the missing MQM_CFGMT module
SC_MODULE(MQM_CFGMT) {
public:
  sc_core::sc_in<bool> mqm_clk;
  sc_core::sc_in<bool> rst_n;

  // Timing signals
  sc_core::sc_in<bool> slot_4;
  sc_core::sc_in<bool> slot_8;
  sc_core::sc_in<bool> slot_16;
  sc_core::sc_in<bool> slot_32;

  // Constructor
  SC_CTOR(MQM_CFGMT) {
    // Initialize configuration management logic
  }

  // Configuration register map
  sc_dt::sc_uint<32> config_regs[256];

  // APB bus interface handling
  void handle_apb_access(tlm::tlm_generic_payload & trans);

  // RAM indirect access handling
  void handle_ram_access(tlm::tlm_generic_payload & trans);

  // Initialization sequence
  void perform_initialization();
};

#endif /* MQM_TOP_H */

