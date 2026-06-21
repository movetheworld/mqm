#ifndef MQM_SHAP_SIM_CONSTANTS_H
#define MQM_SHAP_SIM_CONSTANTS_H

/*
 * mqm_shap_sim_constants.h — BPS/PPS 共用仿真标定常数（namespace mqm_shap_sim）
 * ---------------------------------------------------------------------------
 * 主频、配置停顿周期、CRS 与速率量纲换算、WFQ 权重分片、PPS 扫描名义间隔等
 * 均集中于此，避免 cpp 中散落魔数；变更标定时只需回归 test_mqm 与波形对比。
 * ---------------------------------------------------------------------------
 */
#include <cstdint>

namespace mqm_shap_sim {

/** 文档 PERF-001：MQM 仿真主频 MHz；用于按速率折算每授权周期的 token 增量。 */
constexpr uint32_t kMqmClockMhz = 1350u;

/**
 * 整形相关寄存器动态改写后的暂停周期数：授权产生器短暂停轮，避免配置爬移期中语义错乱。
 * BPS/PPS 两侧 detect_*_cfg_change 共用同一保守值。
 */
constexpr uint32_t kShapCfgChangePauseCycles = 16u;

/**
 * CRS：token 计数与 cfg rate 比较时的尺度（同一量纲下按 /10 对齐，历史仿真约定）。
 */
constexpr uint32_t kCrsRateVsTokenScaleDivisor = 10u;

/** 入队扫描每处理一条输入后，尝试 RR 合流输出的最大次数（防止内部 FIFO 饿死）。 */
constexpr int kMergeDrainAttemptsPerScan = 8;

/** WFQ：权重每累计 kGrantWeightChunkSize 换算为 1 单位「额外 grant」 */
constexpr uint32_t kGrantWeightChunkSize = 1024u;
/** WFQ：额外 grant 封顶（与权重 RAM 量纲配合）。 */
constexpr uint32_t kGrantWeightExtraCap = 3u;

/** BPS slot_4：VM/VF 层整形因子寄存器为 0 时的缺省分子（与既有仿真标定一致）。 */
constexpr uint32_t kBpsShapFactorNominalVmVf = 0xcccu;
/** BPS slot_4：Leaf 层整形因子寄存器为 0 时的缺省分子。 */
constexpr uint32_t kBpsShapFactorNominalLeaf = 0x547au;

/** PPS：VM/VF 路径 slot 换算因子缺省分子（寄存器为 0 时回退）。 */
constexpr uint32_t kPpsShapFactorNominalVmVf = 0x60fu;
/** PPS：Leaf 路径 slot 换算因子缺省分子（寄存器为 0 时回退）。 */
constexpr uint32_t kPpsShapFactorNominalLeaf = 0x2a08u;

/** pps_shap_sys 相位缩放缺省除数（寄存器相位字段为 0 时使用）。 */
constexpr uint32_t kPpsScanPhaseDefaultDenom = 0x13u;

/** 文档 PERF-004：各层名义扫描间隔（纳秒），经相位寄存器比例缩放。 */
constexpr uint32_t kPpsNominalVmgScanNs = 40u;
constexpr uint32_t kPpsNominalVmVfScanNs = 5000u;
constexpr uint32_t kPpsNominalLeafScanNs = 33000u;

/** 缩放后扫描间隔下限，避免除法结果过小导致抖动。 */
constexpr uint32_t kPpsVmgScanIntervalMinNs = 2u;
constexpr uint32_t kPpsVmVfScanIntervalMinNs = 4u;
constexpr uint32_t kPpsLeafScanIntervalMinNs = 8u;

/** pps_token_add 配置为 0 时采用的默认包令牌增量。 */
constexpr uint32_t kPpsTokenAddRegisterDefault = 2u;

} // namespace mqm_shap_sim

#endif
