#include "mudraka/spectrum.hpp"

#include <cmath>
#include <utility>

namespace mudraka {
namespace {

constexpr double kPi = 3.14159265358979323846;

// Largest power of two <= v (>= 1 for v >= 1). Returns 0 for v == 0.
uint32_t floor_pow2(uint32_t v) noexcept {
  if (v == 0) return 0;
  uint32_t p = 1;
  while ((p << 1) != 0 && (p << 1) <= v) p <<= 1;
  return p;
}

// Bit-reverse the low `bits` bits of `x`.
uint32_t reverse_bits(uint32_t x, uint32_t bits) noexcept {
  uint32_t r = 0;
  for (uint32_t i = 0; i < bits; ++i) {
    r = (r << 1) | (x & 1u);
    x >>= 1;
  }
  return r;
}

}  // namespace

Spectrum::Spectrum(const SpectrumConfig& cfg, uint32_t channels, std::vector<double> scale)
    : channels_(channels), output_(cfg.output), microvolts_(cfg.in_microvolts),
      scale_(std::move(scale)) {
  if (!cfg.enabled) return;
  const uint32_t n = floor_pow2(cfg.window_len);
  if (n < 2) return;  // stays disabled
  n_ = n;

  // Window coefficients (and their sum, for amplitude normalization).
  win_.resize(n_);
  window_sum_ = 0.0;
  for (uint32_t i = 0; i < n_; ++i) {
    double w = 1.0;
    const double x = static_cast<double>(i) / static_cast<double>(n_ - 1);
    switch (cfg.window) {
      case WindowFn::none: w = 1.0; break;
      case WindowFn::hann: w = 0.5 - 0.5 * std::cos(2.0 * kPi * x); break;
      case WindowFn::hamming: w = 0.54 - 0.46 * std::cos(2.0 * kPi * x); break;
    }
    win_[i] = w;
    window_sum_ += w;
  }
  if (window_sum_ <= 0.0) window_sum_ = 1.0;

  // Bit-reversal permutation.
  uint32_t bits = 0;
  while ((1u << bits) < n_) ++bits;
  bitrev_.resize(n_);
  for (uint32_t i = 0; i < n_; ++i) bitrev_[i] = reverse_bits(i, bits);

  // Twiddle tables: cos/sin(2*pi*k/n_) for k in [0, n_).
  tcos_.resize(n_);
  tsin_.resize(n_);
  for (uint32_t k = 0; k < n_; ++k) {
    const double a = 2.0 * kPi * static_cast<double>(k) / static_cast<double>(n_);
    tcos_[k] = std::cos(a);
    tsin_[k] = std::sin(a);
  }

  re_.resize(n_);
  im_.resize(n_);
}

// Iterative radix-2 decimation-in-time forward FFT, in place over re_/im_.
void Spectrum::fft_inplace() noexcept {
  for (uint32_t len = 2; len <= n_; len <<= 1) {
    const uint32_t half = len >> 1;
    const uint32_t step = n_ / len;  // twiddle stride into the [0,n_) tables
    for (uint32_t base = 0; base < n_; base += len) {
      for (uint32_t j = 0; j < half; ++j) {
        const uint32_t tw = j * step;
        const double wr = tcos_[tw];
        const double wi = -tsin_[tw];  // forward transform: exp(-i*theta)
        const uint32_t a = base + j;
        const uint32_t b = a + half;
        const double vr = re_[b] * wr - im_[b] * wi;
        const double vi = re_[b] * wi + im_[b] * wr;
        re_[b] = re_[a] - vr;
        im_[b] = im_[a] - vi;
        re_[a] += vr;
        im_[a] += vi;
      }
    }
  }
}

void Spectrum::compute(const int32_t* const* in, float* const* out) noexcept {
  if (n_ < 2) return;
  const uint32_t nb = bins();
  // One-sided amplitude normalization: 2/sum(win) for interior bins, 1/sum(win) for
  // DC and Nyquist (they have no mirror partner to fold in).
  const double norm = 1.0 / window_sum_;

  for (uint32_t c = 0; c < channels_; ++c) {
    const double s = microvolts_ && c < scale_.size() ? scale_[c] : 1.0;
    // Load windowed, bit-reversed real input; imaginary part is zero.
    for (uint32_t i = 0; i < n_; ++i) {
      const uint32_t src = bitrev_[i];
      re_[i] = static_cast<double>(in[c][src]) * s * win_[src];
      im_[i] = 0.0;
    }
    fft_inplace();

    for (uint32_t k = 0; k < nb; ++k) {
      const double fold = (k == 0 || k == n_ / 2) ? 1.0 : 2.0;
      const double amp = std::sqrt(re_[k] * re_[k] + im_[k] * im_[k]) * norm * fold;
      double v;
      switch (output_) {
        case SpectrumOutput::magnitude: v = amp; break;
        case SpectrumOutput::power: v = amp * amp; break;
        case SpectrumOutput::db: v = 20.0 * std::log10(amp > 1e-12 ? amp : 1e-12); break;
        default: v = amp; break;
      }
      out[c][k] = static_cast<float>(v);
    }
  }
}

}  // namespace mudraka
