#include "export_job.hpp"

#include "beats.hpp"
#include "engine_writer.hpp"
#include "mixxx_reader.hpp"
#include "path_mapper.hpp"
#include "progress.hpp"
#include "sqlite_util.hpp"
#include "waveform.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace mte {
namespace {

bool name_selected(const std::string& name, const std::vector<std::string>& filter) {
    if (filter.empty()) {
        return true;
    }
    return std::find(filter.begin(), filter.end(), name) != filter.end();
}

void print_summary(const ExportPlan& plan, const ExportStats& stats, bool dry_run) {
    std::cout << (dry_run ? "Dry run summary\n" : "Export summary\n");
    std::cout << "  Tracks exported: " << (dry_run ? static_cast<int>(plan.tracks.size())
                                                   : stats.tracks_exported)
              << "\n";
    int grids = 0, cues = 0, waves = 0;
    for (const auto& track : plan.tracks) {
        grids += track.has_beatgrid ? 1 : 0;
        cues += track.has_cues ? 1 : 0;
        waves += track.has_waveform ? 1 : 0;
    }
    if (!dry_run) {
        grids = stats.tracks_with_beatgrids;
        cues = stats.tracks_with_cues;
        waves = stats.tracks_with_waveforms;
    }
    std::cout << "  Tracks with beatgrids: " << grids << "\n";
    std::cout << "  Tracks with cues/loops: " << cues << "\n";
    std::cout << "  Tracks with waveforms: " << waves << "\n";
    std::cout << "  Crates exported: " << plan.crates.size() << "\n";
    for (const auto& crate : plan.crates) {
        std::cout << "    - " << crate.name << " (" << crate.track_ids.size() << " tracks)\n";
    }
    std::cout << "  Playlists exported: " << plan.playlists.size() << "\n";
    for (const auto& playlist : plan.playlists) {
        std::unordered_set<int64_t> unique(playlist.track_ids.begin(), playlist.track_ids.end());
        std::cout << "    - " << playlist.name << " (" << unique.size() << " tracks)\n";
    }
    std::cout << "  Tracks skipped: " << plan.skipped.size() << "\n";
    for (const auto& skip : plan.skipped) {
        std::cout << "    - " << skip.location << " (" << skip.reason << ")\n";
    }
    if (stats.backup_path) {
        std::cout << "  Previous m.db backed up to: " << stats.backup_path->string() << "\n";
    }
}

std::string scan_progress_text(int scanned, int total, int mapped, int skipped) {
    std::ostringstream out;
    out << "Scanning and mapping tracks: " << scanned << "/" << total
        << " scanned, " << mapped << " mapped, " << skipped << " skipped";
    return out.str();
}

}  // namespace

int run_export(const Options& options) {
    if (!std::filesystem::exists(options.mixxx_db)) {
        throw std::runtime_error("Mixxx DB not found: " + options.mixxx_db.string());
    }
    if (!std::filesystem::is_directory(options.source_root)) {
        throw std::runtime_error("--source-root is not a directory: " + options.source_root.string());
    }
    if (!std::filesystem::is_directory(options.dest_root)) {
        throw std::runtime_error("--dest-root is not a directory: " + options.dest_root.string());
    }
    parse_schema(options.schema);

    Progress progress(options.quiet);
    progress.stage("Snapshotting and reading mixxxdb.sqlite");

    const auto snapshot = std::filesystem::temp_directory_path() /
                          ("mixxx-to-engine-snapshot-" +
                           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                           ".sqlite");
    MixxxLibrary library;
    try {
        auto snap = SqliteDb::snapshot_readonly(options.mixxx_db, snapshot);
        snap.close();
        library = read_mixxx_library(snapshot);
    } catch (...) {
        std::filesystem::remove(snapshot);
        throw;
    }
    std::filesystem::remove(snapshot);

    {
        std::ostringstream loaded;
        loaded << "Loaded " << library.tracks.size() << " tracks, " << library.crates.size()
               << " crates, " << library.playlists.size() << " playlists";
        progress.finish(loaded.str());
    }

    if (library.schema_version != 0 && library.schema_version != 39) {
        std::cerr << "warning: Mixxx schema version is " << library.schema_version
                  << " (expected 39 for Mixxx 2.5.x)\n";
    }

    ExportPlan plan;
    std::unordered_set<int64_t> allowed_ids;
    const bool filtered = !options.crate_filter.empty();

    for (const auto& crate : library.crates) {
        const bool visible = crate.show;
        if (filtered) {
            if (!name_selected(crate.name, options.crate_filter)) {
                continue;
            }
        } else if (!visible) {
            continue;
        }
        plan.crates.push_back(crate);
        allowed_ids.insert(crate.track_ids.begin(), crate.track_ids.end());
    }
    for (const auto& playlist : library.playlists) {
        if (playlist.hidden != 0) {
            if (!(filtered && name_selected(playlist.name, options.crate_filter))) {
                continue;
            }
        } else if (filtered && !name_selected(playlist.name, options.crate_filter)) {
            continue;
        }
        plan.playlists.push_back(playlist);
        allowed_ids.insert(playlist.track_ids.begin(), playlist.track_ids.end());
    }

    const PathMapper mapper(options.source_root, options.dest_root);
    const int total_tracks = static_cast<int>(library.tracks.size());
    int scanned = 0;
    int mapped_count = 0;
    int skipped_count = 0;
    progress.stage("Scanning and mapping tracks against --dest-root");

    for (const auto& track : library.tracks) {
        ++scanned;
        if (filtered && allowed_ids.find(track.id) == allowed_ids.end()) {
            plan.skipped.push_back({track.location, "not in selected crates/playlists"});
            ++skipped_count;
        } else {
            std::string reason;
            auto mapped = mapper.map_track_path(track.location, reason);
            if (!mapped) {
                plan.skipped.push_back({track.location, reason});
                ++skipped_count;
            } else {
                ExportTrack item;
                item.mixxx = &track;
                item.mapped = *mapped;
                const double sample_rate = track.samplerate > 0 ? track.samplerate : 44100.0;
                const auto frames = static_cast<int64_t>(track.duration_sec * sample_rate);
                if (auto beats = MixxxBeats::decode(sample_rate, track.beats_version, track.beats)) {
                    std::vector<djinterop::beatgrid_marker> grid;
                    std::optional<double> cue;
                    for (const auto& c : track.cues) {
                        if (c.type == 2 && c.position_frames >= 0) {
                            cue = c.position_frames;
                        }
                    }
                    item.has_beatgrid = try_make_engine_beatgrid(*beats, cue, frames, grid);
                }
                for (const auto& c : track.cues) {
                    if ((c.type == 1 || c.type == 4) && c.hotcue >= 0 && c.position_frames >= 0) {
                        item.has_cues = true;
                    }
                }
                if (!options.no_waveforms) {
                    std::optional<int> analysis_id = track.waveform_analysis_id;
                    if (!analysis_id) {
                        analysis_id = track.wavesummary_analysis_id;
                    }
                    if (analysis_id) {
                        const auto path = options.analysis_dir / std::to_string(*analysis_id);
                        item.has_waveform = std::filesystem::exists(path);
                    }
                }
                plan.tracks.push_back(item);
                ++mapped_count;
            }
        }

        const bool milestone = (scanned % 1000 == 0) && scanned != total_tracks;
        progress.update(scan_progress_text(scanned, total_tracks, mapped_count, skipped_count),
                        milestone);
    }
    progress.finish(scan_progress_text(scanned, total_tracks, mapped_count, skipped_count));

    // plan.tracks holds pointers into library.tracks; keep library alive.

    if (options.dry_run) {
        print_summary(plan, {}, true);
        return 0;
    }

    ExportStats stats;
    write_engine_library(options, plan, stats, progress);
    stats.tracks_exported = static_cast<int>(plan.tracks.size());
    for (const auto& track : plan.tracks) {
        stats.tracks_with_beatgrids += track.has_beatgrid ? 1 : 0;
        stats.tracks_with_cues += track.has_cues ? 1 : 0;
        stats.tracks_with_waveforms += track.has_waveform ? 1 : 0;
    }
    print_summary(plan, stats, false);
    return 0;
}

}  // namespace mte
