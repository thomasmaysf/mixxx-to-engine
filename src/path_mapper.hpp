#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace mte {

struct MappedTrack {
    std::filesystem::path dest_file;
    std::string engine_relative_path;
};

bool is_engine_supported_extension(const std::filesystem::path& path);
std::optional<MappedTrack> map_track_path(const std::filesystem::path& mixxx_location,
                                          const std::filesystem::path& source_root,
                                          const std::filesystem::path& dest_root,
                                          std::string& skip_reason);

}  // namespace mte
