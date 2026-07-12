#include "mudraka/mudra_decoder.hpp"

namespace mudraka {

DecodeResult MudraDecoder::decode(const uint8_t* frame, std::size_t len, double /*recv_time*/,
                                  SampleSink& sink) {
  DecodeResult r;
  const FrameLayout fl{layout_.bits_per_sample, layout_.channels, layout_.little_endian,
                       layout_.header_bytes, layout_.trailer_bytes};
  const int n = decode_interleaved(frame, len, fl, sink);
  if (n < 0) {
    r.status = DecodeStatus::malformed;
    return r;
  }

  if (layout_.trailer_bytes > 0) {
    const std::size_t data_len =
        len - static_cast<std::size_t>(layout_.header_bytes) - layout_.trailer_bytes;
    const uint8_t* tail = frame + layout_.header_bytes + data_len;
    const int tb = layout_.trailer_bytes >= 4 ? 4 : layout_.trailer_bytes;
    r.device_time_us = read_uint(tail, tb, layout_.little_endian);
  }
  r.samples_written = static_cast<uint32_t>(n);
  r.status = DecodeStatus::ok;
  return r;
}

}  // namespace mudraka
