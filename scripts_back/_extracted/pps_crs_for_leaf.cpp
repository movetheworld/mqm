CRC_SPACE::CrsStatus QMU::pps_crs_for_leaf(sc_dt::sc_uint<16> leaf_id) const {
  const unsigned lf = static_cast<unsigned>(leaf_id) % MAX_LEAFS;
  const bool pps_sys_on = ((mqm_reg.pps_shap_sys >> 31) & 1u) != 0u;

  if (!pps_sys_on) {
    return crs_status[lf];
  }
  /* BPS 已 OFF 时 PPS 不独立 ON，保持双开授权请求一致。 */
  if (crs_status[lf] == CRC_SPACE::CrsStatus::CRS_OFF) {
    return CRC_SPACE::CrsStatus::CRS_OFF;
  }

  const uint32_t th = mqm_reg.pps_crs_fsm_th;
  uint32_t off_w = (th >> 16) & 0xffffu;
  uint32_t on_w = th & 0xffffu;
  if (off_w == 0u) {
    off_w = 0xffffu;
  }
  if (on_w >= off_w) {
    on_w = (off_w > 1u) ? (off_w - 1u) : 0u;
  }
  const uint32_t s = static_cast<uint32_t>(pps_surplus[lf].to_uint());
  if (s >= off_w) {
    return CRC_SPACE::CrsStatus::CRS_OFF;
  }
  if (s <= on_w) {
    return CRC_SPACE::CrsStatus::CRS_ON;
  }
  return crs_status[lf];
}
