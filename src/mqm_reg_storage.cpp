/*
 * mqm_reg_storage.cpp — 全局寄存器镜像（仿真）
 * ---------------------------------------------------------------------------
 * 本翻译单元仅导出 `mqm_block_regs_t mqm_reg` 一份实例，供 QMU / BPS / PPS /
 * MQM 顶层的 TLM 与 SC_METHOD 共享读写。真实芯片中对应为 CSR 与间接 RAM
 * 的内存映射；仿真中不做并发保护，单线程 SystemC 调度下由敏感表顺序更新。
 *
 * 调试提示：
 *   - 在 GDB 中对 `mqm_reg` 设观察点可跟踪门铃、整形、CRS 阈值等配置流。
 *   - 与 `mqm_regs.h` 中 offsetof 宏对照，可快速定位 APB 写仿真中的字段。
 * ---------------------------------------------------------------------------
 */
#include "../inc/mqm_regs.h"

/* 全局寄存器块：与 inc/mqm_regs.h 中 mqm_block_regs_t 布局一致。 */
mqm_block_regs_t mqm_reg;
