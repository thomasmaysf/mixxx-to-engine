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

std::filesystem::path absolute_lexical(const std::filesystem::path& path) {
    std::error_code ec;
    auto absolute = path.is_absolute() ? path : std::filesystem::absolute(path, ec);
    if (ec) {
        absolute = path;
    }
    return absolute.lexically_normal();
}

std::filesystem::path normalize_root(const std::filesystem::path& path) {
    const auto lexical = absolute_lexical(path);
    std::error_code ec;
    auto canonical = std::filesystem::weakly_canonical(lexical, ec);
    if (!ec) {
        return canonical;
    }
    return lexical;
}

bool is_outside_relative(const std::filesystem::path& relative) {
    if (relative.empty() || relative == ".") {
        return true;
    }
    const auto text = relative.generic_string();
    return text == ".." || text.rfind("../", 0) == 0;
}

std::optional<std::filesystem::path> relative_under(const std::filesystem::path& location,
                                                    const std::filesystem::path& root) {
    if (root.empty()) {
        return std::nullopt;
    }
    const auto relative = location.lexically_relative(root);
    if (is_outside_relative(relative)) {
        return std::nullopt;
    }
    return relative;
}

}  // namespace

PathMapper::PathMapper(std::filesystem::path source_root, std::filesystem::path dest_root)
    : source_root_lexical_(absolute_lexical(source_root)),
      source_root_(normalize_root(source_root)),
      dest_root_(normalize_root(dest_root)) {}

bool is_engine_supported_extension(const std::filesystem::path& path) {
    const auto ext = to_lower(path.extension().string());
    return ext == ".flac" || ext == ".mp3" || ext == ".m4a" || ext == ".aac" ||
           ext == ".wav" || ext == ".aiff" || ext == ".aif" || ext == ".ogg" ||
           ext == ".alac" || ext == ".mp4";
}

std::optional<MappedTrack> PathMapper::map_track_path(const std::filesystem::path& mixxx_location,
                                                      std::string& skip_reason) const {
    if (mixxx_location.empty()) {
        skip_reason = "empty Mixxx location";
        return std::nullopt;
    }

    // Mixxx stores library paths as strings. Normalize lexically only: no
    // per-track weakly_canonical/stat on the source tree or the USB drive.
    const auto location = mixxx_location.lexically_normal();
    auto relative = relative_under(location, source_root_lexical_);
    if (!relative) {
        relative = relative_under(location, source_root_);
    }
    if (!relative) {
        skip_reason = "path is outside --source-root";
        return std::nullopt;
    }
    if (!is_engine_supported_extension(location)) {
        skip_reason = "unsupported audio extension";
        return std::nullopt;
    }

    const auto dest_file = dest_root_ / *relative;
    // Single destination syscall: confirm the already-synced USB file is present.
    if (!std::filesystem::exists(dest_file)) {
        skip_reason = "file missing on --dest-root: " + dest_file.string();
        return std::nullopt;
    }

    MappedTrack mapped;
    mapped.dest_file = dest_file;
    mapped.engine_relative_path = (std::filesystem::path("..") / *relative).generic_string();
    return mapped;
}

}  // namespace mte
