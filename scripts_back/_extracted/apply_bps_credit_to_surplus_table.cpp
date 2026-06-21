void QMU::apply_bps_credit_to_surplus_table(const QueueData &bps_qd) {
  if ((mqm_reg.crdt_en & 1u) == 0u) {
    return;
  }
  const sc_dt::sc_uint<16> lf =
      make_leaf_id(bps_qd.func_id, bps_qd.up) % MAX_LEAFS;
  uint32_t add_u = bps_qd.bps_grant_bytes.to_uint();
  if (add_u == 0u) {
    add_u = mqm_reg.credit_init_value;
    if (add_u == 0u) {
      add_u = 0x5dcu;
    }
  }
    if ((mqm_reg.crdt_en & 1u) != 0u) {
      uint32_t gv = mqm_reg.credit_init_value;
      if (gv == 0u) {
        gv = 0x5dcu;
      }
      qd.bps_grant_bytes = sc_dt::sc_uint<30>(gv);
      credit_status.nb_write(qd);
