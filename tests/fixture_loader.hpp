// Loads a recorded session (capture.bin + index.json) for tests. See docs/CAPTURE_FIXTURE_FORMAT.md.
#pragma once

#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fx {

constexpr const char* SNC = "0000fff4-0000-1000-8000-00805f9b34fb";
constexpr const char* IMU = "0000fff5-0000-1000-8000-00805f9b34fb";
constexpr const char* COMMAND = "0000fff1-0000-1000-8000-00805f9b34fb";

struct Frame {
  uint64_t offset = 0;
  uint64_t len = 0;
  std::string uuid;
  std::string dir;
  double t_mono_ns = 0.0;
};

struct Session {
  std::vector<uint8_t> blob;
  std::vector<Frame> frames;

  const uint8_t* payload(const Frame& f) const { return blob.data() + f.offset; }

  // SNC notification frames (device->host), in order.
  std::vector<Frame> snc_rx() const {
    std::vector<Frame> out;
    for (const auto& f : frames)
      if (f.dir == "rx" && f.uuid == SNC) out.push_back(f);
    return out;
  }

  // IMU notification frames (device->host), in order: the dedicated 0xfff5 channel plus
  // the macOS path where IMU rides COMMAND (0xfff1) under tag 0x70 (SIGNAL_SPEC §5.3).
  std::vector<Frame> imu_rx() const {
    std::vector<Frame> out;
    for (const auto& f : frames) {
      if (f.dir != "rx") continue;
      if (f.uuid == IMU) out.push_back(f);
      else if (f.uuid == COMMAND && f.len > 0 && blob[f.offset] == 0x70) out.push_back(f);
    }
    return out;
  }
};

// True if a recorded session exists on disk (used to skip not-yet-captured fixtures).
inline bool has_fixture(const std::string& name) {
  const std::string dir = std::string(MUDRAKA_FIXTURE_DIR) + "/sessions/" + name;
  return std::ifstream(dir + "/capture.bin", std::ios::binary).good();
}

inline std::vector<uint8_t> read_bytes(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

inline Session load(const std::string& name) {
  const std::string dir = std::string(MUDRAKA_FIXTURE_DIR) + "/sessions/" + name;
  Session s;
  s.blob = read_bytes(dir + "/capture.bin");
  std::ifstream jf(dir + "/index.json");
  nlohmann::json j;
  jf >> j;
  for (const auto& fr : j.at("frames")) {
    Frame f;
    f.offset = fr.at("offset").get<uint64_t>();
    f.len = fr.at("len").get<uint64_t>();
    f.uuid = fr.at("uuid").get<std::string>();
    f.dir = fr.at("dir").get<std::string>();
    f.t_mono_ns = fr.value("t_mono_ns", 0.0);
    s.frames.push_back(std::move(f));
  }
  return s;
}

}  // namespace fx
