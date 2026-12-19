#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

#include <djinterop/engine/engine_schema.hpp>
#include <djinterop/performance_data.hpp>

namespace mte {

std::vector<uint8_t> qt_uncompress(const std::vector<uint8_t>& compressed);
std::vector<uint8_t> qt_compress(const std::vector<uint8_t>& raw);

std::optional<std::vector<djinterop::waveform_entry>> load_engine_waveform(
    const std::filesystem::path& analysis_file,
    int64_t frame_count,
    double sample_rate,
    djinterop::engine::engine_schema schema);

}  // namespace mte
