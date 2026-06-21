sc_dt::sc_uint<28> QMU::leaf_crs_queue_depth(sc_dt::sc_uint<16> leaf_id) const {
  leaf_id = leaf_id % MAX_LEAFS;
  return leaf_pkt_cnt_ram[leaf_id] + leaf_pending_pkt_cnt_ram[leaf_id];
}
