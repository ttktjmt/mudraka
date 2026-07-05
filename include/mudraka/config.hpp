// Central configuration for a mudraka stream. See docs/PUBLIC_API.md.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mudraka {

// Device/signal descriptor (N-channel). Defaults reflect the *observed* Mudra Link
// reality (16-bit, ~834 Hz) -- see docs/SNC_PACKET_HYPOTHESIS.md / docs/CLOCK_MODEL.md.
struct StreamProfile {
  uint32_t channels = 3;
  std::vector<std::string> channel_names = {"ulnar", "median", "radial"};
  double nominal_rate_hz = 834.0;        // SEED only; the regression governs at runtime
  uint8_t sample_width_bits = 16;        // observed; SET_SAMPLE_TYPE is a no-op on fw 6.0.11.5
  std::vector<double> scale = {0.035, 0.035, 0.035};  // uV/count -- PROVISIONAL, unverified
  std::string unit = "uV";
};

// Analysis window taper applied before the FFT (reduces spectral leakage).
enum class WindowFn { none, hann, hamming };

// Per-bin value written by MudrakaStream::spectrum().
//   magnitude -- one-sided amplitude spectrum (µV if in_microvolts, else counts)
//   power     -- amplitude squared (µV^2 / counts^2)
//   db        -- 20*log10(amplitude), floored to avoid -inf
enum class SpectrumOutput { magnitude, power, db };

// Frequency-domain (FFT) view configuration. OFF by default: when disabled the
// stream allocates no FFT scratch and spectrum() is a no-op, so the default stream
// is byte-for-byte the decode+ring engine it was before. Opt in by setting
// enabled=true. See docs/PUBLIC_API.md (Spectrum) and docs/CONTEXT.md.
struct SpectrumConfig {
  bool enabled = false;                        // opt-in; no scratch allocated while false
  uint32_t window_len = 512;                   // FFT size; rounded down to a power of two
  WindowFn window = WindowFn::hann;            // taper before the transform
  SpectrumOutput output = SpectrumOutput::magnitude;
  bool in_microvolts = true;                   // apply per-channel scale (µV); false = raw counts
};

// One central, construction-time config; modules read their tunables from here.
struct MudrakaConfig {
  StreamProfile profile;
  uint32_t ring_seconds = 4;             // RingBuffer capacity in seconds @ nominal rate (pre-alloc)
  bool enable_drift_correction = false;  // ClockModel: off => deterministic nominal reconstruction
  SpectrumConfig spectrum;               // frequency-domain view (opt-in; disabled by default)
};

}  // namespace mudraka
