#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace mte {

struct ProtoBeatGrid {
    std::optional<double> bpm;
    std::optional<int32_t> first_beat_frame;
};

struct ProtoBeatMap {
    std::vector<int32_t> frames;
};

struct ProtoWaveform {
    std::vector<int32_t> low;
    std::vector<int32_t> mid;
    std::vector<int32_t> high;
    std::vector<int32_t> all;
};

bool decode_beatgrid(const std::vector<uint8_t>& data, ProtoBeatGrid& out);
bool decode_beatmap(const std::vector<uint8_t>& data, ProtoBeatMap& out);
bool decode_waveform(const std::vector<uint8_t>& data, ProtoWaveform& out);

// Encoders used by the test fixture.
std::vector<uint8_t> encode_beatgrid(double bpm, int32_t first_beat_frame);
std::vector<uint8_t> encode_beatmap(const std::vector<int32_t>& frames);
std::vector<uint8_t> encode_waveform(const std::vector<int32_t>& low,
                                     const std::vector<int32_t>& mid,
                                     const std::vector<int32_t>& high);

}  // namespace mte
