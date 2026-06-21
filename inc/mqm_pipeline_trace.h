#ifndef MQM_PIPELINE_TRACE_H
#define MQM_PIPELINE_TRACE_H

/*
 * mqm_pipeline_trace.h — MQM 工程级流水 trace，导出 JSON/HTML 用于数据流可视化与对齐分析。
 *
 * 默认开启；设置 MQM_TRACE=0 可关闭。
 * 输出：MQM_TRACE_OUT（默认 trace_out/mqm_pipeline_trace.html）
 * 生命周期：首次事件或 register_flow 时自动 init；进程退出时自动 export。
 * 可选：MQM_TRACE_EXPORT() 在仿真中途手动导出。
 *
 * 各 stage 常量与 PIPELINE_STAGES 顺序一致，便于 HTML 侧做流水对齐。
 */

#include "systemc.h"
#include <cstdint>
#include <cstdlib>

struct QueueData;

namespace mqm_trace {

/** 流水阶段 ID（与 HTML viewer 中 stage_order 对齐） */
constexpr const char *STG_HOST_DB_IN = "host_db_in";
constexpr const char *STG_DB_AFIFO_WR = "db_afifo_wr";
constexpr const char *STG_DB_PARSER = "db_parser";
constexpr const char *STG_CREDIT_GEN_WR = "credit_gen_wr";
constexpr const char *STG_CRS_GEN = "crs_gen";
constexpr const char *STG_BPS_REQ = "bps_req";
constexpr const char *STG_PPS_REQ = "pps_req";
constexpr const char *STG_BPS_AUTH_REQ = "bps_auth_req";
constexpr const char *STG_BPS_AUTH_MERGE = "bps_auth_merge";
constexpr const char *STG_BPS_AUTH_L1_LEAF = "bps_auth_l1_leaf";
constexpr const char *STG_BPS_AUTH_L2_VF = "bps_auth_l2_vf";
constexpr const char *STG_BPS_AUTH_L3_VM = "bps_auth_l3_vm";
constexpr const char *STG_BPS_AUTH_L4_VMG = "bps_auth_l4_vmg";
constexpr const char *STG_BPS_AUTH_GRANT = "bps_auth_grant";
constexpr const char *STG_BPS_TOKEN = "bps_token_tick";
constexpr const char *STG_BPS_AUTH = "bps_auth_tick";
constexpr const char *STG_PPS_AUTH_REQ = "pps_auth_req";
constexpr const char *STG_PPS_AUTH_MERGE = "pps_auth_merge";
constexpr const char *STG_PPS_AUTH_L1_LEAF = "pps_auth_l1_leaf";
constexpr const char *STG_PPS_AUTH_L2_VF = "pps_auth_l2_vf";
constexpr const char *STG_PPS_AUTH_L3_VM = "pps_auth_l3_vm";
constexpr const char *STG_PPS_AUTH_GRANT = "pps_auth_grant";
constexpr const char *STG_PPS_TOKEN = "pps_token_tick";
constexpr const char *STG_PPS_GRANT_SLOT = "pps_grant_tick";
constexpr const char *STG_BPS_CRDT_RET = "bps_crdt_ret";
constexpr const char *STG_PPS_CRDT_RET = "pps_crdt_ret";
constexpr const char *STG_ENQUEUE = "enqueue";
constexpr const char *STG_SCHED_L1 = "sched_l1";
constexpr const char *STG_SCHED_L2 = "sched_l2";
constexpr const char *STG_VPE_OUT = "vpe_out";
constexpr const char *STG_EP4_FB = "ep4_fb";
constexpr const char *STG_TIMING_SLOT = "timing_slot";

void init();
bool enabled();
void shutdown();

/** 新门铃进入时分配 flow_id，供后续节点关联同一条业务流。 */
uint32_t register_flow(uint32_t func_id, uint32_t qid, bool ctrlq);
uint32_t lookup_flow(uint32_t func_id, uint32_t qid, bool ctrlq);

void event_raw(const char *module, const char *stage, const char *action,
               uint32_t flow_id, uint32_t func_id, uint32_t qid, uint32_t leaf_id,
               uint32_t vf_id, uint32_t vm_id, uint32_t vmg_id, bool ctrlq,
               int32_t extra0, int32_t extra1, const char *detail);

void event_qd(const char *module, const char *stage, const char *action,
              uint32_t flow_id, const QueueData &qd, int32_t extra0,
              int32_t extra1, const char *detail);

/** 同一 flow_id + stage 仅记录首条（用于 BPS/PPS 四级授权每级一次）。 */
void event_qd_once(const char *module, const char *stage, const char *action,
                   uint32_t flow_id, const QueueData &qd, int32_t extra0,
                   int32_t extra1, const char *detail);

/** 四级授权流水（仅 trace 时间错开，不改变仿真）；dir>0 为 Leaf→VMG 上行，dir<0 为 VMG→Leaf 下行。 */
void event_qd_auth_pipeline(const char *module, const QueueData &qd,
                            int32_t dir, const char *detail_prefix);

/** 导出自包含 HTML（内嵌 JSON + 时间线/对齐视图）。 */
bool export_html(const char *path);

/** 仅导出 JSON（与 HTML 内嵌结构相同）。 */
bool export_json(const char *path);

/** 仿真绝对时间（纳秒）。 */
inline uint64_t now_ns() {
  const sc_core::sc_time t = sc_core::sc_time_stamp();
  const sc_core::sc_time one_ns(1, sc_core::SC_NS);
  return static_cast<uint64_t>(t.to_double() / one_ns.to_double());
}

/** 时钟沿计数；test 使用 1ns 周期时 cycle 与 time_ns 一致。 */
inline uint64_t now_cycle() { return now_ns(); }

} // namespace mqm_trace

#define MQM_TRACE_INIT() mqm_trace::init()
#define MQM_TRACE_SHUTDOWN() mqm_trace::shutdown()
#define MQM_TRACE_EXPORT()                                                       \
  do {                                                                           \
    if (mqm_trace::enabled()) {                                                  \
      const char *out = std::getenv("MQM_TRACE_OUT");                            \
      if (out == nullptr || out[0] == '\0')                                      \
        out = "trace_out/mqm_pipeline_trace.html";                               \
      (void)mqm_trace::export_html(out);                                         \
    }                                                                            \
  } while (0)

#define MQM_TRACE_EVT(mod, stage, act, flow, func, qid, leaf, vf, vm, vmg, ctrl, \
                      x0, x1, detail)                                            \
  do {                                                                           \
    if (mqm_trace::enabled())                                                    \
      mqm_trace::event_raw(mod, stage, act, flow, func, qid, leaf, vf, vm, vmg,  \
                           ctrl, x0, x1, detail);                                \
  } while (0)

#define MQM_TRACE_QD(mod, stage, act, flow, qd, x0, x1, detail)                  \
  do {                                                                           \
    if (mqm_trace::enabled())                                                    \
      mqm_trace::event_qd(mod, stage, act, flow, qd, x0, x1, detail);            \
  } while (0)

#define MQM_TRACE_QD_ONCE(mod, stage, act, flow, qd, x0, x1, detail)              \
  do {                                                                           \
    if (mqm_trace::enabled())                                                    \
      mqm_trace::event_qd_once(mod, stage, act, flow, qd, x0, x1, detail);       \
  } while (0)

#define MQM_TRACE_AUTH_PIPELINE(mod, qd, dir, prefix)                            \
  do {                                                                           \
    if (mqm_trace::enabled())                                                    \
      mqm_trace::event_qd_auth_pipeline(mod, qd, dir, prefix);                    \
  } while (0)

#endif
