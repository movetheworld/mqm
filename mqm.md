# Cronus MQM 代码功能验证清单
## 一、核心调度功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| SCH-001 | 支持4级调度（VMG->VM->VF->LEAF） | 层级关系：VMG→VM→VF→LEAF |
| SCH-002 | VMG级调度节点限制 | 最大4个（VMG ≤4） |
| SCH-003 | VM级调度节点限制 | 最大1024个（VM ≤1024）或TC ≤36（4*(8+1)） |
| SCH-004 | VF级调度节点限制 | 最大1024个（VF ≤1024）或TC ≤36（4*(8+1)） |
| SCH-005 | LEAF级（VF+UP）调度节点限制 | 最大8192个（VF+UP ≤8192） |
| SCH-006 | 16个业务channel调度 | 按SP+RR策略调度，每轮输出1个chan id |
| SCH-007 | channel反压机制 | chan BD占用达反压门限时，暂停参与出队调度 |
| SCH-008 | CmdQ独立调度 | CmdQ占用独立ichan，SP高优先级，不受EPEG BD流控 |
| SCH-009 | VMG级调度策略 | 带宽控制+shaping C桶内节点RR调度 |
| SCH-010 | VM/TC级调度策略 | 确保带宽+额外带宽控制；C桶（高优先级）+E桶（低优先级）SP+WFQ；CE桶内WFQ（权重1~255） |
| SCH-011 | VF/TC级调度策略 | 同VM/TC级（确保带宽+额外带宽，C/E桶SP+WFQ，CE桶WFQ权重1~255） |
| SCH-012 | VF+UP级调度策略 | 同VM/TC级（确保带宽+额外带宽，C/E桶SP+WFQ，CE桶WFQ权重1~255） |

## 二、流量整形功能（BPS模式）
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| SHAP-BPS-001 | VMG级BPS整形 | 步长1Mbps，范围1Mbps~800Gbps |
| SHAP-BPS-002 | VM/TC级BPS整形 | 步长1Mbps，范围1Mbps~800Gbps |
| SHAP-BPS-003 | VF/TC级BPS整形 | 步长1Mbps，范围1Mbps~800Gbps |
| SHAP-BPS-004 | VF+UP级BPS整形 | 步长1Mbps，范围1Mbps~800Gbps |
| SHAP-BPS-005 | BPS精度保障 | 整形桶含整数+小数部分，小数位宽≥24bit，误差≤10⁻⁸ |
| SHAP-BPS-006 | 授权下发机制 | 每16个时钟周期生成1个授权，按VMG→VM→VF→LEAF逐级下发 |

## 三、流量整形功能（PPS模式）
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| SHAP-PPS-001 | VM/TC级PPS整形 | 步长100pps，范围100pps~330Mpps，单桶 |
| SHAP-PPS-002 | VF+UP级PPS整形 | 步长100pps，范围100pps~330Mpps，单桶 |
| SHAP-PPS-003 | PPS精度保障 | 小数位宽≥24bit，误差≤10⁻⁸ |

## 四、队列管理功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| QUEUE-001 | Doorbell缓存与跨时钟域转换 | 支持VPE/EP4/EPEG接口时钟域→MQM 1350MHz时钟域 |
| QUEUE-002 | 入队判决机制 | 基于BPS授权盈余桶，盈余为正则入队；否则等待授权回正 |
| QUEUE-003 | LEAF→chan ID映射 | 入队时通过LeafID查询chan id，加入对应链表 |
| QUEUE-004 | 两级链表管理 | VF级（一级链表）+ QID级（二级链表） |
| QUEUE-005 | 出队调度速率 | 最快4拍/个doorbell输出 |
| QUEUE-006 | BNIC QID队列限制 | 最大16K队列；每个Q db数量≤2¹⁶-1；每个LEAF支持Q数量≤256 |
| QUEUE-007 | RNIC QID队列限制 | 模式1：128K（Q数量≤128K，每个Q db≤2¹⁰-1）+128K（callback Q）；模式2：256K+256K（可通过寄存器选择） |
| QUEUE-008 | Global QID映射规则 | RNIC：0~256K-1；callback：256K~512K-1；BNIC：512K~528K-1（禁止交叉leaf_id） |
| QUEUE-009 | FLR功能支持 | 1024个VF可独立配置FLR，开启后不受QoS限速 |

## 五、反馈校准功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| CALIB-001 | 真实包长校准 | 接收EP4反馈真实包长，对授权盈余桶“多退少补” |
| CALIB-002 | 包长预扣配置 | 按业务通道ichan配置预扣值 |
| CALIB-003 | 真实BD数量校准 | 接收EPEG反馈真实BD数量，完成BD资源统计校准与释放 |
| CALIB-004 | BD预扣配置 | 按业务通道ichan配置预扣值 |

## 六、授权与CRS管理功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| CRDT-001 | 授权盈余桶维护 | 动态更新桶深，向BPS_CRDT_SHAP申请/关停授权 |
| CRDT-002 | CRS状态机 | 支持ON/OFF状态；门限：Back_off_TH、Back_log_off_TH、Empty_Credit_TH |
| CRDT-003 | 重复CRS过滤 | 过滤同一队列重复CRS请求，避免FIFO溢出 |
| CRDT-004 | 授权流挂接 | 基于LEAF→VF→VM→VMG映射关系，整形桶与挂接关系一一对应 |
| CRDT-005 | 授权暂停机制 | CRS=OFF时，停止发放授权并从WFQ链表剔除对应层级ID |

## 七、配置管理功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| CFG-001 | APB总线对接 | 支持寄存器地址分段控制，配置/监测内部模块 |
| CFG-002 | RAM初始化与配置 | 支持内部所有RAM的初始化、配置及状态监测 |
| CFG-003 | 静态配置项 | 共享缓存空间、chan独享缓存、chan BD预扣值、LEAF→chan映射表（不支持动态变更） |
| CFG-004 | 动态配置项 | chan包长预扣值、VM→VMG挂接、LEAF→VM挂接、各级BPS/PPS整形参数（支持动态调整） |
| CFG-005 | 间接访问机制 | 支持RAM表项（挂接表、映射表）间接读写，含超时处理（轮询10次） |

## 八、接口与数据处理功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| IF-001 | VPE Doorbell聚合 | 最大支持65536个聚合，输入性能330Mpps（Host+AP） |
| IF-002 | MQM Doorbell输出 | 每次输出1个db，输出性能330Mpps（Host+AP） |
| IF-003 | Local→Global QID转换 | BNIC：global_qid=local_qid+256K；RNIC/callback：查询func_id→global_base映射 |
| IF-004 | Global→Local QID还原 | 输出时查询映射表，还原local_qid给HOST |
| IF-005 | EP4反馈接口 | 接收包长、LEAF ID、CHAN ID、recircle指示（跨时钟域处理） |
| IF-006 | EPEG反馈接口 | 接收BD入队/出队反馈（跨时钟域处理） |
| IF-007 | VPE反馈接口 | 支持VPE反馈DB进行BD回收 |
| IF-008 | RDMA队列映射 | 支持RDMA队列号映射与反映射 |

## 九、性能与速率功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| PERF-001 | 系统主频 | 1350MHz |
| PERF-002 | VPE PPS性能 | 设计性能335Mpps（需求330Mpps） |
| PERF-003 | BPS范围 | 1Mbps~800Gbps（授权价值≥1185B时满足） |
| PERF-004 | 调度扫描周期 | VMG：40ns（40cycle）；VM：5000ns；LEAF：33000ns |
| PERF-005 | CmdQ配置限制 | 数量≤2048，每个Q db数量≤2¹⁶；默认leaf_id=8176（可配置） |

## 十、异常与中断功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| ERR-001 | ECC错误处理 | 1bit错误：warning告警；2bit错误：fatal中断 |
| ERR-002 | FIFO异常处理 | 支持afifo/ram underflow/overflow中断上报与寄存器记录 |
| ERR-003 | 配置异常检测 | 整形参数、挂接关系、权重配置错误中断上报 |
| ERR-004 | 间接访问超时处理 | 写indrect_clr=1强制状态机复位 |
| ERR-005 | 中断按子模块查询 | 支持按QMU/BPS_CRDT_SHAP/PPS_CRDT_SHAP查询中断 |

## 十一、特殊功能
| 功能点ID | 功能描述 | 关键参数/约束 |
|----------|----------|---------------|
| SPECIAL-001 | CmdQ独立leaf_id | 仅CmdQ可占用配置的leaf_id，非CmdQ禁止使用 |
| SPECIAL-002 | CmdQ免BD预扣 | 支持CmdQ不做BD预扣处理 |
| SPECIAL-003 | 带宽测量统计 | 提供关键状态、带宽统计功能 |
| SPECIAL-004 | 业务通道流控 | 支持按ichan做flow control |

---

## 验证说明
1. 功能点按「模块分类+ID唯一标识」设计，便于代码验证时逐点勾选核对；
2. 关键参数/约束直接取自文档，是验证核心依据（如数值范围、速率要求、映射规则）；
3. 覆盖文档中所有明确功能（含编号CRON-XXX、未编号隐含功能），无遗漏；
4. 可根据验证场景扩展：如新增「是否通过」「测试用例ID」列，或按子模块拆分验证清单。