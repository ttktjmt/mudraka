// Decodes the Mudra Link IMU byte examples from docs/MUDRA_LINK_SIGNAL_SPEC.md §5,
// covering the 0xfff5 int16 path, concatenated samples, the macOS COMMAND int32 path,
// and end-to-end flow through MudrakaStream with the imu_profile() preset.
#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <vector>

#include "mudraka/imu_decoder.hpp"
#include "mudraka/stream.hpp"

namespace {

struct CaptureSink final : mudraka::SampleSink {
  int ch;
  std::vector<int32_t> data;  // flat, `ch` values per sample
  explicit CaptureSink(int c) : ch(c) {}
  void push(const int32_t* s) override {
    for (int c = 0; c < ch; ++c) data.push_back(s[c]);
  }
  std::size_t samples() const { return data.size() / ch; }
};

}  // namespace

TEST_CASE("ImuDecoder decodes the int16 example (spec §5.2)") {
  // e8 03 00 fe 40 1f 00 00 00 00 00 00 -> ax=1000 ay=-512 az=8000 gx=gy=gz=0
  const uint8_t frame[12] = {0xe8, 0x03, 0x00, 0xfe, 0x40, 0x1f, 0, 0, 0, 0, 0, 0};
  mudraka::ImuDecoder dec;  // default ImuLayout: int16, 6ch, no header/trailer
  CHECK(dec.channels() == 6);
  CaptureSink sink(6);
  const auto r = dec.decode(frame, sizeof(frame), 0.0, sink);
  REQUIRE(r.status == mudraka::DecodeStatus::ok);
  CHECK(r.samples_written == 1);
  CHECK_FALSE(r.device_time_us.has_value());  // IMU carries no device-clock trailer
  REQUIRE(sink.data.size() == 6);
  CHECK(sink.data[0] == 1000);
  CHECK(sink.data[1] == -512);
  CHECK(sink.data[2] == 8000);
  CHECK(sink.data[3] == 0);
}

TEST_CASE("ImuDecoder decodes concatenated samples (spec §5.2)") {
  const uint8_t frame[24] = {0xe8, 0x03, 0x00, 0xfe, 0x40, 0x1f, 0, 0, 0, 0, 0, 0,
                             0xf0, 0x03, 0x10, 0xfe, 0x38, 0x1f, 2, 0, 1, 0, 0, 0};
  mudraka::ImuDecoder dec;
  CaptureSink sink(6);
  const auto r = dec.decode(frame, sizeof(frame), 0.0, sink);
  REQUIRE(r.status == mudraka::DecodeStatus::ok);
  CHECK(r.samples_written == 2);
  CHECK(sink.data[6] == 1008);  // sample #2 ax
  CHECK(sink.data[7] == -496);  // ay
  CHECK(sink.data[8] == 7992);  // az
  CHECK(sink.data[9] == 2);     // gx
}

TEST_CASE("ImuDecoder decodes the macOS COMMAND int32 path (spec §5.3)") {
  // tag 0x70 + 4 header bytes, then int32 LE x6.
  const uint8_t frame[29] = {0x70, 0, 0, 0, 0,                    // 5-byte header
                             0xe8, 0x03, 0x00, 0x00,              // ax = 1000
                             0x00, 0xfe, 0xff, 0xff,              // ay = -512
                             0x40, 0x1f, 0x00, 0x00,              // az = 8000
                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}; // gx gy gz = 0
  mudraka::ImuDecoder dec(mudraka::ImuLayout{/*bits*/ 32, /*ch*/ 6, /*le*/ true,
                                             /*header*/ 5, /*trailer*/ 0});
  CaptureSink sink(6);
  const auto r = dec.decode(frame, sizeof(frame), 0.0, sink);
  REQUIRE(r.status == mudraka::DecodeStatus::ok);
  CHECK(r.samples_written == 1);
  CHECK(sink.data[0] == 1000);
  CHECK(sink.data[1] == -512);
  CHECK(sink.data[2] == 8000);
}

TEST_CASE("ImuDecoder rejects malformed frames") {
  mudraka::ImuDecoder dec;
  CaptureSink sink(6);
  const uint8_t junk[11] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};  // not a multiple of 12
  const auto r = dec.decode(junk, sizeof(junk), 0.0, sink);
  CHECK(r.status == mudraka::DecodeStatus::malformed);
  CHECK(r.samples_written == 0);
  CHECK(sink.samples() == 0);
}

TEST_CASE("IMU stream: imu_profile() + ImuDecoder flows end to end") {
  mudraka::MudrakaConfig cfg;
  cfg.profile = mudraka::imu_profile();
  cfg.ring_seconds = 2;
  REQUIRE(cfg.profile.channels == 6);
  mudraka::MudrakaStream stream(cfg, std::make_unique<mudraka::ImuDecoder>());

  const uint8_t frame[12] = {0xe8, 0x03, 0x00, 0xfe, 0x40, 0x1f, 0, 0, 0, 0, 0, 0};
  CHECK(stream.feed(frame, sizeof(frame), 1.0).samples_written == 1);
  CHECK(stream.head() == 1);

  std::vector<std::vector<int32_t>> cols(6, std::vector<int32_t>(1));
  std::vector<int32_t*> rows(6);
  for (int c = 0; c < 6; ++c) rows[c] = cols[c].data();
  const auto pr = stream.latest(rows.data(), 1);
  CHECK(pr.written == 1);
  CHECK(cols[0][0] == 1000);
  CHECK(cols[2][0] == 8000);
}
