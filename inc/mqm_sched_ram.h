#ifndef MQM_SCHED_RAM_H
#define MQM_SCHED_RAM_H

/*
 * mqm_sched_ram.h — 调度/整形间接 RAM 的 C 接口（仿真用数组后端）
 * ---------------------------------------------------------------------------
 * ram_id 与 packed_addr 编码见各 mqm_sched_ram_* 注释；C++ 侧 BPS/PPS 通过
 * mqm_sched_ram_resolve_* 读取速率与桶深；间接写经 mqm_top::apb 分派后可能
 * 触发 QMU sync_from_sched_tree_ram() 刷新挂树。
 * ---------------------------------------------------------------------------
 */

// SH0 mqm_sched_ram_dispatch — packed_addr bit31 区分读/写。
// SH1 mqm_sched_ram_init_defaults — 上电填充权重默认值模式。
// SH2 mqm_sched_ram_resolve_* — BPS 侧 CE 速率解析。
// SH3 mqm_sched_ram_resolve_pps_* — PPS 50bit 配置解析。
// SH4 mqm_sched_ram_grant_weight_* — WFQ 权重 lane 读取。
// SH5 结束 mqm_sched_ram.h 行注释附录。

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 与规格「RAM ID」一致，用于 crdt/shap/pps 间接地址 packed_addr 的 bits [30:20]（兼容实现取 11bit：(>>20)&0x7ff） */

/** CIR/CBS、EIR/EBS 配置 RAM：48bit 字，[23:0]=burst，[43:24]=rate(20bit)，[44]=shap_en，[47:45]=rsv */
#define MQM_SCHED_RAM_VF_CIR_CBS 0u
#define MQM_SCHED_RAM_VF_EIR_EBS 2u
#define MQM_SCHED_RAM_VM_CIR_CBS 4u
#define MQM_SCHED_RAM_VM_EIR_EBS 6u
#define MQM_SCHED_RAM_VMG_CIR_CBS 8u
#define MQM_SCHED_RAM_LEAF_CIR_CBS 10u
#define MQM_SCHED_RAM_LEAF_EIR_EBS 12u

#define MQM_SCHED_RAM_VM_WEIGHT_C 13u
#define MQM_SCHED_RAM_VM_WEIGHT_E 14u
#define MQM_SCHED_RAM_VM_VMG_TREE 15u
#define MQM_SCHED_RAM_VF_WEIGHT_C 33u
#define MQM_SCHED_RAM_VF_WEIGHT_E 34u
#define MQM_SCHED_RAM_VF_VM_TREE 35u
#define MQM_SCHED_RAM_LEAF_WEIGHT_C 62u
#define MQM_SCHED_RAM_LEAF_WEIGHT_E 63u
#define MQM_SCHED_RAM_LEAF_VF_TREE 64u
/**
 * leaf_chan_id_ram：规格书 RAM ID 0（与本映射中 VF_CIR_CBS 冲突），统一间接端口使用 65。
 * 地址 leaf[11:2]，16bit 打包 4×4bit chan_id（leaf3..leaf0 对应 MSB..LSB）。
 */
#define MQM_SCHED_RAM_LEAF_CHAN_ID 65u
/** vf_global_qid_map_table：RAM ID 17，10bit VF 索引，36bit：global_base[17:0]+global_size[35:18] */
#define MQM_SCHED_RAM_VF_GLOBAL_QID_MAP 17u
/** vf_flr_en_vf_ram：RAM ID 19，5bit 组号 func[9:5]，32bit 掩码 func[4:0] 为位号 */
#define MQM_SCHED_RAM_VF_FLR_EN 19u

/**
 * PPS 专用 CIR/CBS（50bit：shap_en|cir22|cbs27，cir 单位为 100pps）。
 * 规格书 RAM ID 0/2/10 与本文件 BPS CE RAM 冲突，统一间接映射：VF→70，TOKEN_C→71，VM→72，LEAF→73。
 */
#define MQM_SCHED_RAM_PPS_VF_CIR_CBS 70u
#define MQM_SCHED_RAM_PPS_VF_TOKEN_C 71u
#define MQM_SCHED_RAM_PPS_VM_CIR_CBS 72u
/** Leaf 表项深度按规格 10bit 地址 = 1024；leaf≥1024 仅走 BPS leaf_ce RAM + legacy cfg */
#define MQM_SCHED_RAM_PPS_LEAF_CIR_CBS 73u

/** 复位后默认值：各 32bit 字 = 0x01010101（每字节权重 1） */
void mqm_sched_ram_init_defaults(void);

/**
 * 间接访问调度 RAM。
 * packed_addr: bit31 读/写；bits [30:20] ram_id；bits [10:0] 字偏移（VM/VF 权重/tree 低 8bit；Leaf 类低 11bit；VF global_qid 低 10bit；vf_flr_en 低 5bit 组号）。
 * is_read: true 则读出到 d0、d1；false 则从 d0、d1 写入。
 * 48bit tree：d0=bits[31:0]，d1 有效低 16bit=bits[47:32]。
 * 返回 true 表示已消费（规格 RAM）；false 表示该 packed_addr 非调度 RAM（CRDT/SHAP/PPS 端口不再回退 ram_contents）。
 */
bool mqm_sched_ram_dispatch(uint32_t packed_addr, bool is_read, uint32_t *d0,
                            uint32_t *d1);

/**
 * QMU/QMU 间接端口专用 legacy 线性窗口（16KB），与 CRDT/SHAP/PPS 调度表分离。
 */
bool mqm_sched_ram_QMU_legacy_access(uint32_t packed_addr, bool is_read,
                                     uint32_t *d0, uint32_t *d1);

/** Tree RAM 原始字（仅读），供 QMU 同步挂接关系 */
uint16_t mqm_sched_ram_read_vf_vm_tree_raw(uint32_t vf_idx);
uint64_t mqm_sched_ram_read_leaf_vf_tree_raw(uint32_t word_idx);
/** VM 索引低 10bit 有效（MAX_VMS=1024） */
uint16_t mqm_sched_ram_read_vm_vmg_tree_raw(uint32_t word_idx);

/** leaf_chan_id 表：取 leaf 对应 4bit 通道号（0..15） */
uint32_t mqm_sched_ram_leaf_chan_nibble(uint32_t leaf_id);

/** vf_global_qid 表项拆包（各 18bit，合法范围由规格约束） */
void mqm_sched_ram_read_vf_global_qid_map(uint32_t vf_idx,
                                          uint32_t *global_base18,
                                          uint32_t *global_size18);
/** VF 是否处于 FLR 使能（vf_flr_en 对应位为 1） */
bool mqm_sched_ram_vf_flr_enabled(uint32_t func_id);

/** 按 VM/VF/Leaf 全局索引取 C/E 桶 8bit 权重（WFQ RAM 打包字内解 lane） */
uint8_t mqm_sched_ram_vm_weight_c_lane(uint32_t vm_idx);
uint8_t mqm_sched_ram_vm_weight_e_lane(uint32_t vm_idx);
uint8_t mqm_sched_ram_vf_weight_c_lane(uint32_t vf_idx);
uint8_t mqm_sched_ram_vf_weight_e_lane(uint32_t vf_idx);
uint8_t mqm_sched_ram_leaf_weight_c_lane(uint32_t leaf_idx);
uint8_t mqm_sched_ram_leaf_weight_e_lane(uint32_t leaf_idx);

/** 将规格 8bit 权重映射到仿真 grant 预算用的 16bit 量纲（0 视为 1） */
uint16_t mqm_sched_ram_weight_byte_to_grant(uint8_t w);

/**
 * 将规格 RAM 与 legacy 模块内 *_rate_*_cfg 合成最终速率参数与桶顶。
 * 规则：若 RAM 中 shap_*_en=1 且 rate20>0，则采用 RAM 的 rate；桶深为 bs24 * mqm_reg.credit_init_value（若 bs24=0 则回退 rate*25）。
 * 否则完全回退 legacy_rate_cfg / legacy*25。
 */
void mqm_sched_ram_resolve_vmg_c(uint32_t vmg_idx, uint32_t legacy_rate_cfg,
                                 uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_vm_c(uint32_t vm_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_vm_e(uint32_t vm_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_vf_c(uint32_t vf_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_vf_e(uint32_t vf_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_leaf_c(uint32_t leaf_idx, uint32_t legacy_rate_cfg,
                                  uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_leaf_e(uint32_t leaf_idx, uint32_t legacy_rate_cfg,
                                  uint32_t *out_rate, uint32_t *out_max_depth);

/** PPS RAM 与 legacy/BPS CE resolve 链：若 pps_*_shap_en 且 cir≠0 则用 100pps 单位与 cbs 桶深 */
void mqm_sched_ram_resolve_pps_vf_c(uint32_t vf_idx, uint32_t legacy_rate_cfg,
                                    uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_pps_vm_c(uint32_t vm_idx, uint32_t legacy_rate_cfg,
                                    uint32_t *out_rate, uint32_t *out_max_depth);
void mqm_sched_ram_resolve_pps_leaf_c(uint32_t leaf_idx,
                                      uint32_t legacy_rate_cfg,
                                      uint32_t *out_rate, uint32_t *out_max_depth);

/** 仿真：pps_vf_token_c 镜像（授权加减令牌时调用）；复位时清零见 mqm_sched_ram_pps_tokens_reset */
void mqm_sched_ram_pps_vf_token_apply_delta(uint32_t vf_idx, int32_t delta);
void mqm_sched_ram_pps_tokens_reset(void);
/** PPS 配置 RAM 写次数世代，供 PPS 检测配置变更停顿 */
uint32_t mqm_sched_ram_pps_cfg_generation(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include <algorithm>

/** Grant 额外份额：取 C/E 权重换算后的较大者（双桶 WFQ 对齐） */
inline uint32_t mqm_sched_ram_grant_weight_vm(uint32_t vm_idx) {
  return (std::max)(mqm_sched_ram_weight_byte_to_grant(
                      mqm_sched_ram_vm_weight_c_lane(vm_idx)),
                    mqm_sched_ram_weight_byte_to_grant(
                      mqm_sched_ram_vm_weight_e_lane(vm_idx)));
}
inline uint32_t mqm_sched_ram_grant_weight_vf(uint32_t vf_idx) {
  return (std::max)(mqm_sched_ram_weight_byte_to_grant(
                      mqm_sched_ram_vf_weight_c_lane(vf_idx)),
                    mqm_sched_ram_weight_byte_to_grant(
                      mqm_sched_ram_vf_weight_e_lane(vf_idx)));
}
inline uint32_t mqm_sched_ram_grant_weight_leaf(uint32_t leaf_idx) {
  return (std::max)(mqm_sched_ram_weight_byte_to_grant(
                      mqm_sched_ram_leaf_weight_c_lane(leaf_idx)),
                    mqm_sched_ram_weight_byte_to_grant(
                      mqm_sched_ram_leaf_weight_e_lane(leaf_idx)));
}
#endif

#endif /* MQM_SCHED_RAM_H */
