// On-demand frequency-domain view: a small, zero-dependency radix-2 FFT that turns
// the newest window of int32 samples into a one-sided spectrum. See docs/PUBLIC_API.md
// (Spectrum) and docs/ARCHITECTURE.md.
//
// Threading: this is a *consumer-thread* facility, driven by MudrakaStream::spectrum().
// It holds mutable scratch and is NOT reentrant -- same strict SPSC contract as
// pull()/envelope() (exactly one consumer thread). It spawns no threads and never
// touches the producer's hot path.
#pragma once

#include <cstdint>
#include <vector>

#include "mudraka/config.hpp"

namespace mudraka {

// Precomputes twiddle factors + window coefficients once at construction, then reuses
// them for every compute(). int32 counts remain the source of truth; the float spectrum
// is a derived view (like the µV waveform view), optionally scaled to µV.
class Spectrum {
 public:
  // `scale` is per-channel µV/count (used only when cfg.in_microvolts). If cfg.enabled
  // is false, or window_len < 2, the object is inert (enabled() == false).
  Spectrum(const SpectrumConfig& cfg, uint32_t channels, std::vector<double> scale);

  bool enabled() const noexcept { return n_ >= 2; }
  uint32_t window_len() const noexcept { return n_; }       // effective size (power of two)
  uint32_t channels() const noexcept { return channels_; }
  // Number of one-sided frequency bins written per channel: window_len/2 + 1.
  uint32_t bins() const noexcept { return n_ >= 2 ? n_ / 2 + 1 : 0; }

  // Transform the newest window per channel. `in[c]` is a window_len-long int32 span
  // (oldest..newest); `out[c]` receives bins() floats. No-op if disabled.
  void compute(const int32_t* const* in, float* const* out) noexcept;

 private:
  void fft_inplace() noexcept;  // in-place forward FFT over re_/im_ (length n_)

  uint32_t n_ = 0;              // FFT size (power of two), 0 => disabled
  uint32_t channels_ = 0;
  SpectrumOutput output_ = SpectrumOutput::magnitude;
  bool microvolts_ = false;
  std::vector<double> scale_;
  double window_sum_ = 0.0;     // sum of window coefficients (amplitude normalization)

  std::vector<double> win_;     // window coefficients [n_]
  std::vector<uint32_t> bitrev_;// bit-reversal permutation [n_]
  std::vector<double> tcos_, tsin_;  // twiddle tables: cos/sin(2*pi*k/n_) for k in [0,n_)
  std::vector<double> re_, im_; // FFT scratch [n_]
};

}  // namespace mudraka
