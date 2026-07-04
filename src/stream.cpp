#include "mudraka/stream.hpp"

#include <algorithm>

namespace mudraka {
namespace {

// Internal sink: forwards decoded samples straight into the ring (zero-copy).
struct RingSink final : SampleSink {
  explicit RingSink(RingBuffer& r) : ring(r) {}
  void push(const int32_t* sample) override { ring.push(sample); }
  RingBuffer& ring;
};

uint64_t ring_capacity(const MudrakaConfig& cfg) {
  const double cap = cfg.profile.nominal_rate_hz * static_cast<double>(cfg.ring_seconds);
  return cap < 1.0 ? 1 : static_cast<uint64_t>(cap);
}

}  // namespace

MudrakaStream::MudrakaStream(MudrakaConfig config, std::unique_ptr<IDecoder> decoder)
    : config_(std::move(config)),
      decoder_(std::move(decoder)),
      ring_(config_.profile.channels, ring_capacity(config_)),
      clock_(config_.profile.nominal_rate_hz, config_.enable_drift_correction) {
  // Per-channel µV/count gain for the float views; pad short/absent scale with 1.0.
  scale_uv_.assign(config_.profile.channels, 1.0);
  for (std::size_t c = 0; c < scale_uv_.size() && c < config_.profile.scale.size(); ++c) {
    scale_uv_[c] = config_.profile.scale[c];
  }
  if (config_.spectrum.enabled) {
    auto sp = std::make_unique<Spectrum>(config_.spectrum, config_.profile.channels,
                                         config_.profile.scale);
    if (sp->enabled()) {
      const std::size_t ch = config_.profile.channels;
      const std::size_t n = sp->window_len();
      spec_scratch_.assign(ch * n, 0);
      spec_rows_.resize(ch);
      for (std::size_t c = 0; c < ch; ++c) spec_rows_[c] = spec_scratch_.data() + c * n;
      spectrum_ = std::move(sp);
    }
  }
}

DecodeResult MudrakaStream::feed(const uint8_t* frame, std::size_t len, double recv_time) {
  RingSink sink(ring_);
  const DecodeResult r = decoder_->decode(frame, len, recv_time, sink);

  if (r.status == DecodeStatus::malformed) {
    ++stats_.malformed_frames;
    return r;
  }
  if (r.samples_written > 0) {
    // Anchor/observe with the index of this frame's last sample.
    clock_.observe(ring_.total_written() - 1, recv_time);
  }

  if (r.seq) stats_.last_seq = r.seq;
  if (r.device_time_us) {
    const uint32_t dt = *r.device_time_us;
    if (have_last_dt_ && r.samples_written > 0) {
      const uint32_t delta = dt - last_device_time_us_;  // wrap-around safe (uint32)
      const double expected_us =
          static_cast<double>(r.samples_written) * 1e6 / config_.profile.nominal_rate_hz;
      if (delta > expected_us * 1.5) ++stats_.gap_count;
    }
    last_device_time_us_ = dt;
    have_last_dt_ = true;
    stats_.last_device_time_us = dt;
  }
  return r;
}

MudrakaStream::PullResult MudrakaStream::pull(uint64_t cursor, int32_t* const* dst, uint64_t max) {
  const RingBuffer::ReadResult rr = ring_.read(cursor, dst, max);
  stats_.total_overwritten += rr.lost;
  return {rr.written, rr.next_cursor, rr.lost};
}

MudrakaStream::PullResult MudrakaStream::latest(int32_t* const* dst, uint64_t n) {
  const uint64_t h = ring_.total_written();
  const uint64_t cursor = h > n ? h - n : 0;
  return pull(cursor, dst, n);
}

MudrakaStream::PullResult MudrakaStream::pull_uv(uint64_t cursor, float* const* dst,
                                                 uint64_t max) {
  const RingBuffer::ReadResult rr = ring_.read_scaled(cursor, dst, max, scale_uv_.data());
  stats_.total_overwritten += rr.lost;
  return {rr.written, rr.next_cursor, rr.lost};
}

MudrakaStream::PullResult MudrakaStream::latest_uv(float* const* dst, uint64_t n) {
  const uint64_t h = ring_.total_written();
  const uint64_t cursor = h > n ? h - n : 0;
  return pull_uv(cursor, dst, n);
}

uint32_t MudrakaStream::envelope(uint64_t from, uint64_t to, uint32_t buckets,
                                 int32_t* const* mins, int32_t* const* maxs) {
  return ring_.envelope(from, to, buckets, mins, maxs);
}

uint32_t MudrakaStream::envelope_uv(uint64_t from, uint64_t to, uint32_t buckets,
                                    float* const* mins, float* const* maxs) {
  return ring_.envelope_scaled(from, to, buckets, mins, maxs, scale_uv_.data());
}

MudrakaStream::SpectrumResult MudrakaStream::spectrum(float* const* out) {
  const double rate = clock_.estimated_rate_hz();
  if (!spectrum_) return {0, rate, 0.0};
  const uint32_t n = spectrum_->window_len();
  const uint64_t h = ring_.total_written();
  if (h < n) return {0, rate, 0.0};  // not enough samples buffered yet

  // Copy the newest window into consumer-owned scratch, then transform out of it.
  const RingBuffer::ReadResult rr = ring_.read(h - n, spec_rows_.data(), n);
  if (rr.written < n) return {0, rate, 0.0};  // producer overwrote mid-read; caller retries

  const int32_t* const* in = const_cast<const int32_t* const*>(spec_rows_.data());
  spectrum_->compute(in, out);
  return {spectrum_->bins(), rate, n > 0 ? rate / static_cast<double>(n) : 0.0};
}

Stats MudrakaStream::stats() const {
  Stats s = stats_;
  s.total_written = ring_.total_written();
  s.estimated_rate_hz = clock_.estimated_rate_hz();
  return s;
}

}  // namespace mudraka
