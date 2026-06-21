/* queue_management — slot_4 SC_METHOD：同拍执行一级调度再二级出队，更新出队计数。
 * 无参数；绑定 slot_4.pos()。
 */
void QMU::queue_management() {
}

/* schedule_level1 — 一级调度：CMDQ 严格优先，否则按 SP/RR 在 16 通道选 leaf。
 * 无参数；结果写入 lvl1_sched_pick_ / lvl1_sched_valid_。
 */
void QMU::schedule_level1() {
}

/* schedule_level2 — 二级出队：BPS/BD/PPS 预扣、计数递减，经 TLM 发往 VPE。
 * 无参数；依赖 schedule_level1 选中的 lvl1_sched_pick_。
 */
void QMU::schedule_level2() {
/*
 * crs_generation — slot_16 SC_METHOD：RR 扫 CRS、消费 credit_generator，分送 BPS/PPS 请求。
 * 无参数；填充 QueueData 的 vf/vm/vmg 映射与 crs 状态。
 */
void QMU::crs_generation() {
}

/* update_ep4_feedback_path_empty — 刷新 afifo_empty[1]（EP4 afifo 与 sync fifo 皆空为 true）。
 * 无参数。
 */
void QMU::update_ep4_feedback_path_empty() {
}

/* drain_ep4_afifo_to_sync_fifo — 将 EP4 CDC AFIFO 头项搬入同步 FIFO（每拍最多 1 条）。
 * 返回：成功搬移为 true。
 */
bool QMU::drain_ep4_afifo_to_sync_fifo() {
}

/* update_ep4_afifo — EP4 TLM 写侧：将反馈载荷写入 ep4_fb_afifo（CDC 入口）。
 * 参数：fb_data — EP4 反馈（len/leaf/chan/recircle 等）。
 * 返回：写入成功为 true，满则 false。
 */
bool QMU::update_ep4_afifo(FeedbackPayload &fb_data) {
}

/* flow_calibration — slot_4 流量校准：afifo→fifo 搬移，读 1 条反馈并修正信用/BD。
 * 无参数；绑定 slot_4.pos()，对应文档 §2.4.1.5 pkt_len_calibration。
 */
void QMU::flow_calibration() {
}

/* chan_management — 每 clk 刷新通道 BD 阈值与流控状态。
 * 无参数；内部调用 update_flow_control()。
 */
void QMU::chan_management() {
}

/* local_to_global_qid — 按 qtype 与 VF 全局映射将 local qid 转为全局 qid。
 * 参数：local_qid — 本地队列号；func_id — VF 号；qtype — 队列类型（BNIC/RNIC/CB）。
 */
sc_dt::sc_uint<32> QMU::local_to_global_qid(sc_dt::sc_uint<16> local_qid,
}

/* update_credit_balance — EP4 包长校准：bps_crbal_table -= (actual_len - 出队预扣值)。
 * 参数：leaf_id — 目标 leaf；actual_len — EP4 实测包长；chan_id — 用于查预扣值。
 */
void QMU::update_credit_balance(sc_dt::sc_uint<16> leaf_id,
}

/* apply_bps_credit_to_surplus_table — BPS 授权字节回灌 bps_crbal_table_ram（带上限裁剪）。
 * 参数：bps_qd — BPS 授权返回 QueueData（含 bps_grant_bytes）。
 */
void QMU::apply_bps_credit_to_surplus_table(const QueueData &bps_qd) {
}

/* apply_pps_credit_surplus — PPS 授权令牌回灌 pps_surplus（加 pps_token_add，带上限）。
 * 参数：pps_qd — PPS 授权返回 QueueData。
 */
void QMU::apply_pps_credit_surplus(const QueueData &pps_qd) {
}

/* leaf_crs_queue_depth — 计算 leaf CRS 用的队列深度（在途 + pending）。
 * 参数：leaf_id — leaf 索引。
 */
sc_dt::sc_uint<28> QMU::leaf_crs_queue_depth(sc_dt::sc_uint<16> leaf_id) const {
}

/* update_bps_crs_for_leaf — 按 empty/rel/abs 三阈值与队列深度更新 leaf 的 BPS CRS 状态。
 * 参数：leaf_id — 待更新 leaf 索引。
 */
void QMU::update_bps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id) {
}

/* pps_crs_for_leaf — PPS CRS 迟滞判定：BPS OFF 时跟随 OFF，否则比较 pps_surplus 与 FSM 阈值。
 * 参数：leaf_id — leaf 索引。
 */
CRC_SPACE::CrsStatus QMU::pps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id) const {
}

/* sync_chan_bd_threshold_from_regs — 从 private_bd_num_set_* 寄存器刷新 chan_bd_threshold[]。
 * 无参数。
 */
void QMU::sync_chan_bd_threshold_from_regs() {
}

/* refresh_qmu_fifo_status — 刷新 qmu_fifo_status 中 host/EP4 AFIFO 空满与背压位。
 * 无参数。
 */
void QMU::refresh_qmu_fifo_status() {
}

/* update_flow_control — 比较 chan_bd_usage 与阈值，更新各通道 chan_flow_control[]。
 * 无参数；受 chan_bd_fc_en 使能控制。
 */
void QMU::update_flow_control() {
