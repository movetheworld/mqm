void QMU::update_credit_balance(sc_dt::sc_uint<16> leaf_id,
                                sc_dt::sc_uint<16> actual_len,
                                unsigned chan_id) {
  if (leaf_id >= MAX_LEAFS) {
    return;
  }

  const sc_dt::sc_uint<16> pre =
      (chan_id < NUM_CHANNELS) ? credit_predec_for_chan(chan_id)
                               : sc_dt::sc_uint<16>(0);
  const int32_t delta = static_cast<int32_t>(actual_len.to_uint()) -
                        static_cast<int32_t>(pre.to_uint());
  int64_t bal = static_cast<int64_t>(bps_crbal_table_ram[leaf_id].to_uint());
  bal -= static_cast<int64_t>(delta);
  if (bal < 0) {
    bal = 0;
  }
  if (bal > static_cast<int64_t>(0x3fffffff)) {
    bal = static_cast<int64_t>(0x3fffffff);
  }
  bps_crbal_table_ram[leaf_id] = sc_dt::sc_uint<30>(static_cast<uint32_t>(bal));
}
