// Mudra Link IMU decoder (6-DoF: accel x/y/z + gyro x/y/z). Raw int16 LE x6 per sample on
// BLE char 0xfff5 (docs/MUDRA_LINK_SIGNAL_SPEC.md §5). ImuLayout is the SINGLE SWAP POINT:
// the macOS COMMAND-tag-0x70 variant (int32 x6 after a 5-byte header) is reachable via
// ImuLayout{bits_per_sample=32, header_bytes=5} -- routing COMMAND frames to it is issue #3.
#pragma once

#include "mudraka/config.hpp"
#include "mudraka/decoder.hpp"

namespace mudraka {

struct ImuLayout {
  int bits_per_sample = 16;   // int16 LE on 0xfff5 (int32 LE on the macOS COMMAND path)
  int channels = 6;           // interleaved [ax, ay, az, gx, gy, gz]
  bool little_endian = true;
  int header_bytes = 0;       // 5 on the macOS COMMAND-tag-0x70 path
  int trailer_bytes = 0;      // IMU frames carry no device-clock trailer
};

class ImuDecoder : public IDecoder {
 public:
  explicit ImuDecoder(ImuLayout layout = {}) : layout_(layout) {}

  DecodeResult decode(const uint8_t* frame, std::size_t len, double recv_time,
                      SampleSink& sink) override;

  uint32_t channels() const override { return static_cast<uint32_t>(layout_.channels); }

  const ImuLayout& layout() const { return layout_; }

 private:
  ImuLayout layout_;
};

// StreamProfile preset for the IMU stream: 6 channels, ~100 Hz nominal, int16 counts.
// scale is 1.0 / unit "count": the layer-B conversion to m/s^2 (accel) / deg/s (gyro) is
// unverified, so the int32 counts stay the source of truth (see docs/CONTEXT.md).
StreamProfile imu_profile();

}  // namespace mudraka
