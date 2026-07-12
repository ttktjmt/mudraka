// IDecoder interface: device bytes -> int32 samples pushed to a sink. See docs/ARCHITECTURE.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "mudraka/sample_sink.hpp"

namespace mudraka {

enum class DecodeStatus {
  ok,
  malformed,  // frame did not conform to the layout; counted, not fatal
  partial,    // bytes held in the decoder carry buffer awaiting the next notification
};

// Trivially-copyable per-frame metadata, returned by value.
struct DecodeResult {
  uint32_t samples_written = 0;            // per channel, this frame
  std::optional<uint32_t> seq;             // device sequence number -- absent for Mudra SNC
  std::optional<uint32_t> device_time_us;  // Mudra SNC trailer (device-clock microseconds)
  DecodeStatus status = DecodeStatus::ok;
};

// Device-specific decode lives behind this interface; new devices = new IDecoder only.
struct IDecoder {
  virtual ~IDecoder() = default;

  // Decode one transport frame (one BLE notification payload) into `sink`.
  // `recv_time` is the host monotonic receive time, in seconds.
  virtual DecodeResult decode(const uint8_t* frame, std::size_t len, double recv_time,
                              SampleSink& sink) = 0;

  virtual uint32_t channels() const = 0;
};

// Read an unsigned integer of `bytes` (<= 4) width, little- or big-endian.
inline uint32_t read_uint(const uint8_t* p, int bytes, bool little) noexcept {
  uint32_t v = 0;
  if (little) {
    for (int i = 0; i < bytes; ++i) v |= static_cast<uint32_t>(p[i]) << (8 * i);
  } else {
    for (int i = 0; i < bytes; ++i) v = (v << 8) | p[i];
  }
  return v;
}

// Generic layout of an interleaved signed-integer frame: N samples of `channels`
// values, each `bits_per_sample` wide, optionally wrapped by a fixed header/trailer.
// Shared by every decoder whose transport is interleaved LE/BE ints (SNC, IMU).
struct FrameLayout {
  int bits_per_sample = 16;
  int channels = 1;
  bool little_endian = true;
  int header_bytes = 0;
  int trailer_bytes = 0;
};

// Decode the data region [header, len - trailer) of `frame` as interleaved signed
// ints into `sink`. Returns per-channel samples written, or -1 if `frame` does not
// conform to `layout` (caller maps -1 -> DecodeStatus::malformed). Header/trailer
// bytes are skipped, not interpreted -- their meaning belongs to the caller.
int decode_interleaved(const uint8_t* frame, std::size_t len, const FrameLayout& layout,
                       SampleSink& sink);

}  // namespace mudraka
