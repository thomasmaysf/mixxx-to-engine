#pragma once

#include "cli.hpp"
#include "mixxx_reader.hpp"
#include "path_mapper.hpp"
#include "progress.hpp"

#include <djinterop/engine/engine_schema.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mte {

struct ExportTrack {
    const MixxxTrack* mixxx = nullptr;
    MappedTrack mapped;
    bool has_beatgrid = false;
    bool has_cues = false;
    bool has_waveform = false;
};

struct SkipRecord {
    std::string location;
    std::string reason;
};

struct ExportPlan {
    std::vector<ExportTrack> tracks;
    std::vector<SkipRecord> skipped;
    std::vector<MixxxCrate> crates;
    std::vector<MixxxPlaylist> playlists;
};

struct ExportStats {
    int tracks_exported = 0;
    int tracks_with_beatgrids = 0;
    int tracks_with_cues = 0;
    int tracks_with_waveforms = 0;
    int crates_exported = 0;
    int playlists_exported = 0;
    std::vector<std::pair<std::string, int>> crate_counts;
    std::vector<std::pair<std::string, int>> playlist_counts;
    std::optional<std::filesystem::path> backup_path;
};

djinterop::engine::engine_schema parse_schema(const std::string& text);
void write_engine_library(const Options& options,
                          const ExportPlan& plan,
                          ExportStats& stats,
                          Progress& progress);

}  // namespace mte
