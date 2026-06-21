/*
 * ============================================================================
 * sc_main.cpp — 最小可运行仿真台（MQM + DummySink/Source）
 * ============================================================================
 * 绑定 QMU/VPE 门铃与 APB/EP4/BD socket；复位 10ns 后释放 1000ns。扩展台架时可
 * 替换 DummySource 为真实激励序列或从文件读门铃 trace。
 * 流水 trace 默认开启，进程结束自动导出 trace_out/mqm_pipeline_trace.html。
 * DummySink::b_transport 恒 OK，用于吸收 VPE 门铃与中断 socket 的 TLM 完成语义。
 * DummySource 仅占位 socket 名，便于与 MQM 端口表一一对应扩展。
 * 回归测试请使用 test_mqm（TEST_MODE）而非本最小 main。
 * ============================================================================
 */

// SM0 sc_main — 绑定时钟与复位，短仿真验证 elaboration。
// SM1 DummySink — 三 socket 吸收 db/qmu/int。
// SM2 DummySource — 五 initiator 占位，便于扩展序列。
// SM3 结束 sc_main.cpp 行注释附录。
#include <systemc.h>
#include "../inc/mqm_top.h"
#include <iostream>

SC_MODULE(DummySink) {
  tlm_utils::simple_target_socket<DummySink> db_sink_socket;
  tlm_utils::simple_target_socket<DummySink> qmu_db_sink_socket;
  tlm_utils::simple_target_socket<DummySink> int_sink_socket;

  SC_CTOR(DummySink)
      : db_sink_socket("db_sink_socket"),
        qmu_db_sink_socket("qmu_db_sink_socket"),
        int_sink_socket("int_sink_socket") {
    db_sink_socket.register_b_transport(this, &DummySink::b_transport);
    qmu_db_sink_socket.register_b_transport(this, &DummySink::b_transport);
    int_sink_socket.register_b_transport(this, &DummySink::b_transport);
  }

  void b_transport(tlm::tlm_generic_payload &trans, sc_core::sc_time &delay) {
    trans.set_response_status(tlm::TLM_OK_RESPONSE);
    delay += sc_time(1, SC_NS);
  }
};

SC_MODULE(DummySource) {
  tlm_utils::simple_initiator_socket<DummySource> db_src_socket;
  tlm_utils::simple_initiator_socket<DummySource> top_db_src_socket;
  tlm_utils::simple_initiator_socket<DummySource> apb_src_socket;
  tlm_utils::simple_initiator_socket<DummySource> ep4_src_socket;
  tlm_utils::simple_initiator_socket<DummySource> bd_src_socket;

  SC_CTOR(DummySource)
      : db_src_socket("db_src_socket"),
        top_db_src_socket("top_db_src_socket"),
        apb_src_socket("apb_src_socket"),
        ep4_src_socket("ep4_src_socket"),
        bd_src_socket("bd_src_socket") {}
};

int sc_main(int argc, char *argv[]) {
  (void)argc;
  (void)argv;

  sc_clock mqm_clk("mqm_clk", sc_time(1, SC_NS));
  sc_signal<bool> rst_n("rst_n");

  MQM mqm_top("mqm_top");
  DummySink sink("sink");
  DummySource src("src");
  if (!mqm_top.qmu_module) {
    std::cerr << "QMU module is not initialized." << std::endl;
    return 1;
  }

  mqm_top.mqm_clk(mqm_clk);
  mqm_top.rst_n(rst_n);
  mqm_top.vpe_db_out_socket.bind(sink.db_sink_socket);
  mqm_top.qmu_module->vpe_db_out_socket.bind(sink.qmu_db_sink_socket);
  mqm_top.int_socket.bind(sink.int_sink_socket);
  src.db_src_socket.bind(mqm_top.qmu_module->vpe_db_in_socket);
  src.top_db_src_socket.bind(mqm_top.vpe_db_in_socket);
  src.apb_src_socket.bind(mqm_top.apb_socket);
  src.ep4_src_socket.bind(mqm_top.ep4_fb_socket);
  src.bd_src_socket.bind(mqm_top.epeg_bd_fb_socket);

  rst_n.write(false);
  sc_start(10, SC_NS);
  rst_n.write(true);
  sc_start(1000, SC_NS);

  std::cout << "MQM simulation completed successfully!" << std::endl;
  return 0;
}
