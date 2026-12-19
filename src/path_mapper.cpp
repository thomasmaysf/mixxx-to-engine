#include "path_mapper.hpp"

#include <algorithm>
#include <cctype>

namespace mte {
namespace {

std::string to_lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::filesystem::path normalize(const std::filesystem::path& path) {
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(path, ec);
    if (!ec) {
        return canonical;
    }
    return path.lexically_normal();
}

bool is_within(const std::filesystem::path& root, const std::filesystem::path& child) {
    const auto root_norm = normalize(root);
    const auto child_norm = normalize(child);
    auto root_it = root_norm.begin();
    auto child_it = child_norm.begin();
    for (; root_it != root_norm.end(); ++root_it, ++child_it) {
        if (child_it == child_norm.end() || *root_it != *child_it) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool is_engine_supported_extension(const std::filesystem::path& path) {
    const auto ext = to_lower(path.extension().string());
    return ext == ".flac" || ext == ".mp3" || ext == ".m4a" || ext == ".aac" ||
           ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".ogg" ||
           ext == ".alac" || ext == ".mp4";
}

std::optional<MappedTrack> map_track_path(const std::filesystem::path& mixxx_location,
                                          const std::filesystem::path& source_root,
                                          const std::filesystem::path& dest_root,
                                          std::string& skip_reason) {
    if (mixxx_location.empty()) {
        skip_reason = "empty Mixxx location";
        return std::nullopt;
    }
    if (!is_within(source_root, mixxx_location)) {
        skip_reason = "path is outside --source-root";
        return std::nullopt;
    }
    if (!is_engine_supported_extension(mixxx_location)) {
        skip_reason = "unsupported audio extension";
        return std::nullopt;
    }

    const auto relative = normalize(mixxx_location).lexically_relative(normalize(source_root));
    if (relative.empty() || relative == ".") {
        skip_reason = "could not compute path relative to --source-root";
        return std::nullopt;
    }

    const auto dest_file = dest_root / relative;
    if (!std::filesystem::exists(dest_file) || !std::filesystem::is_regular_file(dest_file)) {
        skip_reason = "file missing on --dest-root: " + dest_file.string();
        return std::nullopt;
    }

    MappedTrack mapped;
    mapped.dest_file = dest_file;
    mapped.engine_relative_path = (std::filesystem::path("..") / relative).generic_string();
    return mapped;
}

}  // namespace mte
