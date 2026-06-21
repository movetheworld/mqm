/*
 * ============================================================================
 * mqm_regs.h — MQM 寄存器块单一 volatile struct + 字节偏移宏
 * ============================================================================
 * - 与 RTL/APB 视图一致：MQM_*_OFS 使用 offsetof(mqm_block_regs_t, field)。
 * - 维护时若增删字段，请同步更新末尾间接命令/统计类宏及 test 中的 golden。
 * - 位域中文注释对齐规格书「C/E 桶」等术语；仿真逻辑变量命名见 BPS/PPS 源码。
 * ============================================================================
 */

#ifndef MQM_REGS_H
#define MQM_REGS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MQM_BASE_ADDR
#define MQM_BASE_ADDR (0u)
#endif

#define MQM_PTR8(base, off) ((volatile uint8_t *)((uintptr_t)(base) + (off)))
#define MQM_PTR32(base, off) ((volatile uint32_t *)((uintptr_t)(base) + (off)))

typedef struct mqm_block_regs {
  volatile uint32_t mqm_int;
  volatile uint32_t mqm_warning;
  uint8_t rsv_0x008_0x010[0x010u - 0x008u];
  volatile uint32_t mqm_int_mask;
  volatile uint32_t mqm_warning_mask;
  uint8_t rsv_0x018_0x100[0x100u - 0x018u];
  volatile uint32_t mqm_ready;
  uint8_t rsv_0x104_0x110[0x110u - 0x104u];
  // bit0:1 时 bps 使能，0 时 bps 禁用 默认为1
  // bit1:1 时 pps 使能，0 时 pps 禁用 默认为0
  volatile uint32_t mqm_qos_enable;
  uint8_t rsv_0x114_0x800[0x800u - 0x114u];

  volatile uint32_t crdt_int0;
  volatile uint32_t crdt_int1;
  volatile uint32_t crdt_int2;
  volatile uint32_t crdt_int3;
  volatile uint32_t crdt_fint0;
  volatile uint32_t crdt_fint1;
  volatile uint32_t crdt_fint2;
  volatile uint32_t crdt_fint3;
  volatile uint32_t crdt_int0_mask; /* spec "CRDT_INTO_MASK" */
  volatile uint32_t crdt_int1_mask;
  volatile uint32_t crdt_int2_mask;
  volatile uint32_t crdt_int3_mask;
  volatile uint32_t crdt_fint0_mask;
  volatile uint32_t crdt_fint1_mask;
  volatile uint32_t crdt_fint2_mask;
  volatile uint32_t crdt_fint3_mask;
  volatile uint32_t
      crdt_indirect_cmd; // 间接命令触发和命令完成状态寄存器，0：表示命令完成，1表示出发命令指示
  // bit31:1表示读，0表示写；
  //  对于间接写操作：
  //  bit30~bit19保留；
  //  bit18~bit16当前配置层次，0表示leaf级，1表示vf级，2表示vm级；
  // bit12~bit0:本次配置的leaf/vf/vm号，其中支持8kleaf，1k vf和1k vm；
  // 对于简洁读操作：
  // bit26~bit20:表示ram id;
  // bit14~bit0:读取对应ram的实际地址；
  volatile uint32_t crdt_indirect_addr;
  volatile uint32_t crdt_indirect_clr;
  // 对于间接操作：
  // bit29~bit20:上一层次的se_id号；
  // bit17 e桶标识位，1表示e桶参与挂接
  // bit16 c桶标识位，1表示c桶参与挂接
  // bit15~bit8:e桶权重
  // bit7~bit0:c桶权重
  // 对于间接读操作：
  volatile uint32_t crdt_indirect_data_n_0;
  // 对于间接操作：
  // bit29~bit20:上一层次的se_id号；
  // bit17 e桶标识位，1表示e桶参与挂接
  // bit16 c桶标识位，1表示c桶参与挂接
  // bit15~bit8:e桶权重
  // bit7~bit0:c桶权重
  // 对于间接读操作：
  volatile uint32_t crdt_indirect_data_n_1;
  uint8_t rsv_0x854_0x900[0x900u - 0x854u];

  // bit1:0,计数器溢出后保持不变，1：溢出后继续计数
  // bit0:0,非读(写)清，1：读(写)清
  volatile uint32_t count_mode;
  // bit0:1允许下发授权，0不允许下发授权,默认值0x01
  volatile uint32_t crdt_en;
  // bit0:1 时 CRS 输出强制为 ON（不改写内部 crs_status 累加逻辑，仅作用于下发给
  // CRDT 的本次 CRS）
  volatile uint32_t crs_force_normal;
  volatile uint32_t init_done;
  // crdt配置FIFO将满水线,默认值0x190
  volatile uint32_t cfg_fifo_prog_full_assert;
  uint8_t rsv_0x914_0xA00[0xa00u - 0x914u];

  volatile uint32_t test_register1;
  volatile uint32_t test_register2;
  // 授权发生器产生的授权总数，每16个时钟周期下发一个令牌
  volatile uint32_t credit_generator_cnt;
  // 有效授权收到的授权个数，开始credit使能后统计到的授权个数
  volatile uint32_t dev_credit_cnt;
  // vmg授权收到的授权个数，开始credit使能后统计到的授权个数
  volatile uint32_t vmg_credit_cnt;
  // vm授权收到的授权个数，开始credit使能后统计到的授权个数
  volatile uint32_t vm_credit_cnt;
  // vf授权收到的授权个数，开始credit使能后统计到的授权个数
  volatile uint32_t vf_credit_cnt;
  // 配置短款统计时间单位，默认1s,默认值:0x50775d80
  volatile uint32_t bw_time_config;
  // 挂接关系动态配置授权开关，0表示关闭，1表示打开，默认值0x01
  volatile uint32_t dy_change_enable;
  uint8_t rsv_0xA24_0xA80[0xa80u - 0xa24u];
  // bit28~bit16:可以指定统计1段leaf
  // id范围收到的授权个数，对应统计范围最大的leaf id;
  // bit12~bit0:可以指定统计1段leaf id范围收到的授权个数，对应统计范围最小的leaf
  // id;
  volatile uint32_t leaf_id_range;
  uint8_t rsv_0xA84_0xAA0[0xaa0u - 0xa84u];
  // 对应指定1段leaf id 范围收到授权的统计计数值；
  volatile uint32_t leaf_id_range_cnt;
  uint8_t rsv_0xAA4_0xAC0[0xac0u - 0xaa4u];
  // 可以统计1段leaf单位时间内收到的授权个数，该个数乘以一个令牌的价值在除以单位时间即带宽；
  volatile uint32_t leaf_bandwidth;
  uint8_t rsv_0xAC4_0xAE0[0xae0u - 0xac4u];
  // bit28~bit16:可以指定统计1段LEAFID范围收到的CRSON个数。对应统计范围最大的LEAFID
  // bit12~bit0:可以指定统计1段LEAFID范围收到的CRSON个数。对应统计范围最小的LEAFID
  volatile uint32_t crson_id_range;
  // 对应指定1段leaf_id范围收到crson统计的计数值
  volatile uint32_t crson_id_range_cnt;
  // bit28~bit16:可以指定统计1段LEAFID范围收到的CRSOFF个数。对应统计范围最大的LEAFID
  // bit12~bit0:可以指定统计1段LEAFID范围收到的CRSOFF个数。对应统计范围最小的LEAFID
  volatile uint32_t crsoff_id_range;
  // 对应指定1段leaf_id范围收到crsoff统计的计数值
  volatile uint32_t crsoff_id_range_cnt;
  uint8_t rsv_0xAF0_0xB00[0xb00u - 0xaf0u];

  // bit2:vf级crs过滤fifo空状态；
  // bit1:vf级入队扫描crsfifo空状态；
  // bit0:vf级入队扫描ceirfifo空状态;
  volatile uint32_t vf_level_fifo_empty_status;
  // bit2:vf级crs过滤fifo满状态；
  // bit1:vf级入队扫描crsfifo满状态；
  // bit0:vf级入队扫描ceirfifo满状态;
  volatile uint32_t vf_level_fifo_full_status;
  // bit2:vm级入队扫描crsfifo空状态；
  // bit1:vm级入队扫描ceirfifo空状态；
  // bit0:vm级入队扫描ceirfifo空状态;
  volatile uint32_t vm_level_fifo_empty_status;
  // bit2:vm级入队扫描ceirfifo满状态；
  // bit1:vm级入队扫描crsfifo满状态；
  // bit0:vm级入队扫描ceirfifo满状态;
  volatile uint32_t vm_level_fifo_full_status;
  // bit2:vmg级入队扫描crsfifo空状态；
  // bit1:vmg级入队扫描ceirfifo空状态；
  // bit0:vmg级入队扫描ceirfifo空状态;
  volatile uint32_t vmg_level_fifo_empty_status;
  // bit2:vmg级入队扫描crsfifo满状态；
  // bit1:vmg级入队扫描ceirfifo满状态；
  // bit0:vmg级入队扫描ceirfifo满状态;
  volatile uint32_t vmg_level_fifo_full_status;
  // bit2:leaf级入队扫描crsfifo空状态；
  // bit1:leaf级入队扫描ceirfifo空状态；
  // bit0:leaf级入队扫描ceirfifo空状态;
  volatile uint32_t leaf_level_fifo_empty_status;
  // bit2:leaf级入队扫描crsfifo满状态；
  // bit1:leaf级入队扫描ceirfifo满状态；
  // bit0:leaf级入队扫描ceirfifo满状态;
  volatile uint32_t leaf_level_fifo_full_status;
  // bit0:配置变更命令FIFO空状态；
  volatile uint32_t cfg_fifo_empty_status;
  // bit0:配置变更命令FIFO满状态；
  volatile uint32_t cfg_fifo_full_status;
  // bit29~bit16:leaf enter scan crs prog full negate cfg;默认值0x7e;
  // bit13:bit0:leaf enter scan crs prog full assert cfg;默认值0x80;
  volatile uint32_t leaf_enter_scan_crs_fifo_cfg;
  // bit29~bit16:leaf enter fifo prog full negate cfg;默认值0x7e;
  // bit13:bit0:leaf enter fifo prog full assert cfg;默认值0x80;
  volatile uint32_t leaf_enter_fifo_cfg;
  // bit29~bit16:vf enter fifo prog full negate cfg;默认值0x3b4;
  // bit13:bit0:vf enter fifo prog full assert cfg;默认值0x3b6;
  volatile uint32_t vf_enter_fifo_cfg;
  uint8_t rsv_0xB34_0x1000[0x1000u - 0xb34u];

  volatile uint32_t shap_int;
  volatile uint32_t shap_mem_sb_err_int;
  volatile uint32_t shap_mem_db_err_int;
  uint8_t rsv_0x100C_0x1010[0x1010u - 0x100cu];
  volatile uint32_t shap_int_mask;
  volatile uint32_t shap_mem_sb_err_int_mask;
  volatile uint32_t shap_mem_db_err_int_mask;
  uint8_t rsv_0x101C_0x1040[0x1040u - 0x101cu];
  // bit0:间接命令寄存器，写1触发一次间接操作，操作完成后，该寄存器翻转为0，0表示空闲，1表示忙；
  volatile uint32_t shap_indirect_cmd;
  // bit31:1表示读，0表示写；
  // bit30~bit20:ram id与shap ram页的ram id值对应，范围支持0~9；
  // bit19~bit0:读取对应ram的实际地址；
  volatile uint32_t shap_indirect_addr;
  volatile uint32_t shap_indirect_clr;
  // 间接命令数据
  volatile uint32_t shap_indirect_data_n_0;
  // 间接命令数据
  volatile uint32_t shap_indirect_data_n_1;
  uint8_t rsv_0x1054_0x1100[0x1100u - 0x1054u];
  // bit3:leaf level ready状态，0表示未准备好，1表示准备好；
  // bit2:vf level ready状态，0表示未准备好，1表示准备好；
  // bit1:vm level ready状态，0表示未准备好，1表示准备好；
  // bit0:vmg level ready状态，0表示未准备好，1表示准备好；
  volatile uint32_t bps_shap_ready;
  // 整形因子，vf和vm级使用，默认值为0xccc;
  volatile uint32_t bps_shap_factor_vf;
  // 整形因子，vmg级使用，默认值为0x347;
  volatile uint32_t bps_shap_factor_vmg;
  // bit1:vf级e桶使能
  // bit0:vf级c桶使能
  volatile uint32_t bps_vf_shap_en;
  // bit1:vm级e桶使能
  // bit0:vm级c桶使能
  volatile uint32_t bps_vm_shap_en;
  // bit0:vmg级c桶使能
  volatile uint32_t bps_vmg_shap_en;
  // 整形因子，leaf级使用，使用默认值无需配置，默认值0x547a;
  volatile uint32_t bps_shap_factor_leaf;
  // bit1:leaf级e桶整形使能
  // bit0:leaf级c桶整形使能
  volatile uint32_t bps_leaf_shap_en;
  /** BPS 授权产生器：总速率分子 n（文档 N=n/m），默认 1 */
  volatile uint32_t bps_auth_rate_n;
  /** BPS 授权产生器：单端口分母 m，默认 1 */
  volatile uint32_t bps_auth_rate_m;
  uint8_t rsv_0x1128_0x1130[0x1130u - 0x1128u];
  // bit1:0,计数器溢出后保持不变，1：溢出后继续计数,默认值为1
  // bit0:0,非读(写)清，1：读(写)清,默认值为1
  volatile uint32_t shap_count_mode;
  // 收到crdt的vf级c桶出队消耗统计
  volatile uint32_t vf_token_c_cnt;
  // 收到crdt的vf级e桶出队消耗统计
  volatile uint32_t vf_token_e_cnt;
  // 收到crdt的vm级c桶出队消耗统计
  volatile uint32_t vm_token_c_cnt;
  // 收到crdt的vm级e桶出队消耗统计
  volatile uint32_t vm_token_e_cnt;
  // 收到crdt的vmg级c桶出队消耗统计
  volatile uint32_t vmg_token_c_cnt;
  // 收到crdt的vmg级e桶出队消耗统计
  volatile uint32_t vmg_token_e_cnt;
  // 收到crdt的leaf级c桶出队消耗统计
  volatile uint32_t leaf_token_c_cnt;
  // 收到crdt的leaf级e桶出队消耗统计
  volatile uint32_t leaf_token_e_cnt;
  uint8_t rsv_0x1150_0x1400[0x1400u - 0x1150u];

  volatile uint32_t pps_mem_sb_err_int;
  volatile uint32_t pps_mem_db_err_int;
  uint8_t rsv_0x1408_0x1410[0x1410u - 0x1408u];
  volatile uint32_t pps_mem_sb_err_int_mask;
  volatile uint32_t pps_mem_db_err_int_mask;
  uint8_t rsv_0x1418_0x1440[0x1440u - 0x1418u];
  // 间接命令寄存器，写1触发一次间接操作，操作完成后，该寄存器翻转为0，0：空闲，1：忙
  volatile uint32_t pps_indirect_cmd;
  // bit31:1表示读，0表示写；
  // bit30~bit20:ram id与shap ram页的ram id值对应，范围支持0~9；
  // bit19~bit0:读取对应ram的实际地址；
  volatile uint32_t pps_indirect_addr;
  volatile uint32_t pps_indirect_clr;
  // 间接命令数据
  volatile uint32_t pps_indirect_data_n_0;
  // 间接命令数据
  volatile uint32_t pps_indirect_data_n_1;
  uint8_t rsv_0x1454_0x1500[0x1500u - 0x1454u];
  // bit0:0：未准备好，1：准备好；
  volatile uint32_t pps_ready;
  // 整形因子，vf和vm级使用，默认值为0x60f;
  volatile uint32_t pps_shap_factor;
  // bit31:系统级限速使能，0：关闭，1：开启，默认值为0x01
  // bit27~bit20:整形令牌添加周期*2，默认值0x13;
  // bit19~bit12:整形令牌添加个数；默认值0xa;
  // bit9~bit0:整形桶深;默认值0x18;
  volatile uint32_t pps_shap_sys;
  // bit0:vf级pps整形使能；默认值1；
  volatile uint32_t pps_vf_shap_en;
  // vm级pps整形使能，默认值1
  volatile uint32_t pps_vm_shap_en;
  // leaf级pps整形使能，默认值1
  volatile uint32_t pps_leaf_shap_en;
  /** PPS 授权产生器：总速率分子 n（文档 N=n/m），默认 1 */
  volatile uint32_t pps_auth_rate_n;
  /** PPS 授权产生器：单端口分母 m，默认 1 */
  volatile uint32_t pps_auth_rate_m;
  // 收到pps crdt的leaf级c桶出队消耗统计
  volatile uint32_t pps_leaf_token_c_cnt;
  // 整形因子，leaf级使用，使用默认值无需配置，默认值0x2a08;
  volatile uint32_t pps_shap_factor_lf;
  // bit1:0,计数器溢出后保持不变，1：溢出后继续计数,默认值为1
  // bit0:0,非读(写)清，1：读(写)清,默认值为1
  volatile uint32_t pps_count_mode;
  // pps发送给qmu的credit总个数统计
  volatile uint32_t pps_credit_send_cnt;
  // pps收到qmu的crs请求命令的总个数统计
  volatile uint32_t pps_crs_rev_cnt;
  // 收到pps crdt的vf级c桶出队消耗统计
  volatile uint32_t pps_vf_token_c_cnt;
  // 收到pps crdt的vm级c桶出队消耗统计
  volatile uint32_t pps_vm_token_c_cnt;
  //
  volatile uint32_t dbg_crdt_en;
  volatile uint32_t dbg_crs_force;
  // 配置带宽统计时间单位，默认1s,1000MHZ:0x3b9aca00;
  volatile uint32_t bandwidth_time_config;
  volatile uint32_t dbg_leaf_id_range;
  volatile uint32_t dbg_leaf_bandwidth_credit_cnt;
  volatile uint32_t dbg_leaf_bandwidth;
  volatile uint32_t dbg_crs_on_range;
  volatile uint32_t dbg_crs_on_range_cnt;
  volatile uint32_t dbg_crs_off_range;
  volatile uint32_t dbg_crs_off_range_cnt;
  uint8_t rsv_0x155C_0x1800[0x1800u - 0x155cu];

  volatile uint32_t qmu_int0;
  volatile uint32_t qmu_mem_sb_err_int;
  volatile uint32_t qmu_mem_db_err_int;
  uint8_t rsv_0x180C_0x1810[0x1810u - 0x180cu];
  volatile uint32_t qmu_int_mask;
  volatile uint32_t qmu_mem_sb_err_int_mask;
  volatile uint32_t qmu_mem_db_err_int_mask;
  uint8_t rsv_0x181C_0x1840[0x1840u - 0x181cu];
  // 间接命令寄存器，写1触发一次间接操作，操作完成后，该寄存器翻转为0，0：空闲，1：忙
  volatile uint32_t qmu_indirect_cmd;
  // bit31:1表示读，0表示写；
  // bit30~bit20:ram id与qmu ram页的ram id值对应，范围支持0~17；
  // bit19~bit0:读取对应ram的实际地址；
  volatile uint32_t qmu_indirect_addr;

  volatile uint32_t qmu_indirect_clr;
  // 间接命令数据
  volatile uint32_t qmu_indirect_data_n_0;
  // 间接命令数据
  volatile uint32_t qmu_indirect_data_n_1;
  uint8_t rsv_0x1854_0x1900[0x1900u - 0x1854u];
  // bit17Lcredut proc fifo 满状态指示；
  // bit16:credit proc fifo 空状态指示 默认值1
  // bit13: 1,vpedb backpress mqm;
  // bit12: mqm vpe db fifo 空状态指示，默认值1
  // bit11: 1:mqm enq fb bd backpress epeg;
  // bit10: 1:epeg enq fb bd afifo空状态指示，默认值1;
  // bit9: 1:mqm dep fb bd backpress epeg,默认值0
  // bit8: 1:epeg deq fb bd afifo 空状态指示，默认值1
  // bit7: 1:mqm fb len backpress epeg,默认值0
  // bit6: 1:epeg fb len fifo 空状态指示，默认值1
  // bit3: 1:mqm to vpe feedback db ready ,默认值1
  // bit2: 1:vpe feedback db valid,默认值0
  // bit1: 1:mqm db backpress vpe,默认值0
  // bit0: 1:vpe db afifo 空状态指示，默认值1
  volatile uint32_t qmu_fifo_status;
  // ctrlq queue 使用的fake leaf id 配置寄存器；0x1ff0
  volatile uint32_t ctrlq_leaf_id;
  // bit0:0-rnic 256k qid,1-rnic 128k qid;默认值1
  volatile uint32_t rnc_init_mode;
  // 授权价值设置
  volatile uint32_t credit_init_value;
  // bit31~bit16:出队预扣减授权值，ch1,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch0,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_01;
  // bit31~bit16:出队预扣减授权值，ch3,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch2,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_23;
  // bit31~bit16:出队预扣减授权值，ch5,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch4,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_45;
  // bit31~bit16:出队预扣减授权值，ch7,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch6,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_67;
  // bit31~bit16:出队预扣减授权值，ch9,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch8,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_89;
  // bit31~bit16:出队预扣减授权值，ch11,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch10,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_ab;
  // bit31~bit16:出队预扣减授权值，ch13,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch12,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_cd;
  // bit31~bit16:出队预扣减授权值，ch15,单位byte,默认值0x5dc;
  // bit15~bit0:出队预扣减授权值，ch14,单位byte,默认值0x5dc;
  volatile uint32_t credit_dec_value_ef;
  // 授权盈余值得最大值配置寄存器；默认值:0x3fffffff;
  volatile uint32_t credit_crbal_max_th;
  // 队列空时得授权门限，默认值：0x600;
  volatile uint32_t crs_empty_threshold;
  // 绝对盈余发送off得水线，默认值0x2328;
  volatile uint32_t crs_abs_off_th;
  // 相对盈余发送off得水线，默认值0x1194;
  volatile uint32_t crs_rel_off_th;
  // pps每个令牌等价得token数据量配置寄存器；默认值2
  volatile uint32_t pps_token_add;
  // bit31~bit16:pps 盈余发送得off得水线；
  // bit15~bit0:pps 盈余发送得on得水线；
  volatile uint32_t pps_crs_fsm_th;
  //
  volatile uint32_t public_bd_num_set;
  // bit31~bit16:channel1的独享空间设置,ch1,单位byte,默认值0x0x80;
  // bit15~bit0:channel0的独享空间设置,ch0,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_01;
  // bit31~bit16:channel3的独享空间设置,ch3,单位byte,默认值0x0x80;
  // bit15~bit0:channel2的独享空间设置,ch2,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_23;
  // bit31~bit16:channel5的独享空间设置,ch5,单位byte,默认值0x0x80;
  // bit15~bit0:channel4的独享空间设置,ch4,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_45;
  // bit31~bit16:channel7的独享空间设置,ch7,单位byte,默认值0x0x80;
  // bit15~bit0:channel6的独享空间设置,ch6,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_67;
  // bit31~bit16:channel9的独享空间设置,ch9,单位byte,默认值0x0x80;
  // bit15~bit0:channel8的独享空间设置,ch8,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_89;
  // bit31~bit16:channel11的独享空间设置,ch11,单位byte,默认值0x0x80;
  // bit15~bit0:channel10的独享空间设置,ch10,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_ab;
  // bit31~bit16:channel13的独享空间设置,ch13,单位byte,默认值0x0x80;
  // bit15~bit0:channel12的独享空间设置,ch12,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_cd;
  // bit31~bit16:channel15的独享空间设置,ch15,单位byte,默认值0x0x80;
  // bit15~bit0:channel15的独享空间设置,ch14,单位byte,默认值0x0x80;
  volatile uint32_t private_bd_num_set_ef;
  // bit31~bit24:channel3每次出队预扣的bd数量,默认值0x0x20;
  // bit23~bit16:channel2每次出队预扣的bd数量,默认值0x0x20;
  // bit15~bit8:channel1每次出队预扣的bd数量,默认值0x0x20;
  // bit7~bit0:channel0每次出队预扣的bd数量,默认值0x0x20;
  volatile uint32_t chan_pre_dec_set_0123;
  // bit31~bit24:channel7每次出队预扣的bd数量,默认值0x0x20;
  // bit23~bit16:channel6每次出队预扣的bd数量,默认值0x0x20;
  // bit15~bit8:channel5每次出队预扣的bd数量,默认值0x0x20;
  // bit7~bit0:channel4每次出队预扣的bd数量,默认值0x0x20;
  volatile uint32_t chan_pre_dec_set_4567;
  // bit31~bit24:channel11每次出队预扣的bd数量,默认值0x0x20;
  // bit23~bit16:channel10每次出队预扣的bd数量,默认值0x0x20;
  // bit15~bit8:channel9每次出队预扣的bd数量,默认值0x0x20;
  // bit7~bit0:channel8每次出队预扣的bd数量,默认值0x0x20;
  volatile uint32_t chan_pre_dec_set_89ab;
  // bit31~bit24:channel15每次出队预扣的bd数量,默认值0x0x20;
  // bit23~bit16:channel14每次出队预扣的bd数量,默认值0x0x20;
  // bit15~bit8:channel13每次出队预扣的bd数量,默认值0x0x20;
  // bit7~bit0:channel12每次出队预扣的bd数量,默认值0x0x20;
  volatile uint32_t chan_pre_dec_set_cdef;
  // bit0:该bit用于控制channelfc功能是否开启，1：enable,0:disable,默认值1
  volatile uint32_t chan_bd_fc_en;
  // 内部剩余的共享缓存空间实时值，BD总缓存总数为2048;
  volatile uint32_t public_bd_num;
  // bit31~bit16:channel1的独享空间设置,ch1,单位byte,默认值0x0;
  // bit15~bit0:channel0的独享空间设置,ch0,单位byte,默认值0x0;
  volatile uint32_t private_bd_01;
  // bit31~bit16:channel3的独享空间设置,ch3,单位byte,默认值0x0;
  // bit15~bit0:channel2的独享空间设置,ch2,单位byte,默认值0x0;
  volatile uint32_t private_bd_23;
  // bit31~bit16:channel5的独享空间设置,ch5,单位byte,默认值0x0;
  // bit15~bit0:channel4的独享空间设置,ch4,单位byte,默认值0x0;
  volatile uint32_t private_bd_45;
  // bit31~bit16:channel7的独享空间设置,ch7,单位byte,默认值0x0;
  // bit15~bit0:channel6的独享空间设置,ch6,单位byte,默认值0x0;
  volatile uint32_t private_bd_67;
  // bit31~bit16:channel9的独享空间设置,ch9,单位byte,默认值0x0;
  // bit15~bit0:channel8的独享空间设置,ch8,单位byte,默认值0x0;
  volatile uint32_t private_bd_89;
  // bit31~bit16:channel11的独享空间设置,ch11,单位byte,默认值0x0;
  // bit15~bit0:channel10的独享空间设置,ch10,单位byte,默认值0x0;
  volatile uint32_t private_bd_ab;
  // bit31~bit16:channel13的独享空间设置,ch13,单位byte,默认值0x0;
  // bit15~bit0:channel12的独享空间设置,ch12,单位byte,默认值0x0;
  volatile uint32_t private_bd_cd;
  // bit31~bit16:channel15的独享空间设置,ch15,单位byte,默认值0x0;
  // bit15~bit0:channel14的独享空间设置,ch14,单位byte,默认值0x0;
  volatile uint32_t private_bd_ef;
  uint8_t rsv_0x19A4_0x19B0[0x19b0u - 0x19a4u];
  // bit25~bit16:host db afifo将满上门限配置 默认值0x1f8
  // bit9~bit0:host db afifo将满下门限配置 默认值0x1f8
  volatile uint32_t host_db_afifo_prog_cfg;
  // bit25~bit16:ap db afifo将满上门限配置 默认值0x78
  // bit9~bit0:ap db afifo将满下门限配置 默认值0x78
  volatile uint32_t ap_db_afifo_prog_cfg;
  // bit25~bit16:ep4 fb afifo将满上门限配置 默认值0x78
  // bit9~bit0:ep4 fb afifo将满下门限配置 默认值0x78
  volatile uint32_t ep4_fb_afifo_prog_cfg;
  // bit25~bit16:ep4 fb fifo将满上门限配置 默认值0x7f0
  // bit9~bit0:ep4 fb fifo将满下门限配置 默认值0x7f0
  volatile uint32_t ep4_fb_fifo_prog_cfg;
  // bit25~bit16:epeg enq fb afifo将满上门限配置 默认值0x7f0
  // bit9~bit0:epeg enq fb afifo将满下门限配置 默认值0x7f0
  volatile uint32_t epeg_enq_fb_afifo_prog_cfg;
  // bit25~bit16:epeg deq fb afifo将满上门限配置 默认值0x7f0
  // bit9~bit0:epeg deq fb afifo将满下门限配置 默认值0x7f0
  volatile uint32_t epeg_deq_fb_afifo_prog_cfg;
  // bit25~bit16:credit proc fifo将满上门限配置 默认值0xe
  // bit9~bit0:credit proc fifo将满下门限配置 默认值0xe
  volatile uint32_t credit_proc_fifo_prog_cfg;
  uint8_t rsv_0x19CC_0x19D0[0x19d0u - 0x19ccu];
  // bit25~bit16:mqm host db fifo将满上门限配置 默认值0x1f4
  // bit9~bit0:mqm host db fifo将满下门限配置 默认值0x1f4
  volatile uint32_t mqm_host_db_fifo_prog_cfg;
  // bit25~bit16:mqm ap db fifo将满上门限配置 默认值0x78
  // bit9~bit0:mqm ap db fifo将满下门限配置 默认值0x78
  volatile uint32_t mqm_ap_db_fifo_prog_cfg;
  // bit31:epeg enq fb pps 使能标志位，1：使能，0：禁止
  // bit25~bit16:epeg enq fb pps桶深配置，默认值0x20;
  // bit15~bit8:epeg enq fb pps 令牌添加周期，配置值+1；默认值0x7;
  // bit7~bit0:epeg enq fb pps令牌添加数量，默认值0x1;
  volatile uint32_t mqm_epeg_enq_fb_pps_shap;
  // bit31:epeg deq fb pps 使能标志位，1：使能，0：禁止
  // bit25~bit16:epeg deq fb pps桶深配置，默认值0x20;
  // bit15~bit8:epeg deq fb pps 令牌添加周期，配置值+1；默认值0x7;
  // bit7~bit0:epeg deq fb pps令牌添加数量，默认值0x1;
  volatile uint32_t mqm_epeg_deq_fb_pps_shap;
  // bit31：自授权使能设置，1：使能，0：禁止
  // bit7~bit0:自授权速率；
  volatile uint32_t mqm_self_crdt_set;
  // bit25~bit16:自授权产生结束编号配置寄存器；默认值0x0;
  // bit9~bit0:自授权产生起始编号配置寄存器；默认值0x0;
  volatile uint32_t mqm_self_crdt_vf_num_set;
  // CHANSP配置寄存器,每个CHAN对应1BIT。BIT为1表示高优先纸,BIT为0表示低优先级。通过此寄存器可以将17个CHAN分成高、低优先级两组,优先调度高优先级的CHAN,在各自优先级内部的CHAN是RR调度。
  // Value After Reset: 0x10000
  volatile uint32_t mqm_chan_sp_cfg;
  uint8_t rsv_0x19EC_0x1A00[0x1a00u - 0x19ecu];

  volatile uint32_t chan_sch_stat;
  volatile uint32_t vf_list_stat;
  uint8_t rsv_0x1A08_0x1AFC[0x1afcu - 0x1a08u];
  // bit1:0,计数器溢出后保持不变，1：溢出后继续计数
  // bit0:0,非读(写)清，1：读(写)清
  volatile uint32_t qmu_count_mode;
  // 进入qmu的总doorbell个数统计
  volatile uint32_t qmu_total_in_cnt;
  // qmu调度输出的总doorbell个数统计
  volatile uint32_t qmu_total_out_cnt;
  // 进入qmu的host0的doorbell个数统计
  volatile uint32_t qmu_host0_in_cnt;
  // qmu调度输出的host0的doorbell个数统计
  volatile uint32_t qmu_host0_out_cnt;
  // 进入qmu的host1的doorbell个数统计
  volatile uint32_t qmu_host1_in_cnt;
  // qmu调度输出的host1的doorbell个数统计
  volatile uint32_t qmu_host1_out_cnt;
  // qmu接收的bps授权个数统计
  volatile uint32_t qmu_rcv_bps_crdt_cnt;
  // qmu发送的bps授权个数统计
  volatile uint32_t qmu_send_bps_crs_cnt;
  // qmu接收的pps授权个数统计
  volatile uint32_t qmu_rcv_pps_crdt_cnt;
  // qmu发送的pps授权个数统计
  volatile uint32_t qmu_send_pps_crs_cnt;
  // qmu模块收到epeg enq fb 的总命令个数统计
  volatile uint32_t epeg_enq_fb_total_cnt;
  // qmu模块收到epeg deq fb 的总命令个数统计
  volatile uint32_t epeg_deq_fb_total_cnt;
  // vpe feedback db个数统计
  volatile uint32_t vpe_fb_total_cnt;
  uint8_t rsv_0x1B34_0x1B40[0x1b40u - 0x1b34u];
  // qmu接收的ap doorbell个数统计
  volatile uint32_t qmu_ap_in_cnt;
  // qmu调度输出的ap doorbell个数统计
  volatile uint32_t qmu_ap_out_cnt;
  // qmu模块收到epeg enq fb 的channel0的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan0_cnt;
  // qmu模块收到epeg deq fb 的channel0的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan0_cnt;
  // qmu模块收到epeg enq fb 的channel1的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan1_cnt;
  // qmu模块收到epeg deq fb 的channel1的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan1_cnt;
  // qmu模块收到epeg enq fb 的channel2的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan2_cnt;
  // qmu模块收到epeg deq fb 的channel2的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan2_cnt;
  // qmu模块收到epeg enq fb 的channel3的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan3_cnt;
  // qmu模块收到epeg deq fb 的channel3的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan3_cnt;
  // qmu模块收到epeg enq fb 的channel4的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan4_cnt;
  // qmu模块收到epeg deq fb 的channel4的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan4_cnt;
  // qmu模块收到epeg enq fb 的channel5的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan5_cnt;
  // qmu模块收到epeg deq fb 的channel5的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan5_cnt;
  // qmu模块收到epeg enq fb 的channel6的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan6_cnt;
  // qmu模块收到epeg deq fb 的channel6的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan6_cnt;
  // qmu模块收到epeg enq fb 的channel7的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan7_cnt;
  // qmu模块收到epeg deq fb 的channel7的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan7_cnt;
  // qmu模块收到epeg enq fb 的channel8的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan8_cnt;
  // qmu模块收到epeg deq fb 的channel8的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan8_cnt;
  // qmu模块收到epeg enq fb 的channel9的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan9_cnt;
  // qmu模块收到epeg deq fb 的channel9的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan9_cnt;
  // qmu模块收到epeg enq fb 的channel10的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan10_cnt; /* table text CHAN0 @ 0x1b98 */
  // qmu模块收到epeg deq fb 的channel10的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan10_cnt;
  // qmu模块收到epeg enq fb 的channel11的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan11_cnt;
  // qmu模块收到epeg deq fb 的channel11的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan11_cnt;
  // qmu模块收到epeg enq fb 的channel12的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan12_cnt;
  // qmu模块收到epeg deq fb 的channel12的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan12_cnt;
  // qmu模块收到epeg enq fb 的channel13的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan13_cnt;
  // qmu模块收到epeg deq fb 的channel13的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan13_cnt;
  // qmu模块收到epeg enq fb 的channel14的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan14_cnt;
  // qmu模块收到epeg deq fb 的channel14的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan14_cnt;
  // qmu模块收到epeg enq fb 的channel15的命令个数统计
  volatile uint32_t epeg_enq_fb_num_chan15_cnt;
  // qmu模块收到epeg deq fb 的channel15的命令个数统计
  volatile uint32_t epeg_deq_fb_num_chan15_cnt;
} mqm_block_regs_t;

#define MQM_MAP_SIZE sizeof(mqm_block_regs_t)

#define MQM_INT_OFS offsetof(mqm_block_regs_t, mqm_int)
#define MQM_WARNING_OFS offsetof(mqm_block_regs_t, mqm_warning)
#define MQM_INT_MASK_OFS offsetof(mqm_block_regs_t, mqm_int_mask)
#define MQM_WARNING_MASK_OFS offsetof(mqm_block_regs_t, mqm_warning_mask)
#define MQM_READY_OFS offsetof(mqm_block_regs_t, mqm_ready)
#define MQM_OOS_ENABLE_OFS offsetof(mqm_block_regs_t, mqm_oos_enable)

#define MQM_CRDT_INT0_OFS offsetof(mqm_block_regs_t, crdt_int0)
#define MQM_CRDT_INT1_OFS offsetof(mqm_block_regs_t, crdt_int1)
#define MQM_CRDT_INT2_OFS offsetof(mqm_block_regs_t, crdt_int2)
#define MQM_CRDT_INT3_OFS offsetof(mqm_block_regs_t, crdt_int3)
#define MQM_CRDT_FINT0_OFS offsetof(mqm_block_regs_t, crdt_fint0)
#define MQM_CRDT_FINT1_OFS offsetof(mqm_block_regs_t, crdt_fint1)
#define MQM_CRDT_FINT2_OFS offsetof(mqm_block_regs_t, crdt_fint2)
#define MQM_CRDT_FINT3_OFS offsetof(mqm_block_regs_t, crdt_fint3)
#define MQM_CRDT_INT0_MASK_OFS offsetof(mqm_block_regs_t, crdt_int0_mask)
#define MQM_CRDT_INT1_MASK_OFS offsetof(mqm_block_regs_t, crdt_int1_mask)
#define MQM_CRDT_INT2_MASK_OFS offsetof(mqm_block_regs_t, crdt_int2_mask)
#define MQM_CRDT_INT3_MASK_OFS offsetof(mqm_block_regs_t, crdt_int3_mask)
#define MQM_CRDT_FINT0_MASK_OFS offsetof(mqm_block_regs_t, crdt_fint0_mask)
#define MQM_CRDT_FINT1_MASK_OFS offsetof(mqm_block_regs_t, crdt_fint1_mask)
#define MQM_CRDT_FINT2_MASK_OFS offsetof(mqm_block_regs_t, crdt_fint2_mask)
#define MQM_CRDT_FINT3_MASK_OFS offsetof(mqm_block_regs_t, crdt_fint3_mask)
#define MQM_CRDT_INDIRECT_CMD_OFS offsetof(mqm_block_regs_t, crdt_indirect_cmd)
#define MQM_CRDT_INDIRECT_ADDR_OFS                                             \
  offsetof(mqm_block_regs_t, crdt_indirect_addr)
#define MQM_CRDT_INDIRECT_CLR_OFS offsetof(mqm_block_regs_t, crdt_indirect_clr)
#define MQM_CRDT_INDIRECT_DATA_N_0_OFS                                         \
  offsetof(mqm_block_regs_t, crdt_indirect_data_n_0)
#define MQM_CRDT_INDIRECT_DATA_N_1_OFS                                         \
  offsetof(mqm_block_regs_t, crdt_indirect_data_n_1)

#define MQM_COUNT_MODE_OFS offsetof(mqm_block_regs_t, count_mode)
#define MQM_CRDT_EN_OFS offsetof(mqm_block_regs_t, crdt_en)
#define MQM_CRS_FORCE_NORMAL_OFS offsetof(mqm_block_regs_t, crs_force_normal)
#define MQM_INIT_DONE_OFS offsetof(mqm_block_regs_t, init_done)
#define MQM_CFG_FIFO_PROG_FULL_ASSERT_OFS                                      \
  offsetof(mqm_block_regs_t, cfg_fifo_prog_full_assert)

#define MQM_TEST_REGISTER1_OFS offsetof(mqm_block_regs_t, test_register1)
#define MQM_TEST_REGISTER2_OFS offsetof(mqm_block_regs_t, test_register2)
#define MQM_CREDIT_GENERATOR_CNT_OFS                                           \
  offsetof(mqm_block_regs_t, credit_generator_cnt)
#define MQM_DEV_CREDIT_CNT_OFS offsetof(mqm_block_regs_t, dev_credit_cnt)
#define MQM_VMG_CREDIT_CNT_OFS offsetof(mqm_block_regs_t, vmg_credit_cnt)
#define MQM_VM_CREDIT_CNT_OFS offsetof(mqm_block_regs_t, vm_credit_cnt)
#define MQM_VF_CREDIT_CNT_OFS offsetof(mqm_block_regs_t, vf_credit_cnt)
#define MQM_BW_TIME_CONFIG_OFS offsetof(mqm_block_regs_t, bw_time_config)
#define MQM_DY_CHANGE_ENABLE_OFS offsetof(mqm_block_regs_t, dy_change_enable)
#define MQM_LEAF_ID_RANGE_OFS offsetof(mqm_block_regs_t, leaf_id_range)
#define MQM_LEAF_ID_RANGE_CNT_OFS offsetof(mqm_block_regs_t, leaf_id_range_cnt)
#define MQM_LEAF_BANDWIDTH_OFS offsetof(mqm_block_regs_t, leaf_bandwidth)
#define MQM_CRSON_ID_RANGE_OFS offsetof(mqm_block_regs_t, crson_id_range)
#define MQM_CRSON_ID_RANGE_CNT_OFS                                             \
  offsetof(mqm_block_regs_t, crson_id_range_cnt)
#define MQM_CRSOFF_ID_RANGE_OFS offsetof(mqm_block_regs_t, crsoff_id_range)
#define MQM_CRSOFF_ID_RANGE_CNT_OFS                                            \
  offsetof(mqm_block_regs_t, crsoff_id_range_cnt)

#define MQM_VF_LEVEL_FIFO_EMPTY_STATUS_OFS                                     \
  offsetof(mqm_block_regs_t, vf_level_fifo_empty_status)
#define MQM_VF_LEVEL_FIFO_FULL_STATUS_OFS                                      \
  offsetof(mqm_block_regs_t, vf_level_fifo_full_status)
#define MQM_VM_LEVEL_FIFO_EMPTY_STATUS_OFS                                     \
  offsetof(mqm_block_regs_t, vm_level_fifo_empty_status)
#define MQM_VM_LEVEL_FIFO_FULL_STATUS_OFS                                      \
  offsetof(mqm_block_regs_t, vm_level_fifo_full_status)
#define MQM_VMG_LEVEL_FIFO_EMPTY_STATUS_OFS                                    \
  offsetof(mqm_block_regs_t, vmg_level_fifo_empty_status)
#define MQM_VMG_LEVEL_FIFO_FULL_STATUS_OFS                                     \
  offsetof(mqm_block_regs_t, vmg_level_fifo_full_status)
#define MQM_LEAF_LEVEL_FIFO_EMPTY_STATUS_OFS                                   \
  offsetof(mqm_block_regs_t, leaf_level_fifo_empty_status)
#define MQM_LEAF_LEVEL_FIFO_FULL_STATUS_OFS                                    \
  offsetof(mqm_block_regs_t, leaf_level_fifo_full_status)
#define MQM_CFG_FIFO_EMPTY_STATUS_OFS                                          \
  offsetof(mqm_block_regs_t, cfg_fifo_empty_status)
#define MQM_CFG_FIFO_FULL_STATUS_OFS                                           \
  offsetof(mqm_block_regs_t, cfg_fifo_full_status)
#define MQM_LEAF_ENTER_SCAN_CRS_FIFO_CFG_OFS                                   \
  offsetof(mqm_block_regs_t, leaf_enter_scan_crs_fifo_cfg)
#define MQM_LEAF_ENTER_FIFO_CFG_OFS                                            \
  offsetof(mqm_block_regs_t, leaf_enter_fifo_cfg)
#define MQM_VF_ENTER_FIFO_CFG_OFS offsetof(mqm_block_regs_t, vf_enter_fifo_cfg)

#define MQM_SHAP_INT_OFS offsetof(mqm_block_regs_t, shap_int)
#define MQM_SHAP_MEM_SB_ERR_INT_OFS                                            \
  offsetof(mqm_block_regs_t, shap_mem_sb_err_int)
#define MQM_SHAP_MEM_DB_ERR_INT_OFS                                            \
  offsetof(mqm_block_regs_t, shap_mem_db_err_int)
#define MQM_SHAP_INT_MASK_OFS offsetof(mqm_block_regs_t, shap_int_mask)
#define MQM_SHAP_MEM_SB_ERR_INT_MASK_OFS                                       \
  offsetof(mqm_block_regs_t, shap_mem_sb_err_int_mask)
#define MQM_SHAP_MEM_DB_ERR_INT_MASK_OFS                                       \
  offsetof(mqm_block_regs_t, shap_mem_db_err_int_mask)
#define MQM_SHAP_INDIRECT_CMD_OFS offsetof(mqm_block_regs_t, shap_indirect_cmd)
#define MQM_SHAP_INDIRECT_ADDR_OFS                                             \
  offsetof(mqm_block_regs_t, shap_indirect_addr)
#define MQM_SHAP_INDIRECT_CLR_OFS offsetof(mqm_block_regs_t, shap_indirect_clr)
#define MQM_SHAP_INDIRECT_DATA_N_0_OFS                                         \
  offsetof(mqm_block_regs_t, shap_indirect_data_n_0)
#define MQM_SHAP_INDIRECT_DATA_N_1_OFS                                         \
  offsetof(mqm_block_regs_t, shap_indirect_data_n_1)

#define MQM_BPS_SHAP_READY_OFS offsetof(mqm_block_regs_t, bps_shap_ready)
#define MQM_BPS_SHAP_FACTOR_VF_OFS                                             \
  offsetof(mqm_block_regs_t, bps_shap_factor_vf)
#define MQM_BPS_SHAP_FACTOR_VMG_OFS                                            \
  offsetof(mqm_block_regs_t, bps_shap_factor_vmg)
#define MQM_BPS_VF_SHAP_EN_OFS offsetof(mqm_block_regs_t, bps_vf_shap_en)
#define MQM_BPS_VM_SHAP_EN_OFS offsetof(mqm_block_regs_t, bps_vm_shap_en)
#define MQM_BPS_VMG_SHAP_EN_OFS offsetof(mqm_block_regs_t, bps_vmg_shap_en)
#define MQM_BPS_SHAP_FACTOR_LEAF_OFS                                           \
  offsetof(mqm_block_regs_t, bps_shap_factor_leaf)
#define MQM_BPS_LEAF_SHAP_EN_OFS offsetof(mqm_block_regs_t, bps_leaf_shap_en)
#define MQM_BPS_AUTH_RATE_N_OFS offsetof(mqm_block_regs_t, bps_auth_rate_n)
#define MQM_BPS_AUTH_RATE_M_OFS offsetof(mqm_block_regs_t, bps_auth_rate_m)
#define MQM_SHAP_COUNT_MODE_OFS offsetof(mqm_block_regs_t, shap_count_mode)
#define MQM_VF_TOKEN_C_CNT_OFS offsetof(mqm_block_regs_t, vf_token_c_cnt)
#define MQM_VF_TOKEN_E_CNT_OFS offsetof(mqm_block_regs_t, vf_token_e_cnt)
#define MQM_VM_TOKEN_C_CNT_OFS offsetof(mqm_block_regs_t, vm_token_c_cnt)
#define MQM_VM_TOKEN_E_CNT_OFS offsetof(mqm_block_regs_t, vm_token_e_cnt)
#define MQM_VMG_TOKEN_C_CNT_OFS offsetof(mqm_block_regs_t, vmg_token_c_cnt)
#define MQM_VMG_TOKEN_E_CNT_OFS offsetof(mqm_block_regs_t, vmg_token_e_cnt)
#define MQM_LEAF_TOKEN_C_CNT_OFS offsetof(mqm_block_regs_t, leaf_token_c_cnt)
#define MQM_LEAF_TOKEN_E_CNT_OFS offsetof(mqm_block_regs_t, leaf_token_e_cnt)

#define MQM_PPS_MEM_SB_ERR_INT_OFS                                             \
  offsetof(mqm_block_regs_t, pps_mem_sb_err_int)
#define MQM_PPS_MEM_DB_ERR_INT_OFS                                             \
  offsetof(mqm_block_regs_t, pps_mem_db_err_int)
#define MQM_PPS_MEM_SB_ERR_INT_MASK_OFS                                        \
  offsetof(mqm_block_regs_t, pps_mem_sb_err_int_mask)
#define MQM_PPS_MEM_DB_ERR_INT_MASK_OFS                                        \
  offsetof(mqm_block_regs_t, pps_mem_db_err_int_mask)
#define MQM_PPS_INDIRECT_CMD_OFS offsetof(mqm_block_regs_t, pps_indirect_cmd)
#define MQM_PPS_INDIRECT_ADDR_OFS offsetof(mqm_block_regs_t, pps_indirect_addr)
#define MQM_PPS_INDIRECT_CLR_OFS offsetof(mqm_block_regs_t, pps_indirect_clr)
#define MQM_PPS_INDIRECT_DATA_N_0_OFS                                          \
  offsetof(mqm_block_regs_t, pps_indirect_data_n_0)
#define MQM_PPS_INDIRECT_DATA_N_1_OFS                                          \
  offsetof(mqm_block_regs_t, pps_indirect_data_n_1)

#define MQM_PPS_READY_OFS offsetof(mqm_block_regs_t, pps_ready)
#define MQM_PPS_SHAP_FACTOR_OFS offsetof(mqm_block_regs_t, pps_shap_factor)
#define MQM_PPS_SHAP_SYS_OFS offsetof(mqm_block_regs_t, pps_shap_sys)
#define MQM_PPS_VF_SHAP_EN_OFS offsetof(mqm_block_regs_t, pps_vf_shap_en)
#define MQM_PPS_VM_SHAP_EN_OFS offsetof(mqm_block_regs_t, pps_vm_shap_en)
#define MQM_PPS_LEAF_SHAP_EN_OFS offsetof(mqm_block_regs_t, pps_leaf_shap_en)
#define MQM_PPS_AUTH_RATE_N_OFS offsetof(mqm_block_regs_t, pps_auth_rate_n)
#define MQM_PPS_AUTH_RATE_M_OFS offsetof(mqm_block_regs_t, pps_auth_rate_m)
#define MQM_PPS_LEAF_TOKEN_C_CNT_OFS                                           \
  offsetof(mqm_block_regs_t, pps_leaf_token_c_cnt)
#define MQM_PPS_SHAP_FACTOR_LF_OFS                                             \
  offsetof(mqm_block_regs_t, pps_shap_factor_lf)
#define MQM_PPS_COUNT_MODE_OFS offsetof(mqm_block_regs_t, pps_count_mode)
#define MQM_PPS_CREDIT_SEND_CNT_OFS                                            \
  offsetof(mqm_block_regs_t, pps_credit_send_cnt)
#define MQM_PPS_CRS_REV_CNT_OFS offsetof(mqm_block_regs_t, pps_crs_rev_cnt)
#define MQM_PPS_VF_TOKEN_C_CNT_OFS                                             \
  offsetof(mqm_block_regs_t, pps_vf_token_c_cnt)
#define MQM_PPS_VM_TOKEN_C_CNT_OFS                                             \
  offsetof(mqm_block_regs_t, pps_vm_token_c_cnt)
#define MQM_DBG_CRDT_EN_OFS offsetof(mqm_block_regs_t, dbg_crdt_en)
#define MQM_DBG_CRS_FORCE_OFS offsetof(mqm_block_regs_t, dbg_crs_force)
#define MQM_BANDWIDTH_TIME_CONFIG_OFS                                          \
  offsetof(mqm_block_regs_t, bandwidth_time_config)
#define MQM_DBG_LEAF_ID_RANGE_OFS offsetof(mqm_block_regs_t, dbg_leaf_id_range)
#define MQM_DBG_LEAF_BANDWIDTH_CREDIT_CNT_OFS                                  \
  offsetof(mqm_block_regs_t, dbg_leaf_bandwidth_credit_cnt)
#define MQM_DBG_LEAF_BANDWIDTH_OFS                                             \
  offsetof(mqm_block_regs_t, dbg_leaf_bandwidth)
#define MQM_DBG_CRS_ON_RANGE_OFS offsetof(mqm_block_regs_t, dbg_crs_on_range)
#define MQM_DBG_CRS_ON_RANGE_CNT_OFS                                           \
  offsetof(mqm_block_regs_t, dbg_crs_on_range_cnt)
#define MQM_DBG_CRS_OFF_RANGE_OFS offsetof(mqm_block_regs_t, dbg_crs_off_range)
#define MQM_DBG_CRS_OFF_RANGE_CNT_OFS                                          \
  offsetof(mqm_block_regs_t, dbg_crs_off_range_cnt)

#define MQM_QMU_INT0_OFS offsetof(mqm_block_regs_t, qmu_int0)
#define MQM_QMU_MEM_SB_ERR_INT_OFS                                             \
  offsetof(mqm_block_regs_t, qmu_mem_sb_err_int)
#define MQM_QMU_MEM_DB_ERR_INT_OFS                                             \
  offsetof(mqm_block_regs_t, qmu_mem_db_err_int)
#define MQM_QMU_INT_MASK_OFS offsetof(mqm_block_regs_t, qmu_int_mask)
#define MQM_QMU_MEM_SB_ERR_INT_MASK_OFS                                        \
  offsetof(mqm_block_regs_t, qmu_mem_sb_err_int_mask)
#define MQM_QMU_MEM_DB_ERR_INT_MASK_OFS                                        \
  offsetof(mqm_block_regs_t, qmu_mem_db_err_int_mask)
#define MQM_QMU_INDIRECT_CMD_OFS offsetof(mqm_block_regs_t, qmu_indirect_cmd)
#define MQM_QMU_INDIRECT_ADDR_OFS offsetof(mqm_block_regs_t, qmu_indirect_addr)
#define MQM_QMU_INDIRECT_CLR_OFS offsetof(mqm_block_regs_t, qmu_indirect_clr)
#define MQM_QMU_INDIRECT_DATA_N_0_OFS                                          \
  offsetof(mqm_block_regs_t, qmu_indirect_data_n_0)
#define MQM_QMU_INDIRECT_DATA_N_1_OFS                                          \
  offsetof(mqm_block_regs_t, qmu_indirect_data_n_1)

#define MQM_QMU_FIFO_STATUS_OFS offsetof(mqm_block_regs_t, qmu_fifo_status)
#define MQM_CTRLQ_LEAF_ID_OFS offsetof(mqm_block_regs_t, ctrlq_leaf_id)
#define MQM_RNC_INIT_MODE_OFS offsetof(mqm_block_regs_t, rnc_init_mode)
#define MQM_CREDIT_INIT_VALUE_OFS offsetof(mqm_block_regs_t, credit_init_value)
#define MQM_CREDIT_DEC_VALUE_01_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_01)
#define MQM_CREDIT_DEC_VALUE_23_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_23)
#define MQM_CREDIT_DEC_VALUE_45_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_45)
#define MQM_CREDIT_DEC_VALUE_67_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_67)
#define MQM_CREDIT_DEC_VALUE_89_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_89)
#define MQM_CREDIT_DEC_VALUE_AB_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_ab)
#define MQM_CREDIT_DEC_VALUE_CD_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_cd)
#define MQM_CREDIT_DEC_VALUE_EF_OFS                                            \
  offsetof(mqm_block_regs_t, credit_dec_value_ef)
#define MQM_CREDIT_CBAK_MAX_TH_OFS                                             \
  offsetof(mqm_block_regs_t, credit_crbal_max_th)
#define MQM_CRS_EMPTY_THRESHOLD_OFS                                            \
  offsetof(mqm_block_regs_t, crs_empty_threshold)
#define MQM_CRS_ABS_OFF_TH_OFS offsetof(mqm_block_regs_t, crs_abs_off_th)
#define MQM_CRS_REL_OFF_TH_OFS offsetof(mqm_block_regs_t, crs_rel_off_th)
#define MQM_PPS_TOKEN_ADD_OFS offsetof(mqm_block_regs_t, pps_token_add)
#define MQM_PPS_CRS_FSM_TH_OFS offsetof(mqm_block_regs_t, pps_crs_fsm_th)
#define MQM_PUBLIC_BD_NUM_SET_OFS offsetof(mqm_block_regs_t, public_bd_num_set)
#define MQM_PRIVATE_BD_NUM_SET_01_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_01)
#define MQM_PRIVATE_BD_NUM_SET_23_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_23)
#define MQM_PRIVATE_BD_NUM_SET_45_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_45)
#define MQM_PRIVATE_BD_NUM_SET_67_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_67)
#define MQM_PRIVATE_BD_NUM_SET_89_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_89)
#define MQM_PRIVATE_BD_NUM_SET_AB_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_ab)
#define MQM_PRIVATE_BD_NUM_SET_CD_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_cd)
#define MQM_PRIVATE_BD_NUM_SET_EF_OFS                                          \
  offsetof(mqm_block_regs_t, private_bd_num_set_ef)
#define MQM_CHAN_PRE_DEC_SET_0123_OFS                                          \
  offsetof(mqm_block_regs_t, chan_pre_dec_set_0123)
#define MQM_CHAN_PRE_DEC_SET_4567_OFS                                          \
  offsetof(mqm_block_regs_t, chan_pre_dec_set_4567)
#define MQM_CHAN_PRE_DEC_SET_89AB_OFS                                          \
  offsetof(mqm_block_regs_t, chan_pre_dec_set_89ab)
#define MQM_CHAN_PRE_DEC_SET_CDEF_OFS                                          \
  offsetof(mqm_block_regs_t, chan_pre_dec_set_cdef)
#define MQM_CHAN_BD_FC_EN_OFS offsetof(mqm_block_regs_t, chan_bd_fc_en)
#define MQM_PUBLIC_BD_NUM_OFS offsetof(mqm_block_regs_t, public_bd_num)
#define MQM_PRIVATE_BD_01_OFS offsetof(mqm_block_regs_t, private_bd_01)
#define MQM_PRIVATE_BD_23_OFS offsetof(mqm_block_regs_t, private_bd_23)
#define MQM_PRIVATE_BD_45_OFS offsetof(mqm_block_regs_t, private_bd_45)
#define MQM_PRIVATE_BD_67_OFS offsetof(mqm_block_regs_t, private_bd_67)
#define MQM_PRIVATE_BD_89_OFS offsetof(mqm_block_regs_t, private_bd_89)
#define MQM_PRIVATE_BD_AB_OFS offsetof(mqm_block_regs_t, private_bd_ab)
#define MQM_PRIVATE_BD_CD_OFS offsetof(mqm_block_regs_t, private_bd_cd)
#define MQM_PRIVATE_BD_EF_OFS offsetof(mqm_block_regs_t, private_bd_ef)
#define MQM_HOST_DB_AFIFO_PROG_CFG_OFS                                         \
  offsetof(mqm_block_regs_t, host_db_afifo_prog_cfg)
#define MQM_AP_DB_AFIFO_PROG_CFG_OFS                                           \
  offsetof(mqm_block_regs_t, ap_db_afifo_prog_cfg)
#define MQM_EP4_FB_AFIFO_PROG_CFG_OFS                                          \
  offsetof(mqm_block_regs_t, ep4_fb_afifo_prog_cfg)
#define MQM_EP4_FB_FIFO_PROG_CFG_OFS                                           \
  offsetof(mqm_block_regs_t, ep4_fb_fifo_prog_cfg)
#define MQM_EPEG_ENQ_FB_AFIFO_PROG_CFG_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_enq_fb_afifo_prog_cfg)
#define MQM_EPEG_DEQ_FB_AFIFO_PROG_CFG_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_deq_fb_afifo_prog_cfg)
#define MQM_CREDIT_PROC_FIFO_PROG_CFG_OFS                                      \
  offsetof(mqm_block_regs_t, credit_proc_fifo_prog_cfg)
#define MQM_HOST_DB_FIFO_PROG_CFG_OFS                                          \
  offsetof(mqm_block_regs_t, mqm_host_db_fifo_prog_cfg)
#define MQM_AP_DB_FIFO_PROG_CFG_OFS                                            \
  offsetof(mqm_block_regs_t, mqm_ap_db_fifo_prog_cfg)
#define MQM_EPEG_ENQ_FB_PPS_SHAP_OFS                                           \
  offsetof(mqm_block_regs_t, mqm_epeg_enq_fb_pps_shap)
#define MQM_EPEG_DEQ_FB_PPS_SHAP_OFS                                           \
  offsetof(mqm_block_regs_t, mqm_epeg_deq_fb_pps_shap)
#define MQM_SELF_CRDT_SET_OFS offsetof(mqm_block_regs_t, mqm_self_crdt_set)
#define MQM_SELF_CRDT_VF_NUM_SET_OFS                                           \
  offsetof(mqm_block_regs_t, mqm_self_crdt_vf_num_set)
#define MQM_CHAN_SP_CFG_OFS offsetof(mqm_block_regs_t, mqm_chan_sp_cfg)

#define MQM_CHAN_SCH_STAT_OFS offsetof(mqm_block_regs_t, chan_sch_stat)
#define MQM_VF_LIST_STAT_OFS offsetof(mqm_block_regs_t, vf_list_stat)
#define MQM_QMU_COUNT_MODE_OFS offsetof(mqm_block_regs_t, qmu_count_mode)
#define MQM_QMU_TOTAL_IN_CNT_OFS offsetof(mqm_block_regs_t, qmu_total_in_cnt)
#define MQM_QMU_TOTAL_OUT_CNT_OFS offsetof(mqm_block_regs_t, qmu_total_out_cnt)
#define MQM_QMU_HOST0_IN_CNT_OFS offsetof(mqm_block_regs_t, qmu_host0_in_cnt)
#define MQM_QMU_HOST0_OUT_CNT_OFS offsetof(mqm_block_regs_t, qmu_host0_out_cnt)
#define MQM_QMU_HOST1_IN_CNT_OFS offsetof(mqm_block_regs_t, qmu_host1_in_cnt)
#define MQM_QMU_HOST1_OUT_CNT_OFS offsetof(mqm_block_regs_t, qmu_host1_out_cnt)
#define MQM_QMU_RCV_BPS_CRDT_CNT_OFS                                           \
  offsetof(mqm_block_regs_t, qmu_rcv_bps_crdt_cnt)
#define MQM_QMU_SEND_BPS_CRS_CNT_OFS                                           \
  offsetof(mqm_block_regs_t, qmu_send_bps_crs_cnt)
#define MQM_QMU_RCV_PPS_CRDT_CNT_OFS                                           \
  offsetof(mqm_block_regs_t, qmu_rcv_pps_crdt_cnt)
#define MQM_QMU_SEND_PPS_CRS_CNT_OFS                                           \
  offsetof(mqm_block_regs_t, qmu_send_pps_crs_cnt)
#define MQM_EPEG_ENQ_FB_TOTAL_CNT_OFS                                          \
  offsetof(mqm_block_regs_t, epeg_enq_fb_total_cnt)
#define MQM_EPEG_DEQ_FB_TOTAL_CNT_OFS                                          \
  offsetof(mqm_block_regs_t, epeg_deq_fb_total_cnt)
#define MQM_VPE_FB_TOTAL_CNT_OFS offsetof(mqm_block_regs_t, vpe_fb_total_cnt)
#define MQM_QMU_AP_IN_CNT_OFS offsetof(mqm_block_regs_t, qmu_ap_in_cnt)
#define MQM_QMU_AP_OUT_CNT_OFS offsetof(mqm_block_regs_t, qmu_ap_out_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN0_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan0_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN0_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan0_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN1_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan1_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN1_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan1_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN2_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan2_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN2_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan2_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN3_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan3_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN3_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan3_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN4_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan4_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN4_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan4_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN5_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan5_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN5_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan5_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN6_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan6_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN6_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan6_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN7_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan7_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN7_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan7_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN8_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan8_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN8_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan8_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN9_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan9_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN9_CNT_OFS                                      \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan9_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN10_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan10_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN10_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan10_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN11_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan11_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN11_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan11_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN12_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan12_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN12_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan12_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN13_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan13_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN13_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan13_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN14_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan14_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN14_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan14_cnt)
#define MQM_EPEG_ENQ_FB_NUM_CHAN15_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_enq_fb_num_chan15_cnt)
#define MQM_EPEG_DEQ_FB_NUM_CHAN15_CNT_OFS                                     \
  offsetof(mqm_block_regs_t, epeg_deq_fb_num_chan15_cnt)

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(mqm_block_regs_t) == 0x1bc8u,
               "mqm_block_regs_t size mismatch");
_Static_assert(MQM_INT_OFS == 0x000u, "MQM_INT_OFS");
_Static_assert(MQM_CRDT_INT0_OFS == 0x800u, "MQM_CRDT_INT0_OFS");
_Static_assert(MQM_SHAP_INT_OFS == 0x1000u, "MQM_SHAP_INT_OFS");
_Static_assert(MQM_QMU_INT0_OFS == 0x1800u, "MQM_QMU_INT0_OFS");
_Static_assert(MQM_EPEG_DEQ_FB_NUM_CHAN15_CNT_OFS == 0x1bc4u,
               "last reg offset");
#endif

#ifdef __cplusplus
}
#endif
extern mqm_block_regs_t mqm_reg;
#endif /* MQM_REGS_H */
