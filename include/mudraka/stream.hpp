// Top-level public object: the single ingress (feed) and egress (pull/envelope/stats).
// Owns the decoder, ring, and clock. See docs/PUBLIC_API.md and docs/ARCHITECTURE.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "mudraka/clock_model.hpp"
#include "mudraka/config.hpp"
#include "mudraka/decoder.hpp"
#include "mudraka/diagnostics.hpp"
#include "mudraka/ring_buffer.hpp"
#include "mudraka/spectrum.hpp"

namespace mudraka {

// Strict SPSC: one producer thread calls feed(); one consumer thread calls
// pull()/envelope()/stats(). mudraka spawns no threads. Not reentrant.
class MudrakaStream {
 public:
  MudrakaStream(MudrakaConfig config, std::unique_ptr<IDecoder> decoder);

  // --- ingress (producer thread): one BLE notification per call ---
  DecodeResult feed(const uint8_t* frame, std::size_t len, double recv_time);

  // --- egress (consumer thread) ---
  struct PullResult {
    uint64_t written;
    uint64_t next_cursor;
    uint64_t lost;
  };
  // Drain new samples since `cursor` into caller-provided per-channel buffers.
  PullResult pull(uint64_t cursor, int32_t* const* dst, uint64_t max);

  // Latest-N helper over the primitive.
  PullResult latest(int32_t* const* dst, uint64_t n);

  // µV views: same as pull/latest but written as float `count * scale[c]` (the derived
  // physical-unit view). int32 counts remain the source of truth; scale comes from
  // StreamProfile.scale (µV/count). Channels beyond the configured scale use gain 1.0.
  PullResult pull_uv(uint64_t cursor, float* const* dst, uint64_t max);
  PullResult latest_uv(float* const* dst, uint64_t n);

  // Min/max decimation over absolute [from, to) into `buckets` per-channel buckets.
  uint32_t envelope(uint64_t from, uint64_t to, uint32_t buckets, int32_t* const* mins,
                    int32_t* const* maxs);

  // As envelope(), but buckets are float µV (count * scale[c]).
  uint32_t envelope_uv(uint64_t from, uint64_t to, uint32_t buckets, float* const* mins,
                       float* const* maxs);

  // --- frequency-domain view (consumer thread; opt-in via MudrakaConfig::spectrum) ---
  struct SpectrumResult {
    uint32_t bins;     // one-sided bins written per channel (0 = disabled / not enough samples)
    double rate_hz;    // effective sample rate used for the frequency axis
    double bin_hz;     // bin spacing: bin k is centered at k * bin_hz
  };
  // On-demand: transform the newest `window_len` samples per channel into `out`
  // (caller-provided, per-channel, each at least spectrum_bins() floats). Reads the
  // ring like latest(); computes nothing until called. Returns bins==0 (and writes
  // nothing) if spectrum is disabled or fewer than window_len samples exist yet.
  SpectrumResult spectrum(float* const* out);
  // Bins the caller must allocate per channel (window_len/2 + 1), or 0 if disabled.
  uint32_t spectrum_bins() const { return spectrum_ ? spectrum_->bins() : 0; }

  Stats stats() const;
  uint64_t head() const { return ring_.total_written(); }
  uint32_t channels() const { return config_.profile.channels; }
  const MudrakaConfig& config() const { return config_; }
  // Effective sample rate (Hz): ClockModel regression when drift-correcting, else nominal.
  double estimated_rate_hz() const { return clock_.estimated_rate_hz(); }

  // Derived host-clock timestamp (seconds) for an absolute sample index.
  double timestamp(uint64_t sample_index) const { return clock_.timestamp(sample_index); }

 private:
  MudrakaConfig config_;
  std::unique_ptr<IDecoder> decoder_;
  RingBuffer ring_;
  ClockModel clock_;
  Stats stats_;
  bool have_last_dt_ = false;
  uint32_t last_device_time_us_ = 0;
  std::unique_ptr<Spectrum> spectrum_;         // null unless config.spectrum.enabled
  std::vector<int32_t> spec_scratch_;          // consumer-thread window buffer (channels * window_len)
  std::vector<int32_t*> spec_rows_;            // per-channel row pointers into spec_scratch_
  std::vector<double> scale_uv_;               // per-channel µV/count gain, length == channels
};

}  // namespace mudraka
