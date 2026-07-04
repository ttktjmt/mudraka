// Frequency-domain view: the radix-2 FFT resolves a known tone to the right bin with
// the right amplitude, and the opt-in stream path returns it end-to-end.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "mudraka/mudra_decoder.hpp"
#include "mudraka/spectrum.hpp"
#include "mudraka/stream.hpp"

using namespace mudraka;

namespace {
constexpr double kPi = 3.14159265358979323846;

// Argmax over a bin vector.
uint32_t peak_bin(const std::vector<float>& v) {
  uint32_t k = 0;
  for (uint32_t i = 1; i < v.size(); ++i)
    if (v[i] > v[k]) k = i;
  return k;
}

// Encode `samples` int16 3-channel frames into one SNC notification (LE interleaved +
// 4-byte µs trailer) matching MudraDecoder's layout.
std::vector<uint8_t> make_frame(const std::vector<std::array<int16_t, 3>>& samples,
                                uint32_t dev_us) {
  std::vector<uint8_t> f;
  for (const auto& s : samples)
    for (int c = 0; c < 3; ++c) {
      f.push_back(static_cast<uint8_t>(s[c] & 0xff));
      f.push_back(static_cast<uint8_t>((s[c] >> 8) & 0xff));
    }
  for (int b = 0; b < 4; ++b) f.push_back(static_cast<uint8_t>((dev_us >> (8 * b)) & 0xff));
  return f;
}
}  // namespace

TEST_CASE("radix-2 FFT resolves a pure tone to the correct bin and amplitude") {
  SpectrumConfig cfg;
  cfg.enabled = true;
  cfg.window_len = 512;
  cfg.window = WindowFn::none;             // rectangular: exact amplitude for a coherent tone
  cfg.output = SpectrumOutput::magnitude;
  cfg.in_microvolts = false;               // amplitude in counts

  Spectrum sp(cfg, /*channels=*/1, /*scale=*/{1.0});
  REQUIRE(sp.enabled());
  REQUIRE(sp.window_len() == 512);
  REQUIRE(sp.bins() == 512 / 2 + 1);

  const uint32_t n = 512, k0 = 16;
  const double amp = 10000.0;
  std::vector<int32_t> in(n);
  for (uint32_t i = 0; i < n; ++i)
    in[i] = static_cast<int32_t>(std::lround(amp * std::cos(2.0 * kPi * k0 * i / n)));

  std::vector<float> out(sp.bins());
  const int32_t* in_rows[1] = {in.data()};
  float* out_rows[1] = {out.data()};
  sp.compute(in_rows, out_rows);

  CHECK(peak_bin(out) == k0);
  CHECK(out[k0] == doctest::Approx(amp).epsilon(0.01));  // one-sided amplitude ~= A
  CHECK(out[k0 + 4] < amp * 0.05);                       // little leakage off-peak
}

TEST_CASE("window_len is rounded down to a power of two; sub-2 disables") {
  SpectrumConfig cfg;
  cfg.enabled = true;
  cfg.window_len = 1000;  // -> 512
  Spectrum sp(cfg, 1, {1.0});
  CHECK(sp.enabled());
  CHECK(sp.window_len() == 512);

  cfg.window_len = 1;  // -> disabled
  Spectrum sp2(cfg, 1, {1.0});
  CHECK_FALSE(sp2.enabled());
}

TEST_CASE("disabled by default: no spectrum, bins() == 0") {
  MudrakaConfig cfg;  // spectrum.enabled defaults false
  MudrakaStream stream(cfg, std::make_unique<MudraDecoder>());
  CHECK(stream.spectrum_bins() == 0);
  std::array<std::vector<float>, 3> buf;
  std::array<float*, 3> rows;
  for (int c = 0; c < 3; ++c) {
    buf[c].assign(4, 0.f);
    rows[c] = buf[c].data();
  }
  auto r = stream.spectrum(rows.data());
  CHECK(r.bins == 0);
}

TEST_CASE("opt-in stream path resolves an injected tone end-to-end") {
  const double rate = 834.0, f0 = 100.0, amp = 10000.0;
  MudrakaConfig cfg;
  cfg.profile.nominal_rate_hz = rate;
  cfg.spectrum.enabled = true;
  cfg.spectrum.window_len = 512;
  cfg.spectrum.window = WindowFn::hann;
  cfg.spectrum.in_microvolts = false;
  MudrakaStream stream(cfg, std::make_unique<MudraDecoder>());

  const uint32_t frames = 60, per = 18;  // 1080 samples > 512 window
  uint64_t idx = 0;
  for (uint32_t fr = 0; fr < frames; ++fr) {
    std::vector<std::array<int16_t, 3>> block;
    for (uint32_t j = 0; j < per; ++j, ++idx) {
      const auto v =
          static_cast<int16_t>(std::lround(amp * std::sin(2.0 * kPi * f0 * idx / rate)));
      block.push_back({v, v, v});
    }
    const auto frame = make_frame(block, static_cast<uint32_t>(idx * 1e6 / rate));
    auto dr = stream.feed(frame.data(), frame.size(), fr / 30.0);
    REQUIRE(dr.status == DecodeStatus::ok);
  }

  const uint32_t bins = stream.spectrum_bins();
  REQUIRE(bins == 512 / 2 + 1);
  std::array<std::vector<float>, 3> buf;
  std::array<float*, 3> rows;
  for (int c = 0; c < 3; ++c) {
    buf[c].assign(bins, 0.f);
    rows[c] = buf[c].data();
  }
  auto r = stream.spectrum(rows.data());
  CHECK(r.bins == bins);
  CHECK(r.rate_hz == doctest::Approx(rate));
  CHECK(r.bin_hz == doctest::Approx(rate / 512.0));

  const uint32_t expected = static_cast<uint32_t>(std::lround(f0 / r.bin_hz));  // ~61
  const uint32_t got = peak_bin(buf[0]);
  CHECK(got >= expected - 1);
  CHECK(got <= expected + 1);
}
