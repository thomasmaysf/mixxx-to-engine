#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace mte {

struct MappedTrack {
    std::filesystem::path dest_file;
    std::string engine_relative_path;
};

class PathMapper {
public:
    PathMapper(std::filesystem::path source_root, std::filesystem::path dest_root);

    std::optional<MappedTrack> map_track_path(const std::filesystem::path& mixxx_location,
                                              std::string& skip_reason) const;

    const std::filesystem::path& source_root() const { return source_root_; }
    const std::filesystem::path& dest_root() const { return dest_root_; }

private:
    std::filesystem::path source_root_lexical_;
    std::filesystem::path source_root_;
    std::filesystem::path dest_root_;
};

bool is_engine_supported_extension(const std::filesystem::path& path);

}  // namespace mte
