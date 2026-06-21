sc_dt::sc_uint<32> QMU::local_to_global_qid(sc_dt::sc_uint<16> local_qid,
                                            sc_dt::sc_uint<16> func_id,
                                            sc_dt::sc_uint<4> qtype) {
  const uint32_t vf_ix =
      static_cast<uint32_t>(func_id.to_uint()) % MAX_VFS;
  uint32_t gbase = 0u, gsz = 0u;
  mqm_sched_ram_read_vf_global_qid_map(vf_ix, &gbase, &gsz);
  const uint32_t lq = static_cast<uint32_t>(local_qid.to_uint());
  // mqm.md：RNIC/Callback 可走 per-VF global_base/global_size；BNIC 维持固定偏移模型。
  switch (qtype) {
  case 0:
    return local_qid + QID_GLOBAL_BASE_BNIC;

  case 1:
    if (gsz > 0u && lq < gsz)
      return sc_dt::sc_uint<32>(gbase + lq);
    return local_qid;

  case 2:
    if (gsz > 0u && lq < gsz)
      return sc_dt::sc_uint<32>(gbase + lq);
    return local_qid + QID_GLOBAL_BASE_CALLBACK;

  default:
    return local_qid;
  }
}
