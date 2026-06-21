void QMU::update_bps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id) {
  leaf_id = leaf_id % MAX_LEAFS;

  const uint32_t empty_credit_threshold = mqm_reg.crs_empty_threshold;
  const uint32_t back_log_off_th = mqm_reg.crs_rel_off_th;
  const uint32_t back_off_th = mqm_reg.crs_abs_off_th;
  const sc_dt::sc_uint<28> queue_depth = leaf_crs_queue_depth(leaf_id);

  if (queue_depth == 0u) {
    if (bps_crbal_table_ram[leaf_id] >
        sc_dt::sc_uint<30>(empty_credit_threshold)) {
      crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_OFF;
    } else {
      crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_ON;
    }
    return;
  }

  const sc_dt::sc_uint<32> surplus_u32 =
      sc_dt::sc_uint<32>(bps_crbal_table_ram[leaf_id]);
  const sc_dt::sc_uint<32> depth_u32 = sc_dt::sc_uint<32>(queue_depth);
  if (surplus_u32 > depth_u32 + sc_dt::sc_uint<32>(back_log_off_th)) {
    crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_OFF;
    return;
  }

  if (bps_crbal_table_ram[leaf_id] > sc_dt::sc_uint<30>(back_off_th)) {
    crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_OFF;
  } else {
    crs_status[leaf_id] = CRC_SPACE::CrsStatus::CRS_ON;
  }
}
