#include "mudraka/imu_decoder.hpp"

namespace mudraka {

DecodeResult ImuDecoder::decode(const uint8_t* frame, std::size_t len, double /*recv_time*/,
                                SampleSink& sink) {
  DecodeResult r;
  const FrameLayout fl{layout_.bits_per_sample, layout_.channels, layout_.little_endian,
                       layout_.header_bytes, layout_.trailer_bytes};
  const int n = decode_interleaved(frame, len, fl, sink);
  if (n < 0) {
    r.status = DecodeStatus::malformed;
    return r;
  }
  r.samples_written = static_cast<uint32_t>(n);
  r.status = DecodeStatus::ok;
  return r;
}

StreamProfile imu_profile() {
  StreamProfile p;
  p.channels = 6;
  p.channel_names = {"accel_x", "accel_y", "accel_z", "gyro_x", "gyro_y", "gyro_z"};
  p.nominal_rate_hz = 100.0;  // SEED only; the regression governs at runtime
  p.sample_width_bits = 16;
  p.scale = {1.0, 1.0, 1.0, 1.0, 1.0, 1.0};  // counts are the source of truth (see header)
  p.unit = "count";
  return p;
}

}  // namespace mudraka
