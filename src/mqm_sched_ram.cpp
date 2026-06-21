/*
 * ============================================================================
 * mqm_sched_ram.cpp — 调度 RAM 后端与 mqm_sched_ram_dispatch 分派实现
 * ============================================================================
 * 全局数组保存 CE/权重/树/PPS 专用表；mqm_sched_ram_init_defaults 在 MQM 构造
 * 阶段填充可预期初值。resolve_* 系列供 C++ 整形模块按索引快速查 rate/max_depth。
 * ============================================================================
 */
#include "../inc/mqm_sched_ram.h"
#include "../inc/mqm_regs.h"
#include "../inc/wqm.h"

#include <algorithm>
#include <cstring>

/* pps_unpack_cfg50_u — 从 50bit PPS 配置字解包使能位、CIR(22bit) 与 CBS(27bit)。
 * 参数：w50 — 50bit 打包配置；en — 出参使能；c22 — 出参 CIR；c27 — 出参 CBS。
 */
static inline void pps_unpack_cfg50_u(uint64_t w50, bool *en, uint32_t *c22,
                                      uint32_t *c27) {
  w50 &= (1ull << 50) - 1ull;
  *en = ((w50 >> 49) & 1ull) != 0;
  *c22 = static_cast<uint32_t>((w50 >> 27) & 0x3fffffu);
  *c27 = static_cast<uint32_t>(w50 & 0x7ffffffu);
}

namespace {
/** VM/VF 权重 RAM 字深：间接地址低 8bit（word_idx_vm_vf），32bit 字内 4×8bit lane → 1024 项。 */
constexpr uint32_t kVmVfWords = 256u;
/** Leaf 打包表字深：间接地址低 11bit（word_idx_leaf_pack）；权重/chan/vf_tree 均为 4 lane/字。 */
constexpr uint32_t kLeafWords = 2048u;
/** VM/VF 级表深度：CE RAM、PPS VF/VM 配置、vf_global_qid 等间接索引低 10bit（addr_ce_vm_vf）。 */
constexpr uint32_t kCeVmVfDepth = 1024u;
/** PPS leaf CIR/CBS 表深度（mqm_sched_ram.h：规格 10bit 地址）；leaf≥1024 不走此表。 */
constexpr uint32_t kPpsLeafCfgEntries = 1024u;
/** resolve_one：CE 字 burst24=0 时 max_depth = rate × 本系数（见 resolve_one 实现）。 */
constexpr uint32_t kCeDefaultBurstMultiplier = 25u;
/** pps_unpack_cfg50_u 解出的 cir22 字段：out_rate = cir22 × 本常量（mqm_sched_ram.h 注释：100pps/单位）。 */
constexpr uint32_t kPpsCirPacketsPerRegUnit = 100u;

/*
 * 调度 RAM 全局后端（mqm_sched_ram_dispatch / QMU_legacy_access 读写）
 * ----------------------------------------------------------------
 * packed_addr：bit31=R/W，bit30:20=ram_id（MQM_SCHED_RAM_*），bit10:0=字/项索引。
 * 48bit CE 字（unpack_ce_word）：[23:0]=burst，[43:24]=rate(20bit)，[44]=shap_en。
 * 50bit PPS 字（pps_unpack_cfg50_u）：[26:0]=cbs，[48:27]=cir，[49]=shap_en。
 */

/* --- WFQ 权重 RAM（32bit/字，4×8bit lane；默认 0x01010101 见 init_defaults）--- */
uint32_t g_vm_weight_c[kVmVfWords];   /* RAM ID=13；wi_vm=packed_addr[7:0] */
uint32_t g_vm_weight_e[kVmVfWords];   /* RAM ID=14 */
uint16_t g_vm_vmg_tree[MAX_VMS];      /* RAM ID=15；wi=packed_addr[9:0]，项=VMG ID，0=未挂载 */

uint32_t g_vf_weight_c[kVmVfWords];   /* RAM ID=33；wi_vm=packed_addr[7:0] */
uint32_t g_vf_weight_e[kVmVfWords];   /* RAM ID=34 */
uint16_t g_vf_vm_tree[MAX_VFS];       /* RAM ID=35；wi=packed_addr[9:0]，项=VM ID，0=未挂载 */

uint32_t g_leaf_weight_c[kLeafWords];   /* RAM ID=62；wi_lf=packed_addr[10:0]，lane=leaf[1:0] */
uint32_t g_leaf_weight_e[kLeafWords]; /* RAM ID=63 */

/* --- Leaf 挂接与通道 --- */
uint64_t g_leaf_vf_tree[kLeafWords];  /* RAM ID=64；48bit/字，lane=leaf[1:0] 各 12bit VF（tree_leaf_vf_from_ram） */
uint16_t g_leaf_chan_id[kLeafWords];  /* RAM ID=65；16bit/字，4×4bit chan；复位 0xffff（nibble 0xF=未配置） */

/* --- QMU 辅助映射 --- */
uint64_t g_vf_global_qid[kCeVmVfDepth]; /* RAM ID=17；36bit：base[17:0]+size[35:18]（read_vf_global_qid_map） */
uint32_t g_vf_flr_en[32];               /* RAM ID=19；组号=func[9:5]，位号=func[4:0]（vf_flr_enabled） */

/* --- PPS 专用整形 RAM --- */
uint64_t g_pps_vf_cfg[kCeVmVfDepth];        /* RAM ID=70；写时 g_pps_ram_write_gen++ */
uint64_t g_pps_vm_cfg[kCeVmVfDepth];        /* RAM ID=72；写时 g_pps_ram_write_gen++ */
uint64_t g_pps_leaf_cfg[kPpsLeafCfgEntries]; /* RAM ID=73；索引 packed_addr[9:0]；写时 g_pps_ram_write_gen++ */
int64_t g_pps_vf_token[kCeVmVfDepth];       /* RAM ID=71 间接只读；仿真内 pps_vf_token_apply_delta 更新 */
uint32_t g_pps_ram_write_gen = 0;           /* PPS 配置 RAM 写次数；detect_pps_cfg_change 参与哈希 */

/* --- BPS 字节整形 CE RAM（rw48 读写；resolve_one / resolve_* 读 rate、max_depth）--- */
uint64_t g_vf_cir_cbs[kCeVmVfDepth]; /* RAM ID=0；索引 addr_ce_vm_vf=packed_addr[9:0] */
uint64_t g_vf_eir_ebs[kCeVmVfDepth]; /* RAM ID=2 */
uint64_t g_vm_cir_cbs[kCeVmVfDepth]; /* RAM ID=4 */
uint64_t g_vm_eir_ebs[kCeVmVfDepth]; /* RAM ID=6 */
uint64_t g_vmg_cir_cbs[MAX_VMGS];    /* RAM ID=8；索引 addr_ce_vmg=packed_addr[1:0]（MAX_VMGS=4） */
uint64_t g_leaf_cir_cbs[MAX_LEAFS];  /* RAM ID=10；索引 addr_ce_leaf=packed_addr[12:0] */
uint64_t g_leaf_eir_ebs[MAX_LEAFS];  /* RAM ID=12 */

/** QMU 间接端口 legacy 线性窗口字节数（mqm_sched_ram.h：16KB，与 CRDT/SHAP/PPS 调度表分离）。 */
constexpr uint32_t kQMULegacyBytes = 16384u;
uint8_t g_QMU_legacy_ram[kQMULegacyBytes]; /* mqm_sched_ram_QMU_legacy_access；byte_off=((ram_id<<11)|word_off)*4 映射 */

/* ram_id_from_packed — 从间接 packed_addr 提取 RAM 表 ID（bit30:20）。
 * 参数：packed_addr — APB 间接地址包。
 */
inline uint32_t ram_id_from_packed(uint32_t packed_addr) {
  return (packed_addr >> 20) & 0x7ffu;
}

/* word_idx_vf_vm — VF→VM 树表项索引（packed_addr 低 10bit，对应 MAX_VFS）。 */
inline uint32_t word_idx_vf_vm(uint32_t packed_addr) {
  return packed_addr & 0x3ffu;
}

/* word_idx_vm_vmg — VM→VMG 树表项索引（packed_addr 低 10bit，对应 MAX_VMS）。 */
inline uint32_t word_idx_vm_vmg(uint32_t packed_addr) {
  return packed_addr & 0x3ffu;
}

/* word_idx_vm_vf — VM/VF 权重/tree 类表的字索引（packed_addr 低 8bit）。 */
inline uint32_t word_idx_vm_vf(uint32_t packed_addr) {
  return packed_addr & 0xffu;
}

/* word_idx_leaf_pack — Leaf 类表的字索引（packed_addr 低 11bit）。
 * 参数：packed_addr — 间接地址包。
 */
inline uint32_t word_idx_leaf_pack(uint32_t packed_addr) {
  return packed_addr & 0x7ffu;
}

/* addr_ce_vm_vf — CE VM/VF 表项索引（packed_addr 低 10bit）。
 * 参数：packed_addr — 间接地址包。
 */
inline uint32_t addr_ce_vm_vf(uint32_t packed_addr) {
  return packed_addr & 0x3ffu;
}

/* addr_ce_leaf — CE Leaf 表项索引（packed_addr 低 13bit）。
 * 参数：packed_addr — 间接地址包。
 */
inline uint32_t addr_ce_leaf(uint32_t packed_addr) {
  return packed_addr & 0x1fffu;
}

/* addr_ce_vmg — CE VMG 表项索引（packed_addr 低 2bit）。
 * 参数：packed_addr — 间接地址包。
 */
inline uint32_t addr_ce_vmg(uint32_t packed_addr) {
  return packed_addr & 0x3u;
}

/* unpack_lane_u8 — 从 32bit 打包字取指定 lane 的 8bit 权重字节。
 * 参数：word — 32bit 字；lane — lane 索引（0..3）。
 */
inline uint8_t unpack_lane_u8(uint32_t word, unsigned lane) {
  return static_cast<uint8_t>((word >> (static_cast<unsigned>(lane & 3u) * 8u)) &
                              0xffu);
}

/* unpack_ce_word — 解包 48bit CE 字为 rate(20)、burst(24) 与使能位。
 * 参数：w48 — 48bit CE 配置；rate20/burst24/en — 出参。
 */
inline void unpack_ce_word(uint64_t w48, uint32_t *rate20, uint32_t *burst24,
                           bool *en) {
  *burst24 = static_cast<uint32_t>(w48 & 0xffffffu);
  *rate20 = static_cast<uint32_t>((w48 >> 24) & 0xfffffu);
  *en = ((w48 >> 44) & 1u) != 0;
}

/* credit_init_units — 读取 credit_init_value 寄存器，缺省回退为 1。
 * 无参数。
 */
inline uint32_t credit_init_units(void) {
  const uint32_t ci = mqm_reg.credit_init_value;
  return ci ? ci : 1u;
}

/* resolve_one — 从 CE RAM 字或 legacy_rate 解析整形 rate 与 max_depth（桶深）。
 * 参数：word48 — CE RAM 48bit 字；legacy_rate — 回退速率；out_rate/out_max_depth — 出参。
 */
inline void resolve_one(uint64_t word48, uint32_t legacy_rate,
                        uint32_t *out_rate, uint32_t *out_max_depth) {
  uint32_t r20 = 0, bs24 = 0;
  bool en = false;
  unpack_ce_word(word48 & 0xffffffffffffULL, &r20, &bs24, &en);
  if (en && r20 > 0u) {
    *out_rate = r20;
    if (bs24 > 0u) {
      const uint64_t md =
          static_cast<uint64_t>(bs24) *
          static_cast<uint64_t>(credit_init_units());
      *out_max_depth =
          static_cast<uint32_t>(std::min(md, static_cast<uint64_t>(0xffffffffu)));
    } else {
      *out_max_depth = r20 * kCeDefaultBurstMultiplier;
    }
    return;
  }
  *out_rate = legacy_rate;
  *out_max_depth =
      legacy_rate > 0u ? legacy_rate * kCeDefaultBurstMultiplier : 0u;
}

/* rw48 — 对 48bit CE RAM 数组执行读或写（经 d0/d1 低 48bit 传输）。
 * 参数：arr — CE 数组；idx — 索引；max_idx — 索引上限；is_read — 读为 true；
 *       d0/d1 — 入出数据低 32 / 高 16 位。
 */
inline void rw48(uint64_t *arr, uint32_t idx, uint32_t max_idx, bool is_read,
                 uint32_t *d0, uint32_t *d1) {
  const uint32_t i = std::min(idx, max_idx);
  if (is_read) {
    const uint64_t v = arr[i] & 0xffffffffffffULL;
    *d0 = static_cast<uint32_t>(v & 0xffffffffu);
    *d1 = static_cast<uint32_t>((v >> 32) & 0xffffu);
  } else {
    uint64_t v = (static_cast<uint64_t>(*d0)) |
                 ((static_cast<uint64_t>(*d1 & 0xffffu)) << 32);
    arr[i] = v & 0xffffffffffffULL;
  }
}
} // namespace

/* mqm_sched_ram_init_defaults — 初始化全部调度 RAM 全局数组为默认可预期初值。
 * 无参数；MQM 构造阶段调用。
 */
void mqm_sched_ram_init_defaults(void) {
  for (uint32_t i = 0; i < kCeVmVfDepth; ++i) {
    g_vf_cir_cbs[i] = 0;
    g_vf_eir_ebs[i] = 0;
    g_vm_cir_cbs[i] = 0;
    g_vm_eir_ebs[i] = 0;
  }
  for (uint32_t i = 0; i < MAX_VMGS; ++i)
    g_vmg_cir_cbs[i] = 0;
  for (uint32_t i = 0; i < MAX_LEAFS; ++i) {
    g_leaf_cir_cbs[i] = 0;
    g_leaf_eir_ebs[i] = 0;
  }

  for (uint32_t i = 0; i < MAX_VMS; ++i)
    g_vm_vmg_tree[i] = 0u;
  for (uint32_t i = 0; i < MAX_VFS; ++i)
    g_vf_vm_tree[i] = 0u;
  for (uint32_t i = 0; i < kVmVfWords; ++i) {
    g_vm_weight_c[i] = 0x01010101u;
    g_vm_weight_e[i] = 0x01010101u;
    g_vf_weight_c[i] = 0x01010101u;
    g_vf_weight_e[i] = 0x01010101u;
  }
  for (uint32_t i = 0; i < kLeafWords; ++i) {
    g_leaf_weight_c[i] = 0x01010101u;
    g_leaf_weight_e[i] = 0x01010101u;
    g_leaf_vf_tree[i] = 0u;
    g_leaf_chan_id[i] = 0xffffu;
  }
  for (uint32_t i = 0; i < kCeVmVfDepth; ++i)
    g_vf_global_qid[i] = 0u;
  for (uint32_t i = 0; i < 32u; ++i)
    g_vf_flr_en[i] = 0u;
  for (uint32_t i = 0; i < kCeVmVfDepth; ++i) {
    g_pps_vf_cfg[i] = 0;
    g_pps_vm_cfg[i] = 0;
    g_pps_vf_token[i] = 0;
  }
  for (uint32_t i = 0; i < kPpsLeafCfgEntries; ++i)
    g_pps_leaf_cfg[i] = 0;
  g_pps_ram_write_gen = 0;
  std::fill_n(g_QMU_legacy_ram, kQMULegacyBytes, static_cast<uint8_t>(0));
}

/* mqm_sched_ram_dispatch — 间接访问主分派：按 ram_id 读写 CE/权重/树/PPS 等表。
 * 参数：packed_addr — 间接地址包；is_read — 读为 true；d0/d1 — 入出数据。
 * 返回：命中已知表为 true。
 */
bool mqm_sched_ram_dispatch(uint32_t packed_addr, bool is_read, uint32_t *d0,
                            uint32_t *d1) {
  if (d0 == nullptr || d1 == nullptr)
    return false;
  const uint32_t rid = ram_id_from_packed(packed_addr);
  const uint32_t wi_vm = word_idx_vm_vf(packed_addr);
  const uint32_t wi_lf = word_idx_leaf_pack(packed_addr);

  switch (rid) {
  case MQM_SCHED_RAM_VF_CIR_CBS:
    rw48(g_vf_cir_cbs, addr_ce_vm_vf(packed_addr), kCeVmVfDepth - 1u, is_read,
         d0, d1);
    return true;
  case MQM_SCHED_RAM_VF_EIR_EBS:
    rw48(g_vf_eir_ebs, addr_ce_vm_vf(packed_addr), kCeVmVfDepth - 1u, is_read,
         d0, d1);
    return true;
  case MQM_SCHED_RAM_VM_CIR_CBS:
    rw48(g_vm_cir_cbs, addr_ce_vm_vf(packed_addr), kCeVmVfDepth - 1u, is_read,
         d0, d1);
    return true;
  case MQM_SCHED_RAM_VM_EIR_EBS:
    rw48(g_vm_eir_ebs, addr_ce_vm_vf(packed_addr), kCeVmVfDepth - 1u, is_read,
         d0, d1);
    return true;
  case MQM_SCHED_RAM_VMG_CIR_CBS:
    rw48(g_vmg_cir_cbs, addr_ce_vmg(packed_addr), MAX_VMGS - 1u, is_read, d0,
         d1);
    return true;
  case MQM_SCHED_RAM_LEAF_CIR_CBS:
    rw48(g_leaf_cir_cbs, addr_ce_leaf(packed_addr), MAX_LEAFS - 1u, is_read, d0,
         d1);
    return true;
  case MQM_SCHED_RAM_LEAF_EIR_EBS:
    rw48(g_leaf_eir_ebs, addr_ce_leaf(packed_addr), MAX_LEAFS - 1u, is_read, d0,
         d1);
    return true;

  case MQM_SCHED_RAM_VM_WEIGHT_C:
    if (is_read)
      *d0 = g_vm_weight_c[wi_vm];
    else
      g_vm_weight_c[wi_vm] = *d0;
    return true;
  case MQM_SCHED_RAM_VM_WEIGHT_E:
    if (is_read)
      *d0 = g_vm_weight_e[wi_vm];
    else
      g_vm_weight_e[wi_vm] = *d0;
    return true;
  case MQM_SCHED_RAM_VM_VMG_TREE: {
    const uint32_t wi_vmg = word_idx_vm_vmg(packed_addr);
    if (is_read) {
      *d0 = static_cast<uint32_t>(g_vm_vmg_tree[wi_vmg % MAX_VMS]);
      *d1 = 0u;
    } else
      g_vm_vmg_tree[wi_vmg % MAX_VMS] =
          static_cast<uint16_t>(*d0 & 0xffffu);
    return true;
  }
  case MQM_SCHED_RAM_VF_WEIGHT_C:
    if (is_read)
      *d0 = g_vf_weight_c[wi_vm];
    else
      g_vf_weight_c[wi_vm] = *d0;
    return true;
  case MQM_SCHED_RAM_VF_WEIGHT_E:
    if (is_read)
      *d0 = g_vf_weight_e[wi_vm];
    else
      g_vf_weight_e[wi_vm] = *d0;
    return true;
  case MQM_SCHED_RAM_VF_VM_TREE: {
    const uint32_t wi_vf = word_idx_vf_vm(packed_addr);
    if (is_read) {
      *d0 = static_cast<uint32_t>(g_vf_vm_tree[wi_vf % MAX_VFS]);
      *d1 = 0u;
    } else
      g_vf_vm_tree[wi_vf % MAX_VFS] =
          static_cast<uint16_t>(*d0 & 0xffffu);
    return true;
  }
  case MQM_SCHED_RAM_LEAF_WEIGHT_C:
    if (is_read)
      *d0 = g_leaf_weight_c[wi_lf];
    else
      g_leaf_weight_c[wi_lf] = *d0;
    return true;
  case MQM_SCHED_RAM_LEAF_WEIGHT_E:
    if (is_read)
      *d0 = g_leaf_weight_e[wi_lf];
    else
      g_leaf_weight_e[wi_lf] = *d0;
    return true;
  case MQM_SCHED_RAM_LEAF_VF_TREE:
    if (is_read) {
      const uint64_t v = g_leaf_vf_tree[wi_lf] & 0xffffffffffffULL;
      *d0 = static_cast<uint32_t>(v & 0xffffffffu);
      *d1 = static_cast<uint32_t>((v >> 32) & 0xffffu);
    } else {
      uint64_t v = (static_cast<uint64_t>(*d0)) |
                   ((static_cast<uint64_t>(*d1 & 0xffffu)) << 32);
      g_leaf_vf_tree[wi_lf] = v & 0xffffffffffffULL;
    }
    return true;
  case MQM_SCHED_RAM_LEAF_CHAN_ID:
    if (is_read) {
      *d0 = static_cast<uint32_t>(g_leaf_chan_id[wi_lf]);
      *d1 = 0u;
    } else {
      g_leaf_chan_id[wi_lf] = static_cast<uint16_t>(*d0 & 0xffffu);
    }
    return true;
  case MQM_SCHED_RAM_VF_GLOBAL_QID_MAP: {
    const uint32_t vi = packed_addr & 0x3ffu;
    if (is_read) {
      const uint64_t v = g_vf_global_qid[vi] & 0xfffffffffULL;
      *d0 = static_cast<uint32_t>(v & 0xffffffffu);
      *d1 = static_cast<uint32_t>((v >> 32) & 0xfu);
    } else {
      uint64_t v = (static_cast<uint64_t>(*d0)) |
                   ((static_cast<uint64_t>(*d1 & 0xfu)) << 32);
      v &= 0xfffffffffULL;
      g_vf_global_qid[vi] = v;
    }
    return true;
  }
  case MQM_SCHED_RAM_VF_FLR_EN: {
    const uint32_t gi = packed_addr & 0x1fu;
    if (is_read) {
      *d0 = g_vf_flr_en[gi];
      *d1 = 0u;
    } else {
      g_vf_flr_en[gi] = *d0;
    }
    return true;
  }
  case MQM_SCHED_RAM_PPS_VF_CIR_CBS: {
    const uint32_t vi = packed_addr & 0x3ffu;
    if (is_read) {
      const uint64_t w = g_pps_vf_cfg[vi] & ((1ull << 50) - 1ull);
      *d0 = static_cast<uint32_t>(w & 0xffffffffu);
      *d1 = static_cast<uint32_t>((w >> 32) & 0x3ffffu);
    } else {
      uint64_t w = (static_cast<uint64_t>(*d0)) |
                   ((static_cast<uint64_t>(*d1 & 0x3ffffu)) << 32);
      w &= (1ull << 50) - 1ull;
      g_pps_vf_cfg[vi] = w;
      g_pps_ram_write_gen++;
    }
    return true;
  }
  case MQM_SCHED_RAM_PPS_VF_TOKEN_C: {
    const uint32_t vi = packed_addr & 0x3ffu;
    if (is_read) {
      const int64_t s = g_pps_vf_token[vi];
      const bool neg = s < 0;
      uint64_t mag =
          neg ? static_cast<uint64_t>(-s) : static_cast<uint64_t>(s);
      if (mag > ((1ull << 50) - 1ull))
        mag = (1ull << 50) - 1ull;
      const uint64_t raw = mag | (neg ? (1ull << 50) : 0ull);
      *d0 = static_cast<uint32_t>(raw & 0xffffffffu);
      *d1 = static_cast<uint32_t>((raw >> 32) & 0x7fffffu);
    }
    return true;
  }
  case MQM_SCHED_RAM_PPS_VM_CIR_CBS: {
    const uint32_t vi = packed_addr & 0x3ffu;
    if (is_read) {
      const uint64_t w = g_pps_vm_cfg[vi] & ((1ull << 50) - 1ull);
      *d0 = static_cast<uint32_t>(w & 0xffffffffu);
      *d1 = static_cast<uint32_t>((w >> 32) & 0x3ffffu);
    } else {
      uint64_t w = (static_cast<uint64_t>(*d0)) |
                   ((static_cast<uint64_t>(*d1 & 0x3ffffu)) << 32);
      w &= (1ull << 50) - 1ull;
      g_pps_vm_cfg[vi] = w;
      g_pps_ram_write_gen++;
    }
    return true;
  }
  case MQM_SCHED_RAM_PPS_LEAF_CIR_CBS: {
    const uint32_t li = packed_addr & 0x3ffu;
    if (is_read) {
      const uint64_t w = g_pps_leaf_cfg[li] & ((1ull << 50) - 1ull);
      *d0 = static_cast<uint32_t>(w & 0xffffffffu);
      *d1 = static_cast<uint32_t>((w >> 32) & 0x3ffffu);
    } else {
      uint64_t w = (static_cast<uint64_t>(*d0)) |
                   ((static_cast<uint64_t>(*d1 & 0x3ffffu)) << 32);
      w &= (1ull << 50) - 1ull;
      g_pps_leaf_cfg[li] = w;
      g_pps_ram_write_gen++;
    }
    return true;
  }
  default:
    return false;
  }
}

/* mqm_sched_ram_QMU_legacy_access — QMU legacy 16KB 线性 RAM 间接读写。
 * 参数：packed_addr — 间接地址包；is_read — 读为 true；d0/d1 — 入出 32bit 数据。
 * 返回：始终 true（地址经模运算映射）。
 */
bool mqm_sched_ram_QMU_legacy_access(uint32_t packed_addr, bool is_read,
                                     uint32_t *d0, uint32_t *d1) {
  if (d0 == nullptr || d1 == nullptr)
    return false;
  const std::size_t ram_id = static_cast<std::size_t>((packed_addr >> 20) & 0x7ffu);
  const std::size_t word_off = static_cast<std::size_t>(packed_addr & 0x7ffu);
  const std::size_t byte_off = ((ram_id << 11) | word_off) * sizeof(uint32_t);
  const std::size_t idx = byte_off % (static_cast<std::size_t>(kQMULegacyBytes) -
                                      sizeof(uint32_t));
  if (is_read) {
    uint32_t v = 0u;
    std::memcpy(&v, &g_QMU_legacy_ram[idx], sizeof(v));
    *d0 = v;
    *d1 = 0u;
  } else {
    const uint32_t v = *d0;
    std::memcpy(&g_QMU_legacy_ram[idx], &v, sizeof(v));
    *d1 = 0u;
  }
  return true;
}

/* mqm_sched_ram_read_vf_vm_tree_raw — 读 VF→VM 树 RAM 原始 16bit 条目。
 * 参数：vf_idx — VF 索引（低 10bit 有效）。
 */
uint16_t mqm_sched_ram_read_vf_vm_tree_raw(uint32_t vf_idx) {
  return g_vf_vm_tree[vf_idx & 0x3ffu];
}

/* mqm_sched_ram_read_leaf_vf_tree_raw — 读 Leaf→VF 树 RAM 原始 48bit 字。
 * 参数：word_idx — 字索引（低 11bit 有效）。
 */
uint64_t mqm_sched_ram_read_leaf_vf_tree_raw(uint32_t word_idx) {
  return g_leaf_vf_tree[word_idx & 0x7ffu] & 0xffffffffffffULL;
}

/* mqm_sched_ram_read_vm_vmg_tree_raw — 读 VM→VMG 树 RAM 原始 16bit 条目。
 * 参数：word_idx — VM 索引（低 10bit 有效）。
 */
uint16_t mqm_sched_ram_read_vm_vmg_tree_raw(uint32_t word_idx) {
  return g_vm_vmg_tree[word_idx & 0x3ffu];
}

/* mqm_sched_ram_leaf_chan_nibble — 读 leaf 对应 4bit 通道号（从 leaf_chan_id 表）。
 * 参数：leaf_id — leaf 索引。
 */
uint32_t mqm_sched_ram_leaf_chan_nibble(uint32_t leaf_id) {
  const uint32_t w = (leaf_id >> 2) & 0x7ffu;
  const unsigned lane = static_cast<unsigned>(leaf_id & 3u);
  const uint16_t row = g_leaf_chan_id[w];
  return (static_cast<uint32_t>(row) >> (lane * 4)) & 0xfu;
}

/* mqm_sched_ram_read_vf_global_qid_map — 读 VF 全局 QID 映射（base18 + size18）。
 * 参数：vf_idx — VF 索引；global_base18/global_size18 — 出参。
 */
void mqm_sched_ram_read_vf_global_qid_map(uint32_t vf_idx,
                                          uint32_t *global_base18,
                                          uint32_t *global_size18) {
  if (global_base18 == nullptr || global_size18 == nullptr)
    return;
  const uint64_t v = g_vf_global_qid[vf_idx % kCeVmVfDepth] & 0xfffffffffULL;
  *global_base18 = static_cast<uint32_t>(v & 0x3ffffu);
  *global_size18 = static_cast<uint32_t>((v >> 18) & 0x3ffffu);
}

/* mqm_sched_ram_vf_flr_enabled — 查询 VF 是否处于 FLR（功能级复位）丢弃期。
 * 参数：func_id — VF/func 号。
 * 返回：FLR 使能为 true。
 */
bool mqm_sched_ram_vf_flr_enabled(uint32_t func_id) {
  const uint32_t vf = func_id % MAX_VFS;
  const uint32_t grp = (vf >> 5) & 0x1fu;
  const uint32_t bit = vf & 0x1fu;
  return ((g_vf_flr_en[grp] >> bit) & 1u) != 0u;
}

/* mqm_sched_ram_resolve_pps_vf_c — 解析 PPS VF CIR 速率与桶深（优先 PPS 专用表，否则 BPS CE）。
 * 参数：vf_idx — VF 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_pps_vf_c(uint32_t vf_idx, uint32_t legacy_rate_cfg,
                                    uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  bool en = false;
  uint32_t cir22 = 0, cbs27 = 0;
  pps_unpack_cfg50_u(g_pps_vf_cfg[vf_idx & 0x3ffu], &en, &cir22, &cbs27);
  if (!en || cir22 == 0u) {
    mqm_sched_ram_resolve_vf_c(vf_idx, legacy_rate_cfg, out_rate, out_max_depth);
    return;
  }
  *out_rate = cir22 * kPpsCirPacketsPerRegUnit;
  if (cbs27 > 0u)
    *out_max_depth = std::min<uint32_t>(cbs27, 0xffffffffu);
  else if (*out_rate > 0u) {
    const uint64_t md = static_cast<uint64_t>(*out_rate) *
                        static_cast<uint64_t>(kCeDefaultBurstMultiplier);
    *out_max_depth =
        static_cast<uint32_t>(
            std::min(md, static_cast<uint64_t>(0xffffffffu)));
  } else
    *out_max_depth = 0u;
}

/* mqm_sched_ram_resolve_pps_vm_c — 解析 PPS VM CIR 速率与桶深。
 * 参数：vm_idx — VM 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_pps_vm_c(uint32_t vm_idx, uint32_t legacy_rate_cfg,
                                    uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  bool en = false;
  uint32_t cir22 = 0, cbs27 = 0;
  pps_unpack_cfg50_u(g_pps_vm_cfg[vm_idx & 0x3ffu], &en, &cir22, &cbs27);
  if (!en || cir22 == 0u) {
    mqm_sched_ram_resolve_vm_c(vm_idx, legacy_rate_cfg, out_rate, out_max_depth);
    return;
  }
  *out_rate = cir22 * kPpsCirPacketsPerRegUnit;
  if (cbs27 > 0u)
    *out_max_depth = std::min<uint32_t>(cbs27, 0xffffffffu);
  else if (*out_rate > 0u) {
    const uint64_t md = static_cast<uint64_t>(*out_rate) *
                        static_cast<uint64_t>(kCeDefaultBurstMultiplier);
    *out_max_depth =
        static_cast<uint32_t>(
            std::min(md, static_cast<uint64_t>(0xffffffffu)));
  } else
    *out_max_depth = 0u;
}

/* mqm_sched_ram_resolve_pps_leaf_c — 解析 PPS Leaf CIR 速率与桶深（1024 项专用表）。
 * 参数：leaf_idx — leaf 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_pps_leaf_c(uint32_t leaf_idx,
                                      uint32_t legacy_rate_cfg,
                                      uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  if (leaf_idx >= 1024u) {
    mqm_sched_ram_resolve_leaf_c(leaf_idx, legacy_rate_cfg, out_rate,
                                 out_max_depth);
    return;
  }
  bool en = false;
  uint32_t cir22 = 0, cbs27 = 0;
  pps_unpack_cfg50_u(g_pps_leaf_cfg[leaf_idx], &en, &cir22, &cbs27);
  if (!en || cir22 == 0u) {
    mqm_sched_ram_resolve_leaf_c(leaf_idx, legacy_rate_cfg, out_rate,
                                 out_max_depth);
    return;
  }
  *out_rate = cir22 * kPpsCirPacketsPerRegUnit;
  if (cbs27 > 0u)
    *out_max_depth = std::min<uint32_t>(cbs27, 0xffffffffu);
  else if (*out_rate > 0u) {
    const uint64_t md = static_cast<uint64_t>(*out_rate) *
                        static_cast<uint64_t>(kCeDefaultBurstMultiplier);
    *out_max_depth =
        static_cast<uint32_t>(
            std::min(md, static_cast<uint64_t>(0xffffffffu)));
  } else
    *out_max_depth = 0u;
}

/* mqm_sched_ram_pps_vf_token_apply_delta — 对 PPS VF token 镜像计数加减 delta。
 * 参数：vf_idx — VF 索引；delta — 有符号增量（可正可负）。
 */
void mqm_sched_ram_pps_vf_token_apply_delta(uint32_t vf_idx, int32_t delta) {
  g_pps_vf_token[vf_idx & 0x3ffu] += static_cast<int64_t>(delta);
}

/* mqm_sched_ram_pps_tokens_reset — 清零全部 PPS VF token 镜像数组。
 * 无参数。
 */
void mqm_sched_ram_pps_tokens_reset(void) {
  for (uint32_t i = 0; i < MAX_VFS; ++i)
    g_pps_vf_token[i] = 0;
}

/* mqm_sched_ram_pps_cfg_generation — 返回 PPS 专用 RAM 写计数（供 detect_pps_cfg_change 指纹）。
 * 无参数。
 */
uint32_t mqm_sched_ram_pps_cfg_generation(void) {
  return g_pps_ram_write_gen;
}

/* mqm_sched_ram_vm_weight_c_lane — 读 VM CIR 权重字节（WFQ grant 扩展用）。
 * 参数：vm_idx — VM 索引。
 */
uint8_t mqm_sched_ram_vm_weight_c_lane(uint32_t vm_idx) {
  return unpack_lane_u8(g_vm_weight_c[(vm_idx >> 2) & 0xffu],
                        static_cast<unsigned>(vm_idx & 3u));
}

/* mqm_sched_ram_vm_weight_e_lane — 读 VM EIR 权重字节。
 * 参数：vm_idx — VM 索引。
 */
uint8_t mqm_sched_ram_vm_weight_e_lane(uint32_t vm_idx) {
  return unpack_lane_u8(g_vm_weight_e[(vm_idx >> 2) & 0xffu],
                        static_cast<unsigned>(vm_idx & 3u));
}

/* mqm_sched_ram_vf_weight_c_lane — 读 VF CIR 权重字节。
 * 参数：vf_idx — VF 索引。
 */
uint8_t mqm_sched_ram_vf_weight_c_lane(uint32_t vf_idx) {
  return unpack_lane_u8(g_vf_weight_c[(vf_idx >> 2) & 0xffu],
                        static_cast<unsigned>(vf_idx & 3u));
}

/* mqm_sched_ram_vf_weight_e_lane — 读 VF EIR 权重字节。
 * 参数：vf_idx — VF 索引。
 */
uint8_t mqm_sched_ram_vf_weight_e_lane(uint32_t vf_idx) {
  return unpack_lane_u8(g_vf_weight_e[(vf_idx >> 2) & 0xffu],
                        static_cast<unsigned>(vf_idx & 3u));
}

/* mqm_sched_ram_leaf_weight_c_lane — 读 Leaf CIR 权重字节。
 * 参数：leaf_idx — leaf 索引。
 */
uint8_t mqm_sched_ram_leaf_weight_c_lane(uint32_t leaf_idx) {
  const uint32_t w = (leaf_idx >> 2) & 0x7ffu;
  return unpack_lane_u8(g_leaf_weight_c[w],
                        static_cast<unsigned>(leaf_idx & 3u));
}

/* mqm_sched_ram_leaf_weight_e_lane — 读 Leaf EIR 权重字节。
 * 参数：leaf_idx — leaf 索引。
 */
uint8_t mqm_sched_ram_leaf_weight_e_lane(uint32_t leaf_idx) {
  const uint32_t w = (leaf_idx >> 2) & 0x7ffu;
  return unpack_lane_u8(g_leaf_weight_e[w],
                        static_cast<unsigned>(leaf_idx & 3u));
}

/* mqm_sched_ram_weight_byte_to_grant — 将 8bit 权重字节换算为 WFQ 额外 grant 额度。
 * 参数：w — 权重字节（0 按 1 处理）。
 */
uint16_t mqm_sched_ram_weight_byte_to_grant(uint8_t w) {
  const uint32_t u = w ? static_cast<uint32_t>(w) : 1u;
  return static_cast<uint16_t>(std::min<uint32_t>(u * 5u, 65535u));
}

/* mqm_sched_ram_resolve_vmg_c — 解析 VMG CIR 速率与 max_depth（BPS CE 路径）。
 * 参数：vmg_idx — VMG 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_vmg_c(uint32_t vmg_idx, uint32_t legacy_rate_cfg,
                                 uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  const uint32_t i = vmg_idx % MAX_VMGS;
  resolve_one(g_vmg_cir_cbs[i], legacy_rate_cfg, out_rate, out_max_depth);
}

/* mqm_sched_ram_resolve_vm_c — 解析 VM CIR 速率与 max_depth。
 * 参数：vm_idx — VM 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_vm_c(uint32_t vm_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  const uint32_t i = vm_idx % kCeVmVfDepth;
  resolve_one(g_vm_cir_cbs[i], legacy_rate_cfg, out_rate, out_max_depth);
}

/* mqm_sched_ram_resolve_vm_e — 解析 VM EIR 速率与 max_depth。
 * 参数：vm_idx — VM 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_vm_e(uint32_t vm_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  const uint32_t i = vm_idx % kCeVmVfDepth;
  resolve_one(g_vm_eir_ebs[i], legacy_rate_cfg, out_rate, out_max_depth);
}

/* mqm_sched_ram_resolve_vf_c — 解析 VF CIR 速率与 max_depth。
 * 参数：vf_idx — VF 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_vf_c(uint32_t vf_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  const uint32_t i = vf_idx % kCeVmVfDepth;
  resolve_one(g_vf_cir_cbs[i], legacy_rate_cfg, out_rate, out_max_depth);
}

/* mqm_sched_ram_resolve_vf_e — 解析 VF EIR 速率与 max_depth。
 * 参数：vf_idx — VF 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_vf_e(uint32_t vf_idx, uint32_t legacy_rate_cfg,
                                uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  const uint32_t i = vf_idx % kCeVmVfDepth;
  resolve_one(g_vf_eir_ebs[i], legacy_rate_cfg, out_rate, out_max_depth);
}

/* mqm_sched_ram_resolve_leaf_c — 解析 Leaf CIR 速率与 max_depth。
 * 参数：leaf_idx — leaf 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_leaf_c(uint32_t leaf_idx, uint32_t legacy_rate_cfg,
                                  uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  const uint32_t i = leaf_idx % MAX_LEAFS;
  resolve_one(g_leaf_cir_cbs[i], legacy_rate_cfg, out_rate, out_max_depth);
}

/* mqm_sched_ram_resolve_leaf_e — 解析 Leaf EIR 速率与 max_depth。
 * 参数：leaf_idx — leaf 索引；legacy_rate_cfg — 回退速率；out_rate/out_max_depth — 出参。
 */
void mqm_sched_ram_resolve_leaf_e(uint32_t leaf_idx, uint32_t legacy_rate_cfg,
                                  uint32_t *out_rate, uint32_t *out_max_depth) {
  if (out_rate == nullptr || out_max_depth == nullptr)
    return;
  const uint32_t i = leaf_idx % MAX_LEAFS;
  resolve_one(g_leaf_eir_ebs[i], legacy_rate_cfg, out_rate, out_max_depth);
}
