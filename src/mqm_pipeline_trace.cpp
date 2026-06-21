#include "../inc/mqm_pipeline_trace.h"
#include "../inc/list_q.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace mqm_trace {

namespace {

struct TraceEvent {
  uint64_t seq = 0;
  uint64_t time_ns = 0;
  uint64_t cycle = 0;
  const char *module = "";
  const char *stage = "";
  const char *action = "";
  uint32_t flow_id = 0;
  uint32_t func_id = 0;
  uint32_t qid = 0;
  uint32_t leaf_id = 0;
  uint32_t vf_id = 0;
  uint32_t vm_id = 0;
  uint32_t vmg_id = 0;
  bool ctrlq = false;
  int32_t extra0 = 0;
  int32_t extra1 = 0;
  std::string detail;
};

constexpr std::size_t kMaxEvents = 500000u;

bool g_enabled = false;
bool g_inited = false;
uint64_t g_seq = 0;
uint32_t g_next_flow = 1;
std::vector<TraceEvent> g_events;
std::unordered_map<uint64_t, uint32_t> g_flow_map;
std::unordered_set<uint64_t> g_qd_once_keys;
std::unordered_set<uint64_t> g_auth_pipeline_keys;
bool g_export_registered = false;

uint64_t flow_key(uint32_t func_id, uint32_t qid, bool ctrlq) {
  return (static_cast<uint64_t>(func_id) << 17) |
         (static_cast<uint64_t>(qid) << 1) | (ctrlq ? 1u : 0u);
}

void json_escape(std::ostream &os, const std::string &s) {
  for (char c : s) {
    switch (c) {
    case '\\':
      os << "\\\\";
      break;
    case '"':
      os << "\\\"";
      break;
    case '\n':
      os << "\\n";
      break;
    case '\r':
      os << "\\r";
      break;
    case '\t':
      os << "\\t";
      break;
    default:
      if (static_cast<unsigned char>(c) < 0x20) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "\\u%04x",
                      static_cast<unsigned char>(c));
        os << buf;
      } else {
        os << c;
      }
      break;
    }
  }
}

void write_json(std::ostream &os) {
  os << "{\n";
  os << "  \"meta\": {\n";
  os << "    \"time_unit\": \"ns\",\n";
  os << "    \"clock_period_ns\": 1,\n";
  os << "    \"event_count\": " << g_events.size() << ",\n";
  os << "    \"flow_count\": " << (g_next_flow > 0 ? g_next_flow - 1 : 0)
     << "\n";
  os << "  },\n";
  os << "  \"stages\": [\n";
  os << "    {\"id\":\"host_db_in\",\"module\":\"MQM\",\"order\":0,\"label\":\"Host Doorbell In\"},\n";
  os << "    {\"id\":\"db_afifo_wr\",\"module\":\"QMU\",\"order\":1,\"label\":\"AFIFO Write\"},\n";
  os << "    {\"id\":\"db_parser\",\"module\":\"QMU\",\"order\":2,\"label\":\"Doorbell Parser\"},\n";
  os << "    {\"id\":\"credit_gen_wr\",\"module\":\"QMU\",\"order\":3,\"label\":\"Credit Generator\"},\n";
  os << "    {\"id\":\"crs_gen\",\"module\":\"QMU\",\"order\":4,\"label\":\"CRS Generation\"},\n";
  os << "    {\"id\":\"bps_req\",\"module\":\"QMU\",\"order\":5,\"label\":\"BPS Auth Req Send\"},\n";
  os << "    {\"id\":\"pps_req\",\"module\":\"QMU\",\"order\":6,\"label\":\"PPS Auth Req Send\"},\n";
  os << "    {\"id\":\"bps_auth_req\",\"module\":\"BPS\",\"order\":7,\"label\":\"BPS Auth Req In\"},\n";
  os << "    {\"id\":\"bps_auth_merge\",\"module\":\"BPS\",\"order\":8,\"label\":\"BPS Auth Merge\"},\n";
  os << "    {\"id\":\"bps_auth_l1_leaf\",\"module\":\"BPS\",\"order\":9,\"label\":\"BPS L1 Leaf Auth\"},\n";
  os << "    {\"id\":\"bps_auth_l2_vf\",\"module\":\"BPS\",\"order\":10,\"label\":\"BPS L2 VF Auth\"},\n";
  os << "    {\"id\":\"bps_auth_l3_vm\",\"module\":\"BPS\",\"order\":11,\"label\":\"BPS L3 VM Auth\"},\n";
  os << "    {\"id\":\"bps_auth_l4_vmg\",\"module\":\"BPS\",\"order\":12,\"label\":\"BPS L4 VMG Auth\"},\n";
  os << "    {\"id\":\"bps_auth_grant\",\"module\":\"BPS\",\"order\":13,\"label\":\"BPS Auth Grant Out\"},\n";
  os << "    {\"id\":\"bps_token_tick\",\"module\":\"BPS\",\"order\":14,\"label\":\"BPS Token Update\"},\n";
  os << "    {\"id\":\"bps_auth_tick\",\"module\":\"BPS\",\"order\":15,\"label\":\"BPS Auth Generator\"},\n";
  os << "    {\"id\":\"pps_auth_req\",\"module\":\"PPS\",\"order\":16,\"label\":\"PPS Auth Req In\"},\n";
  os << "    {\"id\":\"pps_auth_merge\",\"module\":\"PPS\",\"order\":17,\"label\":\"PPS Auth Merge\"},\n";
  os << "    {\"id\":\"pps_auth_l1_leaf\",\"module\":\"PPS\",\"order\":18,\"label\":\"PPS L1 Leaf Auth\"},\n";
  os << "    {\"id\":\"pps_auth_l2_vf\",\"module\":\"PPS\",\"order\":19,\"label\":\"PPS L2 VF Auth\"},\n";
  os << "    {\"id\":\"pps_auth_l3_vm\",\"module\":\"PPS\",\"order\":20,\"label\":\"PPS L3 VM Auth\"},\n";
  os << "    {\"id\":\"pps_auth_grant\",\"module\":\"PPS\",\"order\":21,\"label\":\"PPS Auth Grant Out\"},\n";
  os << "    {\"id\":\"pps_token_tick\",\"module\":\"PPS\",\"order\":22,\"label\":\"PPS Token Update\"},\n";
  os << "    {\"id\":\"pps_grant_tick\",\"module\":\"PPS\",\"order\":23,\"label\":\"PPS Grant Slot Tick\"},\n";
  os << "    {\"id\":\"bps_crdt_ret\",\"module\":\"QMU\",\"order\":24,\"label\":\"BPS Credit Return\"},\n";
  os << "    {\"id\":\"pps_crdt_ret\",\"module\":\"QMU\",\"order\":25,\"label\":\"PPS Credit Return\"},\n";
  os << "    {\"id\":\"enqueue\",\"module\":\"QMU\",\"order\":26,\"label\":\"Enqueue Lists\"},\n";
  os << "    {\"id\":\"sched_l1\",\"module\":\"QMU\",\"order\":27,\"label\":\"Schedule L1\"},\n";
  os << "    {\"id\":\"sched_l2\",\"module\":\"QMU\",\"order\":28,\"label\":\"Schedule L2\"},\n";
  os << "    {\"id\":\"vpe_out\",\"module\":\"QMU\",\"order\":29,\"label\":\"VPE Doorbell Out\"},\n";
  os << "    {\"id\":\"ep4_fb\",\"module\":\"QMU\",\"order\":30,\"label\":\"EP4 Feedback\"},\n";
  os << "    {\"id\":\"timing_slot\",\"module\":\"MQM\",\"order\":-1,\"label\":\"Timing Slot\"}\n";
  os << "  ],\n";
  os << "  \"events\": [\n";
  for (std::size_t i = 0; i < g_events.size(); ++i) {
    const TraceEvent &e = g_events[i];
    os << "    {";
    os << "\"seq\":" << e.seq;
    os << ",\"time_ns\":" << e.time_ns;
    os << ",\"cycle\":" << e.cycle;
    os << ",\"module\":\"" << e.module << "\"";
    os << ",\"stage\":\"" << e.stage << "\"";
    os << ",\"action\":\"" << e.action << "\"";
    os << ",\"flow_id\":" << e.flow_id;
    os << ",\"func_id\":" << e.func_id;
    os << ",\"qid\":" << e.qid;
    os << ",\"leaf_id\":" << e.leaf_id;
    os << ",\"vf_id\":" << e.vf_id;
    os << ",\"vm_id\":" << e.vm_id;
    os << ",\"vmg_id\":" << e.vmg_id;
    os << ",\"ctrlq\":" << (e.ctrlq ? "true" : "false");
    os << ",\"extra0\":" << e.extra0;
    os << ",\"extra1\":" << e.extra1;
    os << ",\"detail\":\"";
    json_escape(os, e.detail);
    os << "\"}";
    if (i + 1 < g_events.size()) {
      os << ",";
    }
    os << "\n";
  }
  os << "  ]\n";
  os << "}\n";
}

const char *kHtmlViewer = R"HTML(<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8"/>
<meta name="viewport" content="width=device-width, initial-scale=1"/>
<title>MQM Pipeline Trace</title>
<style>
:root{
  --bg:#0d1117;--panel:#161b22;--text:#e6edf3;--muted:#8b949e;--accent:#58a6ff;
  --grid:#30363d;--mqm:#a371f7;--qmu:#58a6ff;--bps:#3fb950;--pps:#d29922;
  --row-alt:#0d1117;--row-hi:#1f2937;--mono:Consolas,"Courier New",monospace
}
*{box-sizing:border-box}
body{margin:0;font-family:Segoe UI,system-ui,sans-serif;background:var(--bg);color:var(--text);font-size:13px}
header{padding:14px 20px;border-bottom:1px solid var(--grid);background:var(--panel);position:sticky;top:0;z-index:20}
h1{margin:0 0 6px;font-size:1.25rem;font-weight:600}
.meta{color:var(--muted);font-size:12px}
.toolbar{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-top:10px;padding:10px 12px;background:#21262d;border:1px solid var(--grid);border-radius:8px}
.toolbar label{display:flex;align-items:center;gap:6px;font-size:12px;color:var(--muted)}
input,select,button{background:#0d1117;color:var(--text);border:1px solid var(--grid);border-radius:6px;padding:5px 8px;font-size:12px}
button{cursor:pointer;font-weight:500} button:hover,button.active{border-color:var(--accent);color:var(--accent)}
button.primary{background:#238636;border-color:#238636;color:#fff}
button.primary:hover{background:#2ea043}
main{padding:16px 20px;display:grid;gap:14px}
.panel{background:var(--panel);border:1px solid var(--grid);border-radius:8px;overflow:hidden}
.panel-head{display:flex;justify-content:space-between;align-items:center;padding:10px 14px;border-bottom:1px solid var(--grid);background:#1c2128}
.panel-head h2{margin:0;font-size:14px;font-weight:600}
.panel-hint{font-size:11px;color:var(--muted)}
.panel-body{padding:0}
.tabs{display:flex;gap:4px}
.tab{padding:5px 12px;border:1px solid transparent;border-radius:6px;background:transparent;color:var(--muted);cursor:pointer;font-size:12px}
.tab.active{background:#21262d;border-color:var(--grid);color:var(--text)}
.view{display:none}.view.active{display:block}
/* debug log */
#logWrap{max-height:520px;overflow:auto}
.log-table{width:100%;border-collapse:collapse;font-family:var(--mono);font-size:11.5px;line-height:1.35}
.log-table th{position:sticky;top:0;background:#1c2128;color:var(--muted);text-align:left;padding:7px 8px;border-bottom:1px solid var(--grid);white-space:nowrap;z-index:2}
.log-table td{padding:5px 8px;border-bottom:1px solid #21262d;vertical-align:top;white-space:nowrap}
.log-table tr{cursor:pointer}
.log-table tr:hover td{background:var(--row-hi)}
.log-table tr.sel td{background:#264466}
.log-table tr.dim td{opacity:.35}
.col-seq{color:#79c0ff;width:48px}
.col-cycle{color:#ffa657;width:72px}
.col-dt{color:#8b949e;width:56px}
.col-mod{width:44px;font-weight:600}
.mod-MQM{color:var(--mqm)}.mod-QMU{color:var(--qmu)}.mod-BPS{color:var(--bps)}.mod-PPS{color:var(--pps)}
.col-stage{max-width:160px;overflow:hidden;text-overflow:ellipsis}
.col-action{color:#7ee787}
.col-flow{color:#d2a8ff}
.col-qid,.col-leaf{color:#c9d1d9}
.col-detail{color:var(--muted);max-width:220px;overflow:hidden;text-overflow:ellipsis}
/* swimlane */
.swim-scroll{overflow-x:auto;overflow-y:auto;max-height:560px}
.swim-grid{display:grid;grid-template-columns:240px 1fr;min-width:900px}
.swim-axis-row{grid-column:2;height:28px;position:relative;border-bottom:1px solid var(--grid);background:#1c2128}
.swim-axis-tick{position:absolute;top:0;transform:translateX(-50%);font-size:10px;color:var(--muted);padding-top:6px;border-left:1px solid #30363d;height:100%;padding-left:4px}
.swim-row{display:contents}
.swim-label{grid-column:1;padding:8px 10px;border-bottom:1px solid var(--grid);border-right:1px solid var(--grid);background:#161b22;font-size:11px;line-height:1.3}
.swim-label b{display:block;color:var(--text);font-size:12px}
.swim-label small{color:var(--muted)}
.swim-track{grid-column:2;position:relative;height:36px;border-bottom:1px solid var(--grid);background:#0d1117}
.swim-track svg.connector{position:absolute;inset:0;width:100%;height:100%;pointer-events:none}
.pill{position:absolute;top:7px;transform:translateX(-50%);padding:2px 7px;border-radius:4px;font-size:10px;font-family:var(--mono);white-space:nowrap;cursor:pointer;border:1px solid rgba(255,255,255,.15);z-index:1}
.pill:hover{z-index:3;outline:2px solid #fff;transform:translateX(-50%) scale(1.05)}
.pill-MQM{background:rgba(163,113,247,.35);color:#e2c5ff}
.pill-QMU{background:rgba(88,166,255,.3);color:#cae4ff}
.pill-BPS{background:rgba(63,185,80,.3);color:#b8f0c0}
.pill-PPS{background:rgba(210,153,34,.35);color:#ffe1a0}
.stage-count{position:absolute;top:50%;left:50%;transform:translate(-50%,-50%);font-size:11px;color:var(--muted)}
/* ladder */
.ladder-table{width:100%;border-collapse:collapse;font-size:12px}
.ladder-table th,.ladder-table td{padding:8px 10px;border-bottom:1px solid var(--grid);text-align:left}
.ladder-table th{color:var(--muted);background:#1c2128;position:sticky;top:0}
.ladder-table tr.hit td{background:rgba(88,166,255,.08)}
.ladder-table tr.miss td{color:#484f58}
.ladder-order{color:var(--muted);width:36px}
.ladder-dt{color:#3fb950;font-family:var(--mono)}
/* detail + mod filter bar (above log table) */
.detail-mod-bar{display:flex;align-items:center;justify-content:space-between;gap:16px;padding:8px 14px;border-top:1px solid var(--grid);background:#21262d;flex-wrap:wrap}
#detailBar{flex:1;min-width:180px;font-family:var(--mono);font-size:11px;color:var(--muted);min-height:20px}
#detailBar b{color:var(--text)}
.mod-filter-bar{display:flex;align-items:center;gap:8px;flex-shrink:0;margin-left:auto}
.mod-filter-title{font-size:11px;color:var(--muted);white-space:nowrap}
.mod-pingpong{display:inline-flex;gap:4px;flex-wrap:wrap}
.mod-toggle{padding:4px 10px;border-radius:6px;border:1px solid var(--grid);background:#0d1117;cursor:pointer;font-weight:700;font-size:11px;opacity:.32;transition:opacity .15s,box-shadow .15s}
.mod-toggle.on{opacity:1;box-shadow:0 0 0 1px currentColor}
.mod-toggle.mod-MQM{color:var(--mqm)} .mod-toggle.mod-MQM.on{background:rgba(163,113,247,.15)}
.mod-toggle.mod-QMU{color:var(--qmu)} .mod-toggle.mod-QMU.on{background:rgba(88,166,255,.12)}
.mod-toggle.mod-BPS{color:var(--bps)} .mod-toggle.mod-BPS.on{background:rgba(63,185,80,.12)}
.mod-toggle.mod-PPS{color:var(--pps)} .mod-toggle.mod-PPS.on{background:rgba(210,153,34,.15)}
.mod-toggle-all{padding:4px 8px;font-weight:500;color:var(--muted)}
.flow-pick-section{border-bottom:1px solid var(--grid)}
.flow-pick{display:flex;flex-wrap:wrap;gap:4px;padding:8px 14px;max-height:80px;overflow:auto;align-items:center}
.flow-pick-label{color:var(--muted);font-size:11px;margin-right:4px;white-space:nowrap}
.flow-chip{padding:2px 8px;border-radius:999px;border:1px solid var(--grid);background:#0d1117;font-size:11px;cursor:pointer;font-family:var(--mono);position:relative}
.flow-chip:hover,.flow-chip.active{border-color:var(--accent);color:var(--accent)}
.flow-chip.depth-4{border-color:#66380033}
.flow-chip.depth-9{border-color:#1f3a5f55}
.flow-chip.depth-14{border-color:#1a4d2e55}
.has-tip{cursor:help;position:relative}
.tip-pop{display:none;position:absolute;left:50%;top:calc(100% + 8px);transform:translateX(-50%);z-index:30;min-width:200px;max-width:300px;padding:8px 10px;border-radius:6px;border:1px solid #30363d;background:#21262d;color:#c9d1d9;font-size:11px;line-height:1.45;font-family:system-ui,sans-serif;font-weight:400;white-space:normal;text-align:left;box-shadow:0 8px 24px rgba(0,0,0,.45);pointer-events:none}
.tip-pop::before{content:'';position:absolute;bottom:100%;left:50%;margin-left:-5px;border:5px solid transparent;border-bottom-color:#30363d}
.has-tip:hover .tip-pop,.flow-chip:hover .tip-pop{display:block}
</style>
</head>
<body>
<header>
<h1>MQM Pipeline Trace — 编译调试跟踪</h1>
<div class="meta" id="summary"></div>
<div class="toolbar">
<label class="has-tip" id="flowFilterWrap">Flow <select id="flowFilter"><option value="0">全部流</option></select><span class="tip-pop" id="flowFilterTip">按 Flow ID 筛选单条业务。编号与下方 F 按钮一致；选项中显示 qid / leaf / CMDQ。</span></label>
<label><input type="checkbox" id="hideTicks" checked/> 隐藏周期 tick</label>
<label>关键字 <input type="text" id="kwFilter" placeholder="stage/action/detail" style="width:160px"/></label>
<button class="primary" id="btnApply">刷新</button>
<button id="btnReset">重置</button>
</div>
</header>
<main>
<section class="panel">
<div class="panel-head">
<div class="tabs">
<button class="tab active" data-view="log">调试日志</button>
<button class="tab" data-view="swim">流水泳道</button>
<button class="tab" data-view="ladder">单流阶梯</button>
</div>
<span class="panel-hint" id="viewHint">按 seq 顺序 · 点击行高亮同 Flow</span>
</div>
<div class="flow-pick" id="flowPick"></div>
<div class="detail-mod-bar">
  <div id="detailBar">选择一行事件查看完整字段</div>
  <div class="mod-filter-bar">
    <span class="mod-filter-title">Mod 过滤</span>
    <span id="modPingPong" class="mod-pingpong">
      <button type="button" class="mod-toggle mod-toggle-all on" id="modToggleAll" title="全选/全不选">ALL</button>
      <button type="button" class="mod-toggle mod-MQM on" data-mod="MQM">MQM</button>
      <button type="button" class="mod-toggle mod-QMU on" data-mod="QMU">QMU</button>
      <button type="button" class="mod-toggle mod-BPS on" data-mod="BPS">BPS</button>
      <button type="button" class="mod-toggle mod-PPS on" data-mod="PPS">PPS</button>
    </span>
  </div>
</div>
<div class="panel-body">
<div id="viewLog" class="view active">
<div id="logWrap"><table class="log-table"><thead><tr>
<th>#</th><th>Time(ns)</th><th>Cycle</th><th>Δt(ns)</th><th>Mod</th><th>Stage</th><th>Action</th><th>Flow</th><th>QID</th><th>Leaf</th><th>Detail</th>
</tr></thead><tbody id="logBody"></tbody></table></div>
</div>
<div id="viewSwim" class="view">
<div class="swim-scroll" id="swimWrap"></div>
</div>
<div id="viewLadder" class="view">
<div style="overflow:auto;max-height:520px"><table class="ladder-table"><thead><tr>
<th>#</th><th>阶段</th><th>Module</th><th>Time(ns)</th><th>Cycle</th><th>Δprev(ns)</th><th>Action</th><th>Detail</th>
</tr></thead><tbody id="ladderBody"></tbody></table></div>
</div>
</div>
</section>
</main>
<script>
const TRACE_DATA = __TRACE_JSON__;
const stages = TRACE_DATA.stages || [];
const events = TRACE_DATA.events || [];
const pipelineStages = stages.filter(s => s.order >= 0).sort((a,b) => a.order - b.order);
const stageLabel = {}, stageOrder = {}, stageModule = {};
stages.forEach(s => { stageLabel[s.id]=s.label||s.id; stageOrder[s.id]=s.order; stageModule[s.id]=s.module; });
const modColor = {MQM:'pill-MQM',QMU:'pill-QMU',BPS:'pill-BPS',PPS:'pill-PPS'};
const TICK_STAGES = new Set(['timing_slot','bps_token_tick','pps_token_tick','bps_auth_tick','pps_grant_tick']);
const MOD_LIST = ['MQM','QMU','BPS','PPS'];
const modEnabled = {MQM:true, QMU:true, BPS:true, PPS:true};
let selectedSeq = 0, selectedFlow = 0;

function syncModToggleUi(){
  MOD_LIST.forEach(m=>{
    const btn = document.querySelector('.mod-toggle[data-mod="'+m+'"]');
    if(btn) btn.classList.toggle('on', !!modEnabled[m]);
  });
  const allOn = MOD_LIST.every(m=>modEnabled[m]);
  const allOff = MOD_LIST.every(m=>!modEnabled[m]);
  const allBtn = document.getElementById('modToggleAll');
  if(allBtn){
    allBtn.classList.toggle('on', allOn);
    allBtn.textContent = allOff ? 'NONE' : (allOn ? 'ALL' : 'MIX');
  }
}

function initModPingPong(){
  document.querySelectorAll('.mod-toggle[data-mod]').forEach(btn=>{
    btn.onclick=()=>{
      const m = btn.dataset.mod;
      modEnabled[m] = !modEnabled[m];
      if(!MOD_LIST.some(x=>modEnabled[x])) modEnabled[m] = true;
      syncModToggleUi();
      refresh();
    };
  });
  document.getElementById('modToggleAll').onclick=()=>{
    const turnOn = !MOD_LIST.every(m=>modEnabled[m]);
    MOD_LIST.forEach(m=>{ modEnabled[m]=turnOn; });
    syncModToggleUi();
    refresh();
  };
  syncModToggleUi();
}

document.getElementById('summary').textContent =
  '事件 '+events.length+' · 业务流 '+(TRACE_DATA.meta&&TRACE_DATA.meta.flow_count||0)+
  ' · 时间单位 ns（SystemC sc_time_stamp / SC_NS）· 时钟 1ns/沿 · 默认隐藏 slot/token 周期噪声';

(function fillFlowSelect(){
  const sel = document.getElementById('flowFilter');
  const flows = {};
  events.forEach(e => { if(e.flow_id>0) flows[e.flow_id]=e; });
  Object.keys(flows).sort((a,b)=>+a-+b).forEach(fid => {
    const e = flows[fid];
    const opt = document.createElement('option');
    opt.value = fid;
    opt.textContent = 'Flow '+fid+' · qid='+e.qid+' leaf='+e.leaf_id+(e.ctrlq?' CMDQ':'');
    sel.appendChild(opt);
  });
})();

function isNoise(e){
  if(!document.getElementById('hideTicks').checked) return false;
  if(TICK_STAGES.has(e.stage)) return true;
  if(e.action==='tick' && e.flow_id===0 && e.qid===0) return true;
  return false;
}

function filteredEvents(){
  const fid = parseInt(document.getElementById('flowFilter').value,10)||0;
  const kw = (document.getElementById('kwFilter').value||'').trim().toLowerCase();
  return events.filter(e=>{
    if(fid>0 && e.flow_id!==fid) return false;
    if(!modEnabled[e.module]) return false;
    if(isNoise(e)) return false;
    if(kw){
      const hay = (e.stage+' '+e.action+' '+(e.detail||'')+' '+e.module).toLowerCase();
      if(hay.indexOf(kw)<0) return false;
    }
    return true;
  });
}

const flowMetaById = {};
events.forEach(e=>{
  if(e.flow_id<=0) return;
  if(!flowMetaById[e.flow_id]) flowMetaById[e.flow_id]=e;
});

function flowTotalCounts(){
  const counts = {};
  events.forEach(e=>{
    if(e.flow_id>0 && !isNoise(e)) counts[e.flow_id]=(counts[e.flow_id]||0)+1;
  });
  return counts;
}

function flowDepthLabel(n){
  if(n>=22) return {cls:'depth-14', tip:'完整闭环：含四级授权下发、credit 返回、调度与 VPE 出队'};
  if(n>=13) return {cls:'depth-9', tip:'CRS 授权链：含 BPS/PPS 四级授权请求/合流'};
  if(n>=4) return {cls:'depth-4', tip:'门铃入口：尚未或未能进入 CRS 授权链'};
  return {cls:'', tip:'部分 trace 事件'};
}

const FLOW_PICK_HELP =
  '快速选流：F数字 = Flow ID（一条 Host 门铃业务）。括号内 = 有效 trace 条数。'+
  '常见：4=仅入口，13+=含四级授权(L1~L4)，22+=含授权下发与完整出队。';

function attachTip(el, text){
  const tip = document.createElement('span');
  tip.className = 'tip-pop';
  tip.textContent = text;
  el.appendChild(tip);
}

function fmtDt(dt){ return dt===0?'—':(dt>0?'+':'')+dt; }

function showDetail(e){
  if(!e){ document.getElementById('detailBar').textContent='选择一行事件查看完整字段'; return; }
  document.getElementById('detailBar').innerHTML =
    '<b>#'+e.seq+'</b> @ '+e.time_ns+' ns (cycle '+e.cycle+') · '+e.module+' · '+(stageLabel[e.stage]||e.stage)+
    ' · '+e.action+' · flow='+e.flow_id+' · func='+e.func_id+' qid='+e.qid+' leaf='+e.leaf_id+
    ' vf='+e.vf_id+' vm='+e.vm_id+' vmg='+e.vmg_id+(e.ctrlq?' ctrlq':'')+
    (e.detail?' · '+e.detail:'')+(e.extra0?' · extra0='+e.extra0:'')+(e.extra1?' · extra1='+e.extra1:'');
}

function renderLog(evList){
  const tbody = document.getElementById('logBody');
  tbody.innerHTML = '';
  let prevT = evList.length ? evList[0].time_ns : 0;
  const show = evList.slice(0, 3000);
  show.forEach((e,i)=>{
    const dt = i===0 ? 0 : (e.time_ns - prevT);
    if(i>0) prevT = e.time_ns;
    const tr = document.createElement('tr');
    tr.dataset.seq = e.seq;
    tr.dataset.flow = e.flow_id;
    if(selectedSeq===e.seq) tr.classList.add('sel');
    else if(selectedFlow>0 && e.flow_id===selectedFlow && e.flow_id>0) tr.classList.add('sel');
    else if(selectedFlow>0 && e.flow_id!==selectedFlow && e.flow_id>0) tr.classList.add('dim');
    tr.innerHTML =
      '<td class="col-seq">'+e.seq+'</td>'+
      '<td class="col-cycle">'+e.time_ns+'</td>'+
      '<td class="col-cycle">'+e.cycle+'</td>'+
      '<td class="col-dt">'+fmtDt(dt)+'</td>'+
      '<td class="col-mod mod-'+e.module+'">'+e.module+'</td>'+
      '<td class="col-stage" title="'+e.stage+'">'+(stageLabel[e.stage]||e.stage)+'</td>'+
      '<td class="col-action">'+e.action+'</td>'+
      '<td class="col-flow">'+(e.flow_id||'—')+'</td>'+
      '<td class="col-qid">'+e.qid+'</td>'+
      '<td class="col-leaf">'+e.leaf_id+'</td>'+
      '<td class="col-detail" title="'+(e.detail||'')+'">'+(e.detail||'')+'</td>';
    tr.onclick = ()=>{ selectedSeq=e.seq; selectedFlow=e.flow_id||0; showDetail(e); renderLog(evList); renderFlowPick(); if(document.getElementById('viewSwim').classList.contains('active')) renderSwim(evList); };
    tbody.appendChild(tr);
  });
  if(evList.length>3000){
    const tr=document.createElement('tr');
    tr.innerHTML='<td colspan="11" style="color:var(--muted);padding:10px">… 仅显示前 3000 / '+evList.length+' 条，请用 Flow 或关键字缩小范围</td>';
    tbody.appendChild(tr);
  }
}

function renderFlowPick(){
  const box = document.getElementById('flowPick');
  box.innerHTML = '';
  const label = document.createElement('span');
  label.className = 'flow-pick-label has-tip';
  label.textContent = '快速选流:';
  attachTip(label, FLOW_PICK_HELP);
  box.appendChild(label);
  const counts = flowTotalCounts();
  Object.keys(counts).sort((a,b)=>+a-+b).slice(0,40).forEach(fid=>{
    const n = counts[fid];
    const dep = flowDepthLabel(n);
    const meta = flowMetaById[fid];
    const chip=document.createElement('span');
    chip.className='flow-chip '+dep.cls+(selectedFlow==+fid?' active':'');
    chip.textContent='F'+fid+' ('+n+')';
    const qid = meta ? meta.qid : '?';
    const leaf = meta ? meta.leaf_id : '?';
    let tip = 'Flow '+fid+' · '+n+' 条 trace · '+dep.tip;
    if(meta) tip += ' · qid='+qid+' leaf='+leaf+(meta.ctrlq?' CMDQ':'');
    tip += ' · 点击只显示该业务';
    attachTip(chip, tip);
    chip.onclick=()=>{
      selectedFlow=+fid; selectedSeq=0;
      document.getElementById('flowFilter').value=fid;
      refresh();
    };
    box.appendChild(chip);
  });
  if(!Object.keys(counts).length){
    const empty = document.createElement('span');
    empty.style.cssText='color:var(--muted);font-size:11px';
    empty.textContent='无业务流';
    box.appendChild(empty);
  }
}

function renderSwim(evList){
  const wrap = document.getElementById('swimWrap');
  wrap.innerHTML = '';
  if(!evList.length){ wrap.textContent='无事件'; return; }
  const fid = parseInt(document.getElementById('flowFilter').value,10)||0;
  const t0 = evList[0].time_ns;
  const t1 = evList[evList.length-1].time_ns;
  const span = Math.max(t1 - t0, 1);
  const trackW = Math.max(800, Math.min(2400, span * 0.8));

  const grid = document.createElement('div');
  grid.className = 'swim-grid';
  grid.style.width = (240 + trackW) + 'px';

  const axisRow = document.createElement('div');
  axisRow.className = 'swim-axis-row';
  axisRow.style.width = trackW + 'px';
  const tickN = 8;
  for(let i=0;i<=tickN;i++){
    const t = t0 + Math.round(span * i / tickN);
    const tick = document.createElement('div');
    tick.className = 'swim-axis-tick';
    tick.style.left = ((t - t0) / span * 100) + '%';
    tick.textContent = t + ' ns';
    axisRow.appendChild(tick);
  }
  grid.appendChild(document.createElement('div'));
  grid.appendChild(axisRow);

  const byStage = {};
  evList.forEach(e=>{ (byStage[e.stage]=byStage[e.stage]||[]).push(e); });

  const singleFlow = fid > 0;

  pipelineStages.forEach(st=>{
    const lbl = document.createElement('div');
    lbl.className = 'swim-label';
    lbl.innerHTML = '<b>'+st.order+'. '+st.label+'</b><small>'+st.module+' · '+st.id+'</small>';
    grid.appendChild(lbl);

    const track = document.createElement('div');
    track.className = 'swim-track';
    track.style.width = trackW + 'px';
    const list = (byStage[st.id]||[]).sort((a,b)=>a.time_ns-b.time_ns);

    if(!singleFlow && list.length > 12){
      const cnt = document.createElement('div');
      cnt.className = 'stage-count';
      cnt.textContent = list.length + ' 事件（选 Flow 查看明细）';
      track.appendChild(cnt);
    } else {
      list.forEach((e,idx)=>{
        const x = ((e.time_ns - t0) / span) * 100;
        const pill = document.createElement('div');
        pill.className = 'pill ' + (modColor[e.module]||'');
        pill.style.left = x + '%';
        pill.textContent = singleFlow
          ? ('@'+e.time_ns+'ns '+e.action)
          : ('#'+e.seq+' F'+(e.flow_id||0));
        pill.title = '#'+e.seq+' @'+e.time_ns+'ns cycle='+e.cycle+' flow='+e.flow_id+' qid='+e.qid+' '+e.action+' '+(e.detail||'');
        pill.onclick = ()=>{ selectedSeq=e.seq; selectedFlow=e.flow_id||0; showDetail(e); renderLog(evList); };
        track.appendChild(pill);
      });
    }
    grid.appendChild(track);
  });
  wrap.appendChild(grid);
  document.getElementById('viewHint').textContent = singleFlow
    ? '单流泳道 · 固定流水线顺序 · 左→右为时间轴'
    : '汇总泳道 · 每阶段显示事件数，请选择 Flow 查看清晰路径';
}

function renderLadder(evList){
  const tbody = document.getElementById('ladderBody');
  tbody.innerHTML = '';
  const fid = parseInt(document.getElementById('flowFilter').value,10)||selectedFlow;
  if(!fid){
    tbody.innerHTML='<tr><td colspan="8" style="padding:14px;color:var(--muted)">请在工具栏或快速选流中指定 Flow ID，查看该业务在流水线各阶段的到达时间</td></tr>';
    return;
  }
  const flowEv = evList.filter(e=>e.flow_id===fid).sort((a,b)=>a.time_ns-b.time_ns);
  if(!flowEv.length){
    tbody.innerHTML='<tr><td colspan="8" style="padding:14px;color:var(--muted)">当前过滤下无 Flow '+fid+' 事件</td></tr>';
    return;
  }
  const firstByStage = {};
  flowEv.forEach(e=>{ if(!firstByStage[e.stage]) firstByStage[e.stage]=e; });
  let prevT = null;
  pipelineStages.forEach(st=>{
    const e = firstByStage[st.id];
    const tr = document.createElement('tr');
    if(e) tr.classList.add('hit');
    else tr.classList.add('miss');
    const dt = (e && prevT!==null) ? (e.time_ns - prevT) : null;
    if(e) prevT = e.time_ns;
    tr.innerHTML =
      '<td class="ladder-order">'+st.order+'</td>'+
      '<td>'+st.label+'</td>'+
      '<td class="mod-'+st.module+'">'+st.module+'</td>'+
      '<td style="font-family:var(--mono)">'+(e?e.time_ns:'—')+'</td>'+
      '<td style="font-family:var(--mono);color:var(--muted)">'+(e?e.cycle:'—')+'</td>'+
      '<td class="ladder-dt">'+(dt!==null?fmtDt(dt):'—')+'</td>'+
      '<td>'+(e?e.action:'—')+'</td>'+
      '<td style="color:var(--muted)">'+(e?(e.detail||''):'未到达')+'</td>';
    if(e) tr.onclick=()=>{ selectedSeq=e.seq; showDetail(e); };
    tbody.appendChild(tr);
  });
  const total = flowEv.length ? (flowEv[flowEv.length-1].time_ns - flowEv[0].time_ns) : 0;
  const sum = document.createElement('tr');
  sum.innerHTML='<td colspan="8" style="padding:10px;color:#3fb950">Flow '+fid+' 首末事件跨度: '+total+' ns · 共 '+flowEv.length+' 条有效事件</td>';
  tbody.appendChild(sum);
}

function refresh(){
  const ev = filteredEvents();
  renderLog(ev);
  renderFlowPick();
  renderSwim(ev);
  renderLadder(ev);
}

document.querySelectorAll('.tab').forEach(btn=>{
  btn.onclick=()=>{
    document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));
    document.querySelectorAll('.view').forEach(v=>v.classList.remove('active'));
    btn.classList.add('active');
    document.getElementById('view'+btn.dataset.view.charAt(0).toUpperCase()+btn.dataset.view.slice(1)).classList.add('active');
    const hints={log:'按 seq 顺序 · 点击行高亮同 Flow',swim:'固定流水线泳道 · 选 Flow 后显示连线',ladder:'单流各阶段首达时间与 Δt'};
    document.getElementById('viewHint').textContent=hints[btn.dataset.view]||'';
  };
});
document.getElementById('btnApply').onclick=refresh;
document.getElementById('btnReset').onclick=()=>{
  document.getElementById('flowFilter').value='0';
  document.getElementById('kwFilter').value='';
  document.getElementById('hideTicks').checked=true;
  MOD_LIST.forEach(m=>{ modEnabled[m]=true; });
  syncModToggleUi();
  selectedSeq=0; selectedFlow=0;
  refresh();
};
document.getElementById('flowFilter').onchange=()=>{ selectedFlow=parseInt(document.getElementById('flowFilter').value,10)||0; refresh(); };
document.getElementById('hideTicks').onchange=refresh; /* 影响 isNoise → 快速选流计数同步刷新 */
initModPingPong();
refresh();
</script>
</body>
</html>)HTML";

bool ensure_parent_dir(const std::string &path) {
  const std::size_t pos = path.find_last_of("/\\");
  if (pos == std::string::npos) {
    return true;
  }
  const std::string dir = path.substr(0, pos);
  if (dir.empty()) {
    return true;
  }
#ifdef _WIN32
  return _mkdir(dir.c_str()) == 0 || errno == EEXIST;
#else
  char cmd[512];
  std::snprintf(cmd, sizeof(cmd), "mkdir -p \"%s\"", dir.c_str());
  return std::system(cmd) == 0;
#endif
}

} // namespace

void export_on_process_exit() {
  if (!g_enabled || g_events.empty()) {
    return;
  }
  const char *out = std::getenv("MQM_TRACE_OUT");
  if (out == nullptr || out[0] == '\0') {
    out = "trace_out/mqm_pipeline_trace.html";
  }
  (void)export_html(out);
}

void init() {
  if (g_inited) {
    return;
  }
  g_inited = true;
  const char *env = std::getenv("MQM_TRACE");
  g_enabled = !(env != nullptr && env[0] == '0');
  g_events.reserve(4096);
  if (g_enabled) {
    std::fprintf(stderr,
                 "[mqm_trace] enabled by default -> trace_out/mqm_pipeline_trace.html "
                 "(MQM_TRACE=0 to disable, MQM_TRACE_OUT to override path)\n");
    if (!g_export_registered) {
      g_export_registered = true;
      std::atexit(export_on_process_exit);
    }
  }
}

static void ensure_init() {
  if (!g_inited) {
    init();
  }
}

bool enabled() {
  ensure_init();
  return g_enabled;
}

void shutdown() {
  g_flow_map.clear();
  g_qd_once_keys.clear();
  g_auth_pipeline_keys.clear();
}

uint32_t register_flow(uint32_t func_id, uint32_t qid, bool ctrlq) {
  ensure_init();
  const uint32_t id = g_next_flow++;
  g_flow_map[flow_key(func_id, qid, ctrlq)] = id;
  return id;
}

uint32_t lookup_flow(uint32_t func_id, uint32_t qid, bool ctrlq) {
  ensure_init();
  const auto it = g_flow_map.find(flow_key(func_id, qid, ctrlq));
  if (it == g_flow_map.end()) {
    return 0;
  }
  return it->second;
}

void event_raw(const char *module, const char *stage, const char *action,
               uint32_t flow_id, uint32_t func_id, uint32_t qid,
               uint32_t leaf_id, uint32_t vf_id, uint32_t vm_id,
               uint32_t vmg_id, bool ctrlq, int32_t extra0, int32_t extra1,
               const char *detail) {
  ensure_init();
  if (!g_enabled || g_events.size() >= kMaxEvents) {
    return;
  }
  TraceEvent e;
  e.seq = ++g_seq;
  e.time_ns = now_ns();
  e.cycle = now_cycle();
  e.module = module ? module : "";
  e.stage = stage ? stage : "";
  e.action = action ? action : "";
  e.flow_id = flow_id;
  e.func_id = func_id;
  e.qid = qid;
  e.leaf_id = leaf_id;
  e.vf_id = vf_id;
  e.vm_id = vm_id;
  e.vmg_id = vmg_id;
  e.ctrlq = ctrlq;
  e.extra0 = extra0;
  e.extra1 = extra1;
  if (detail != nullptr) {
    e.detail = detail;
  }
  g_events.push_back(std::move(e));
}

void event_qd(const char *module, const char *stage, const char *action,
              uint32_t flow_id, const QueueData &qd, int32_t extra0,
              int32_t extra1, const char *detail) {
  uint32_t fid = flow_id;
  if (fid == 0) {
    fid = lookup_flow(static_cast<uint32_t>(qd.func_id.to_uint()),
                      static_cast<uint32_t>(qd.qid.to_uint()), qd.ctrlq);
  }
  event_raw(module, stage, action, fid,
            static_cast<uint32_t>(qd.func_id.to_uint()),
            static_cast<uint32_t>(qd.qid.to_uint()),
            static_cast<uint32_t>(qd.leaf_id.to_uint()),
            static_cast<uint32_t>(qd.vf_id.to_uint()),
            static_cast<uint32_t>(qd.vm_id.to_uint()),
            static_cast<uint32_t>(qd.vmg_id.to_uint()), qd.ctrlq, extra0,
            extra1, detail);
}

void event_qd_once(const char *module, const char *stage, const char *action,
                   uint32_t flow_id, const QueueData &qd, int32_t extra0,
                   int32_t extra1, const char *detail) {
  uint32_t fid = flow_id;
  if (fid == 0) {
    fid = lookup_flow(static_cast<uint32_t>(qd.func_id.to_uint()),
                      static_cast<uint32_t>(qd.qid.to_uint()), qd.ctrlq);
  }
  if (fid == 0) {
    event_qd(module, stage, action, flow_id, qd, extra0, extra1, detail);
    return;
  }
  uint64_t key = static_cast<uint64_t>(fid) << 32;
  if (stage != nullptr) {
    for (const char *p = stage; *p != '\0'; ++p) {
      key = key * 31u + static_cast<unsigned char>(*p);
    }
  }
  if (action != nullptr) {
    for (const char *p = action; *p != '\0'; ++p) {
      key = key * 31u + static_cast<unsigned char>(*p);
    }
  }
  if (!g_qd_once_keys.insert(key).second) {
    return;
  }
  event_qd(module, stage, action, fid, qd, extra0, extra1, detail);
}

namespace {

struct AuthLevelSpec {
  const char *stage;
  const char *action;
  const char *detail_suffix;
};

void push_auth_level_event(const char *module, const AuthLevelSpec &spec,
                           uint32_t fid, const QueueData &qd,
                           uint64_t time_ns, int32_t extra0,
                           const char *detail) {
  if (!g_enabled || g_events.size() >= kMaxEvents) {
    return;
  }
  TraceEvent e;
  e.seq = ++g_seq;
  e.time_ns = time_ns;
  e.cycle = time_ns;
  e.module = module ? module : "";
  e.stage = spec.stage ? spec.stage : "";
  e.action = spec.action ? spec.action : "";
  e.flow_id = fid;
  e.func_id = static_cast<uint32_t>(qd.func_id.to_uint());
  e.qid = static_cast<uint32_t>(qd.qid.to_uint());
  e.leaf_id = static_cast<uint32_t>(qd.leaf_id.to_uint());
  e.vf_id = static_cast<uint32_t>(qd.vf_id.to_uint());
  e.vm_id = static_cast<uint32_t>(qd.vm_id.to_uint());
  e.vmg_id = static_cast<uint32_t>(qd.vmg_id.to_uint());
  e.ctrlq = qd.ctrlq;
  e.extra0 = extra0;
  e.extra1 = 0;
  if (detail != nullptr) {
    e.detail = detail;
  } else if (spec.detail_suffix != nullptr) {
    e.detail = spec.detail_suffix;
  }
  g_events.push_back(std::move(e));
}

} // namespace

void event_qd_auth_pipeline(const char *module, const QueueData &qd, int32_t dir,
                            const char *detail_prefix) {
  uint32_t fid = lookup_flow(static_cast<uint32_t>(qd.func_id.to_uint()),
                             static_cast<uint32_t>(qd.qid.to_uint()), qd.ctrlq);
  if (fid == 0) {
    return;
  }
  uint64_t pipe_key = (static_cast<uint64_t>(fid) << 33) |
                      (static_cast<uint64_t>(dir > 0 ? 1u : 2u) << 32);
  if (module != nullptr) {
    for (const char *p = module; *p != '\0'; ++p) {
      pipe_key = pipe_key * 31u + static_cast<unsigned char>(*p);
    }
  }
  if (!g_auth_pipeline_keys.insert(pipe_key).second) {
    return;
  }

  const char *prefix = (detail_prefix != nullptr) ? detail_prefix : "";
  const bool is_bps = (module != nullptr && std::strcmp(module, "BPS") == 0);
  const AuthLevelSpec kBpsUp[4] = {
      {STG_BPS_AUTH_L1_LEAF, "auth_enq", "L1 Leaf wfq_in"},
      {STG_BPS_AUTH_L2_VF, "auth_enq", "L2 VF wfq_in"},
      {STG_BPS_AUTH_L3_VM, "auth_enq", "L3 VM wfq_in"},
      {STG_BPS_AUTH_L4_VMG, "auth_enq", "L4 VMG wfq_in"},
  };
  const AuthLevelSpec kBpsDown[5] = {
      {STG_BPS_AUTH_L4_VMG, "auth_prop", "L4 VMG→VM wfq_out"},
      {STG_BPS_AUTH_L3_VM, "auth_prop", "L3 VM→VF wfq_out"},
      {STG_BPS_AUTH_L2_VF, "auth_prop", "L2 VF→Leaf wfq_out"},
      {STG_BPS_AUTH_L1_LEAF, "auth_prop", "L1 Leaf wfq_ready"},
      {STG_BPS_AUTH_GRANT, "grant_out", "L1 Leaf credit_status→QMU"},
  };
  const AuthLevelSpec kPpsUp[4] = {
      {STG_PPS_AUTH_L1_LEAF, "auth_enq", "L1 Leaf wfq_in"},
      {STG_PPS_AUTH_L2_VF, "auth_enq", "L2 VF wfq_in"},
      {STG_PPS_AUTH_L3_VM, "auth_enq", "L3 VM wfq_in"},
      {STG_PPS_AUTH_L3_VM, "auth_enq_top", "L4 VM 顶 (PPS 三级顶)"},
  };
  const AuthLevelSpec kPpsDown[4] = {
      {STG_PPS_AUTH_L3_VM, "auth_prop", "L3 VM→VF wfq_out"},
      {STG_PPS_AUTH_L2_VF, "auth_prop", "L2 VF→Leaf wfq_out"},
      {STG_PPS_AUTH_L1_LEAF, "auth_prop", "L1 Leaf wfq_ready"},
      {STG_PPS_AUTH_GRANT, "grant_out", "L1 Leaf credit_status→QMU"},
  };
  const AuthLevelSpec *levels = is_bps ? kBpsUp : kPpsUp;
  int level_count = 4;
  if (dir < 0) {
    levels = is_bps ? kBpsDown : kPpsDown;
    level_count = is_bps ? 5 : 4;
  }
  const uint64_t base = now_ns();
  for (int i = 0; i < level_count; ++i) {
    const uint64_t t = base + static_cast<uint64_t>(i);
    char detail_buf[128];
    std::snprintf(detail_buf, sizeof(detail_buf), "%s%s", prefix,
                  levels[i].detail_suffix);
    const int32_t x0 =
        (dir < 0 && is_bps && i == level_count - 1)
            ? static_cast<int32_t>(qd.bps_grant_bytes.to_uint())
            : 0;
    push_auth_level_event(module, levels[i], fid, qd, t, x0, detail_buf);
  }
}

bool export_json(const char *path) {
  if (path == nullptr || path[0] == '\0') {
    return false;
  }
  ensure_parent_dir(path);
  std::ofstream ofs(path, std::ios::out | std::ios::trunc);
  if (!ofs) {
    return false;
  }
  write_json(ofs);
  return true;
}

bool export_html(const char *path) {
  if (path == nullptr || path[0] == '\0') {
    return false;
  }
  ensure_parent_dir(path);
  std::ostringstream json;
  write_json(json);
  const std::string json_str = json.str();

  std::string html(kHtmlViewer);
  const std::string placeholder = "__TRACE_JSON__";
  const std::size_t pos = html.find(placeholder);
  if (pos == std::string::npos) {
    return false;
  }
  html.replace(pos, placeholder.size(), json_str);

  std::ofstream ofs(path, std::ios::out | std::ios::trunc);
  if (!ofs) {
    return false;
  }
  ofs << html;
  std::fprintf(stderr, "[mqm_trace] exported %zu events -> %s\n",
               g_events.size(), path);
  return true;
}

} // namespace mqm_trace
