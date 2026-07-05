"""Frequency-domain view through the Python wheel.

The FFT is exercised bit-for-bit in the native suite (tests/test_spectrum.cpp); here
we just confirm the opt-in binding is wired correctly: disabled by default, and an
injected tone lands in the expected bin end-to-end.
"""
import math
import struct

import numpy as np
import pytest

from mudraka import Config, SpectrumOutput, Stream, WindowFn

RATE = 834.0


def _frame(idx, n, amp, f0):
    """One SNC notification: n int16 3-channel samples (LE) + a 4-byte µs trailer."""
    p = bytearray()
    for j in range(n):
        v = int(round(amp * math.sin(2 * math.pi * f0 * (idx + j) / RATE)))
        p += struct.pack("<hhh", v, v, v)
    p += struct.pack("<I", int((idx + n) * 1e6 / RATE))
    return bytes(p)


def test_spectrum_disabled_by_default():
    s = Stream(Config())
    assert s.spectrum_bins() == 0
    out = np.zeros((3, 4), dtype=np.float32)
    bins, _rate, _bin_hz = s.spectrum_into(out)
    assert bins == 0


def test_spectrum_resolves_injected_tone():
    f0, amp = 100.0, 10000.0
    cfg = Config()
    cfg.profile.nominal_rate_hz = RATE
    cfg.spectrum.enabled = True
    cfg.spectrum.window_len = 512
    cfg.spectrum.window = WindowFn.hann
    cfg.spectrum.output = SpectrumOutput.magnitude
    cfg.spectrum.in_microvolts = False
    s = Stream(cfg)

    idx = 0
    for fr in range(60):  # 60 * 18 = 1080 samples > 512 window
        s.feed(_frame(idx, 18, amp, f0), fr / 30.0)
        idx += 18

    bins = s.spectrum_bins()
    assert bins == 512 // 2 + 1

    out = np.zeros((3, bins), dtype=np.float32)
    b, rate_hz, bin_hz = s.spectrum_into(out)
    assert b == bins
    assert rate_hz == pytest.approx(RATE)
    assert bin_hz == pytest.approx(RATE / 512.0)

    peak = int(np.argmax(out[0]))
    assert abs(peak * bin_hz - f0) < 2 * bin_hz  # within a bin of 100 Hz
