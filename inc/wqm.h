#ifndef WQM_H
#define WQM_H

/*
 * wqm.h — 全局尺度常量：VM/VF/Leaf 数量上限、QID 空间划分、时序控制器周期。
 * 与寄存器 spec 不一致时以 mqm_regs.h 为准；此处供 C++ 仿真数组维度与地址运算。
 */

// WH0 MAX_VMGS=4 — 与授权产生器四端口 RR 对齐。
// WH1 MAX_VMS/VFS=1024 — 与 sched_ram 字地址宽度匹配。
// WH2 MAX_LEAFS=8192 — BPS/PPS leaf 扫描上界。
// WH3 QID_GLOBAL_* — local_to_global_qid 窗口常量。
// WH4 结束 wqm.h 行注释附录。

#include "systemc.h"
#include "tlm.h"

// System Clock Configuration
static const sc_time MQM_CLK_PERIOD = sc_time(1.0/1350.0, SC_NS); // 1350MHz clock period

// Queue Management Constants
static const unsigned int MAX_VMGS = 4;
static const unsigned int MAX_VMS = 1024;
static const unsigned int MAX_VFS = 1024;
static const unsigned int MAX_LEAFS = 8192;
static const unsigned int NUM_CHANNELS = 16;

// Global QID helpers — BNIC/Callback layout not defined in mqm_regs.h; RNIC
// window follows rnc_init_mode bit0 only (see mqm_regs.h).
static const unsigned int QID_MAX_LOCAL = 16384;
static const unsigned int QID_GLOBAL_BASE_BNIC = 256 * 1024;
static const unsigned int QID_GLOBAL_BASE_CALLBACK = 256 * 1024;
static const unsigned int QID_GLOBAL_RNIC_WINDOW_128K = 128 * 1024;
static const unsigned int QID_GLOBAL_RNIC_WINDOW_256K = 256 * 1024;

// Timing Controller Constants
static const unsigned int TC_CYCLE_LENGTH = 32;
static const unsigned int SCHEDULING_RATE = 4; // 4 cycles per scheduling

#endif /* WQM_H */