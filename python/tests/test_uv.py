"""µV (physical-unit) views through the Python wheel.

int32 counts stay the source of truth; the µV views return count * scale as float32.
Correctness is gated natively (tests/test_stream.cpp); here we confirm the binding is
wired and agrees with the int32 view scaled by StreamProfile.scale.
"""
import json
import pathlib

import numpy as np

from mudraka import Config, Stream

ROOT = pathlib.Path(__file__).resolve().parents[2]
SNC = "0000fff4-0000-1000-8000-00805f9b34fb"


def _feed_fixture(stream, name):
    d = ROOT / "fixtures" / "sessions" / name
    blob = (d / "capture.bin").read_bytes()
    frames = [
        f
        for f in json.loads((d / "index.json").read_text())["frames"]
        if f["dir"] == "rx" and f["uuid"] == SNC
    ]
    for f in frames:
        stream.feed(bytes(blob[f["offset"] : f["offset"] + f["len"]]), f["t_mono_ns"] / 1e9)


def test_uv_matches_counts_times_scale():
    scale = [0.1, 0.5, 2.0]
    cfg = Config()
    cfg.profile.scale = scale
    s = Stream(cfg)
    _feed_fixture(s, "24bit_strong_contraction")

    n = 128
    counts = np.empty((3, n), dtype=np.int32)
    wc, _cur, _lost = s.latest_into(counts)

    uv = np.empty((3, n), dtype=np.float32)
    wf, _cur2, _lost2 = s.latest_uv_into(uv)

    assert wc == wf == n
    expected = counts.astype(np.float64) * np.array(scale)[:, None]
    np.testing.assert_allclose(uv, expected, rtol=1e-4, atol=1e-3)


def test_uv_envelope_brackets_samples():
    cfg = Config()
    cfg.profile.scale = [0.035, 0.035, 0.035]
    s = Stream(cfg)
    _feed_fixture(s, "24bit_strong_contraction")

    buckets = 8
    mins = np.empty((3, buckets), dtype=np.float32)
    maxs = np.empty((3, buckets), dtype=np.float32)
    h = s.head()
    nb = s.envelope_uv_into(h - 256, h, mins, maxs)
    assert nb == buckets
    assert np.all(mins <= maxs)
