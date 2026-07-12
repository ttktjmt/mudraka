// nanobind bindings for mudraka (Python wheel). See docs/FFI_BINDINGS.md.
//
// Marshaling contract: feed() takes a read-only bytes view; pull/envelope write into
// caller-provided (channels x N) int32 numpy arrays (C-contiguous, so each row is a
// channel and dst[c] is contiguous). Native lifetime is RAII (GC'd Python object).
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

#include "mudraka/mudraka.hpp"

namespace nb = nanobind;
using namespace mudraka;

namespace {

// Build per-channel row pointers into a C-contiguous (channels, N) array (int32 or float).
template <typename Arr>
auto rows(Arr& a, uint32_t channels) {
  using T = std::remove_pointer_t<decltype(a.data())>;
  std::vector<T*> p(channels);
  for (uint32_t c = 0; c < channels; ++c) p[c] = a.data() + static_cast<size_t>(c) * a.shape(1);
  return p;
}

using I32Array = nb::ndarray<int32_t, nb::ndim<2>, nb::c_contig, nb::device::cpu>;
using F32Array = nb::ndarray<float, nb::ndim<2>, nb::c_contig, nb::device::cpu>;

}  // namespace

NB_MODULE(_core, m) {
  m.doc() = "mudraka — C++ sEMG engine for Mudra Link raw SNC decoding";

  nb::class_<StreamProfile>(m, "StreamProfile")
      .def(nb::init<>())
      .def_rw("channels", &StreamProfile::channels)
      .def_rw("channel_names", &StreamProfile::channel_names)
      .def_rw("nominal_rate_hz", &StreamProfile::nominal_rate_hz)
      .def_rw("sample_width_bits", &StreamProfile::sample_width_bits)
      .def_rw("scale", &StreamProfile::scale)
      .def_rw("unit", &StreamProfile::unit);

  // Preset profile for the IMU stream (6-DoF, ~100 Hz); pair with decoder="imu".
  m.def("imu_profile", &imu_profile);

  nb::enum_<WindowFn>(m, "WindowFn")
      .value("none", WindowFn::none)
      .value("hann", WindowFn::hann)
      .value("hamming", WindowFn::hamming);

  nb::enum_<SpectrumOutput>(m, "SpectrumOutput")
      .value("magnitude", SpectrumOutput::magnitude)
      .value("power", SpectrumOutput::power)
      .value("db", SpectrumOutput::db);

  nb::class_<SpectrumConfig>(m, "SpectrumConfig")
      .def(nb::init<>())
      .def_rw("enabled", &SpectrumConfig::enabled)
      .def_rw("window_len", &SpectrumConfig::window_len)
      .def_rw("window", &SpectrumConfig::window)
      .def_rw("output", &SpectrumConfig::output)
      .def_rw("in_microvolts", &SpectrumConfig::in_microvolts);

  nb::class_<MudrakaConfig>(m, "Config")
      .def(nb::init<>())
      .def_rw("profile", &MudrakaConfig::profile)
      .def_rw("ring_seconds", &MudrakaConfig::ring_seconds)
      .def_rw("enable_drift_correction", &MudrakaConfig::enable_drift_correction)
      .def_rw("spectrum", &MudrakaConfig::spectrum);

  nb::class_<Stats>(m, "Stats")
      .def_ro("total_written", &Stats::total_written)
      .def_ro("total_overwritten", &Stats::total_overwritten)
      .def_ro("malformed_frames", &Stats::malformed_frames)
      .def_ro("gap_count", &Stats::gap_count)
      .def_ro("last_seq", &Stats::last_seq)
      .def_ro("last_device_time_us", &Stats::last_device_time_us)
      .def_ro("estimated_rate_hz", &Stats::estimated_rate_hz);

  nb::class_<MudrakaStream>(m, "Stream")
      // decoder selects the IDecoder: "snc" (default, 3-ch sEMG) or "imu" (6-DoF IMU).
      .def(
          "__init__",
          [](MudrakaStream* self, const MudrakaConfig& cfg, const std::string& decoder) {
            std::unique_ptr<IDecoder> d;
            if (decoder == "imu") {
              d = std::make_unique<ImuDecoder>();
            } else if (decoder == "snc") {
              d = std::make_unique<MudraDecoder>();
            } else {
              throw std::invalid_argument("decoder must be \"snc\" or \"imu\", got: " + decoder);
            }
            new (self) MudrakaStream(cfg, std::move(d));
          },
          nb::arg("config"), nb::arg("decoder") = "snc")
      // feed one BLE notification; returns samples written (0 if malformed).
      .def(
          "feed",
          [](MudrakaStream& s, nb::bytes data, double recv_time) {
            const auto* p = reinterpret_cast<const uint8_t*>(data.c_str());
            return s.feed(p, data.size(), recv_time).samples_written;
          },
          nb::arg("data"), nb::arg("recv_time"))
      // drain new samples since `cursor` into a (channels, N) int32 array.
      .def(
          "pull_into",
          [](MudrakaStream& s, uint64_t cursor, I32Array out) {
            auto r = rows(out, s.channels());
            auto pr = s.pull(cursor, r.data(), out.shape(1));
            return nb::make_tuple(pr.written, pr.next_cursor, pr.lost);
          },
          nb::arg("cursor"), nb::arg("out"))
      .def(
          "latest_into",
          [](MudrakaStream& s, I32Array out) {
            auto r = rows(out, s.channels());
            auto pr = s.latest(r.data(), out.shape(1));
            return nb::make_tuple(pr.written, pr.next_cursor, pr.lost);
          },
          nb::arg("out"))
      // µV views: drain/latest into a (channels, N) float32 array as count * scale.
      .def(
          "pull_uv_into",
          [](MudrakaStream& s, uint64_t cursor, F32Array out) {
            auto r = rows(out, s.channels());
            auto pr = s.pull_uv(cursor, r.data(), out.shape(1));
            return nb::make_tuple(pr.written, pr.next_cursor, pr.lost);
          },
          nb::arg("cursor"), nb::arg("out"))
      .def(
          "latest_uv_into",
          [](MudrakaStream& s, F32Array out) {
            auto r = rows(out, s.channels());
            auto pr = s.latest_uv(r.data(), out.shape(1));
            return nb::make_tuple(pr.written, pr.next_cursor, pr.lost);
          },
          nb::arg("out"))
      .def(
          "envelope_into",
          [](MudrakaStream& s, uint64_t from, uint64_t to, I32Array mins, I32Array maxs) {
            auto rmin = rows(mins, s.channels());
            auto rmax = rows(maxs, s.channels());
            return s.envelope(from, to, static_cast<uint32_t>(mins.shape(1)), rmin.data(),
                              rmax.data());
          },
          nb::arg("from"), nb::arg("to"), nb::arg("mins"), nb::arg("maxs"))
      .def(
          "envelope_uv_into",
          [](MudrakaStream& s, uint64_t from, uint64_t to, F32Array mins, F32Array maxs) {
            auto rmin = rows(mins, s.channels());
            auto rmax = rows(maxs, s.channels());
            return s.envelope_uv(from, to, static_cast<uint32_t>(mins.shape(1)), rmin.data(),
                                 rmax.data());
          },
          nb::arg("from"), nb::arg("to"), nb::arg("mins"), nb::arg("maxs"))
      // one-sided spectrum of the newest window into a (channels, spectrum_bins) float32
      // array; returns (bins_written, rate_hz, bin_hz). bins==0 if disabled/underfilled.
      .def(
          "spectrum_into",
          [](MudrakaStream& s, F32Array out) {
            auto r = rows(out, s.channels());
            auto sr = s.spectrum(r.data());
            return nb::make_tuple(sr.bins, sr.rate_hz, sr.bin_hz);
          },
          nb::arg("out"))
      .def("spectrum_bins", &MudrakaStream::spectrum_bins)
      .def("stats", &MudrakaStream::stats)
      .def("head", &MudrakaStream::head)
      .def("channels", &MudrakaStream::channels)
      .def("timestamp", &MudrakaStream::timestamp, nb::arg("sample_index"));

  m.attr("__version__") = "0.1.0";
}
