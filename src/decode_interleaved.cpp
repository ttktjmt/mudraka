#include "mudraka/decoder.hpp"

namespace mudraka {
namespace {

// read_uint (in decoder.hpp) widened and sign-extended to int32.
inline int32_t read_sample(const uint8_t* p, int bytes, bool little) {
  uint32_t v = read_uint(p, bytes, little);
  const int bits = bytes * 8;
  if (bits < 32) {  // 32-bit is already full-width; 1u << 32 would be UB
    const uint32_t sign_bit = 1u << (bits - 1);
    if (v & sign_bit) v |= ~((1u << bits) - 1);  // sign-extend
  }
  return static_cast<int32_t>(v);
}

}  // namespace

int decode_interleaved(const uint8_t* frame, std::size_t len, const FrameLayout& layout,
                       SampleSink& sink) {
  const int ch = layout.channels;
  const int bps = layout.bits_per_sample / 8;  // bytes per channel-sample
  const int stride = ch * bps;                 // bytes per full sample (all channels)
  const std::size_t overhead =
      static_cast<std::size_t>(layout.header_bytes) + layout.trailer_bytes;

  if (stride <= 0 || len < overhead || (len - overhead) % stride != 0) return -1;

  const std::size_t data_len = len - overhead;
  const int n = static_cast<int>(data_len / stride);
  const uint8_t* data = frame + layout.header_bytes;

  // Decode interleaved samples; reuse a small stack buffer (channels is tiny).
  int32_t sample[16];
  const int nch = ch <= 16 ? ch : 16;
  for (int s = 0; s < n; ++s) {
    const uint8_t* base = data + static_cast<std::size_t>(s) * stride;
    for (int c = 0; c < nch; ++c) {
      sample[c] = read_sample(base + c * bps, bps, layout.little_endian);
    }
    sink.push(sample);
  }
  return n;
}

}  // namespace mudraka
