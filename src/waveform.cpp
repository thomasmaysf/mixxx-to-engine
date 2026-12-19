#include "waveform.hpp"

#include "protobuf_lite.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

#include <zlib.h>

#include <djinterop/engine/engine.hpp>

namespace mte {
namespace {

constexpr uint8_t kDefaultWaveformOpacity = 127;

uint8_t clamp_u8(int32_t value) {
    if (value < 0) {
        return 0;
    }
    if (value > 255) {
        return 255;
    }
    return static_cast<uint8_t>(value);
}

std::vector<uint8_t> read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in),
                                std::istreambuf_iterator<char>());
}

}  // namespace

std::vector<uint8_t> qt_uncompress(const std::vector<uint8_t>& compressed) {
    if (compressed.size() < 4) {
        return {};
    }
    const uint32_t expected = (static_cast<uint32_t>(compressed[0]) << 24) |
                              (static_cast<uint32_t>(compressed[1]) << 16) |
                              (static_cast<uint32_t>(compressed[2]) << 8) |
                              static_cast<uint32_t>(compressed[3]);
    if (expected == 0 || expected > 512u * 1024u * 1024u) {
        return {};
    }
    std::vector<uint8_t> out(expected);
    uLongf dest_len = expected;
    const int rc = uncompress(out.data(), &dest_len, compressed.data() + 4,
                              static_cast<uLong>(compressed.size() - 4));
    if (rc != Z_OK) {
        return {};
    }
    out.resize(dest_len);
    return out;
}

std::vector<uint8_t> qt_compress(const std::vector<uint8_t>& raw) {
    uLongf bound = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> z(bound);
    if (compress2(z.data(), &bound, raw.data(), static_cast<uLong>(raw.size()),
                  Z_DEFAULT_COMPRESSION) != Z_OK) {
        throw std::runtime_error("zlib compress failed");
    }
    z.resize(bound);
    std::vector<uint8_t> out(4 + z.size());
    const uint32_t size = static_cast<uint32_t>(raw.size());
    out[0] = static_cast<uint8_t>((size >> 24) & 0xFF);
    out[1] = static_cast<uint8_t>((size >> 16) & 0xFF);
    out[2] = static_cast<uint8_t>((size >> 8) & 0xFF);
    out[3] = static_cast<uint8_t>(size & 0xFF);
    std::copy(z.begin(), z.end(), out.begin() + 4);
    return out;
}

std::optional<std::vector<djinterop::waveform_entry>> load_engine_waveform(
    const std::filesystem::path& analysis_file,
    int64_t frame_count,
    double sample_rate,
    djinterop::engine::engine_schema schema) {
    const auto compressed = read_file(analysis_file);
    if (compressed.empty()) {
        return std::nullopt;
    }
    const auto raw = qt_uncompress(compressed);
    if (raw.empty()) {
        return std::nullopt;
    }
    ProtoWaveform wave;
    if (!decode_waveform(raw, wave) || wave.low.empty()) {
        return std::nullopt;
    }

    const auto extents = schema >= djinterop::engine::engine_schema::schema_2_18_0
                             ? djinterop::engine::calculate_overview_waveform_extents(
                                   static_cast<unsigned long long>(frame_count), sample_rate)
                             : djinterop::engine::calculate_high_resolution_waveform_extents(
                                   static_cast<unsigned long long>(frame_count), sample_rate);

    std::vector<djinterop::waveform_entry> out;
    out.reserve(extents.size);
    const auto data_size = wave.low.size();
    for (uint64_t i = 0; i < extents.size; ++i) {
        const uint64_t j = data_size * i / extents.size;
        const size_t idx = static_cast<size_t>(std::min<uint64_t>(j, data_size - 1));
        out.push_back({{clamp_u8(wave.low[idx]), kDefaultWaveformOpacity},
                       {clamp_u8(wave.mid[idx]), kDefaultWaveformOpacity},
                       {clamp_u8(wave.high[idx]), kDefaultWaveformOpacity}});
    }
    return out;
}

}  // namespace mte
