#include "engine_writer.hpp"

#include "beats.hpp"
#include "sqlite_util.hpp"
#include "waveform.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

#include <djinterop/djinterop.hpp>

namespace mte {
namespace {

constexpr int kMaxHotCuesOrLoops = 8;
constexpr int kCueHotCue = 1;
constexpr int kCueMain = 2;
constexpr int kCueLoop = 4;

std::optional<djinterop::musical_key> map_key(int key_id) {
    using K = djinterop::musical_key;
    static const std::optional<K> keys[] = {
        std::nullopt, K::c_major,      K::d_flat_major, K::d_major,     K::e_flat_major,
        K::e_major,   K::f_major,      K::f_sharp_major, K::g_major,    K::a_flat_major,
        K::a_major,   K::b_flat_major, K::b_major,      K::c_minor,     K::d_flat_minor,
        K::d_minor,   K::e_flat_minor, K::e_minor,      K::f_minor,     K::f_sharp_minor,
        K::g_minor,   K::a_flat_minor, K::a_minor,      K::b_flat_minor, K::b_minor,
    };
    if (key_id < 0 || key_id > 24) {
        return std::nullopt;
    }
    return keys[key_id];
}

int parse_int_prefix(const std::string& text) {
    try {
        return std::stoi(text);
    } catch (...) {
        return 0;
    }
}

djinterop::pad_color color_from_mixxx(uint32_t rgb) {
    return djinterop::pad_color{
        static_cast<uint_least8_t>((rgb >> 16) & 0xFF),
        static_cast<uint_least8_t>((rgb >> 8) & 0xFF),
        static_cast<uint_least8_t>(rgb & 0xFF),
        255,
    };
}

std::optional<double> main_cue_frames(const MixxxTrack& track) {
    for (const auto& cue : track.cues) {
        if (cue.type == kCueMain && cue.position_frames >= 0) {
            return cue.position_frames;
        }
    }
    if (track.cuepoint_engine != -1.0) {
        return track.cuepoint_engine / 2.0;
    }
    return std::nullopt;
}

std::filesystem::path make_temp_dir() {
    const auto base = std::filesystem::temp_directory_path() / "mixxx-to-engine";
    std::filesystem::create_directories(base);
    const auto dir = base / std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(dir);
    return dir;
}

void copy_db_file(const std::filesystem::path& from, const std::filesystem::path& to) {
    std::filesystem::create_directories(to.parent_path());
    std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing);
}

void verify_engine_db(const std::filesystem::path& engine_library_dir) {
    auto db = djinterop::engine::load_database(engine_library_dir);
    db.verify();
    const auto mdb = engine_library_dir / "Database2" / "m.db";
    auto sql = SqliteDb::open_readwrite(mdb);
    sql.exec("PRAGMA foreign_keys = ON;");
    const auto integrity = sql.query_text("PRAGMA integrity_check");
    if (integrity != "ok") {
        throw std::runtime_error("Engine DB integrity_check failed: " + integrity);
    }
    SqliteStmt fk(sql, "PRAGMA foreign_key_check");
    if (fk.step()) {
        throw std::runtime_error("Engine DB foreign_key_check failed");
    }
}

void checkpoint_db(const std::filesystem::path& mdb) {
    auto sql = SqliteDb::open_readwrite(mdb);
    sql.exec("PRAGMA wal_checkpoint(TRUNCATE);");
}

std::string unique_name(const std::string& base, std::unordered_set<std::string>& used) {
    if (used.insert(base).second) {
        return base;
    }
    for (int i = 2; i < 10000; ++i) {
        const auto candidate = base + " (" + std::to_string(i) + ")";
        if (used.insert(candidate).second) {
            return candidate;
        }
    }
    throw std::runtime_error("could not uniquify name: " + base);
}

}  // namespace

djinterop::engine::engine_schema parse_schema(const std::string& text) {
    using S = djinterop::engine::engine_schema;
    if (text == "1.6.0") return S::schema_1_6_0;
    if (text == "1.7.1") return S::schema_1_7_1;
    if (text == "1.9.1") return S::schema_1_9_1;
    if (text == "1.11.1") return S::schema_1_11_1;
    if (text == "1.13.0") return S::schema_1_13_0;
    if (text == "1.13.1") return S::schema_1_13_1;
    if (text == "1.13.2") return S::schema_1_13_2;
    if (text == "1.15.0") return S::schema_1_15_0;
    if (text == "1.17.0") return S::schema_1_17_0;
    if (text == "1.18.0-desktop" || text == "1.18.0") return S::schema_1_18_0_desktop;
    if (text == "1.18.0-os") return S::schema_1_18_0_os;
    if (text == "2.18.0") return S::schema_2_18_0;
    if (text == "2.20.1") return S::schema_2_20_1;
    if (text == "2.20.2") return S::schema_2_20_2;
    if (text == "2.20.3") return S::schema_2_20_3;
    if (text == "2.21.0") return S::schema_2_21_0;
    if (text == "2.21.1") return S::schema_2_21_1;
    if (text == "2.21.2") return S::schema_2_21_2;
    if (text == "3.0.0") return S::schema_3_0_0;
    if (text == "3.0.1") return S::schema_3_0_1;
    if (text == "3.0.2") return S::schema_3_0_2;
    throw std::runtime_error("unsupported Engine schema: " + text);
}

void write_engine_library(const Options& options,
                          const ExportPlan& plan,
                          ExportStats& stats,
                          Progress& progress) {
    const auto schema = parse_schema(options.schema);
    const auto temp_root = make_temp_dir();
    const auto temp_library = temp_root / "Engine Library";
    std::filesystem::create_directories(temp_library);

    progress.stage("Writing Engine Library database");

    auto db = djinterop::engine::create_database(temp_library, schema);
    std::unordered_map<int64_t, djinterop::track> exported;
    const int total_tracks = static_cast<int>(plan.tracks.size());
    int written = 0;
    int waveforms_written = 0;
    int beatgrids_written = 0;
    int cues_written = 0;

    auto write_progress_text = [&]() {
        std::ostringstream out;
        out << "Writing Engine Library database: " << written << "/" << total_tracks
            << " written, " << waveforms_written << " waveforms, " << beatgrids_written
            << " beatgrids, " << cues_written << " cues";
        return out.str();
    };

    for (const auto& item : plan.tracks) {
        const auto& src = *item.mixxx;
        djinterop::track_snapshot snapshot;
        snapshot.relative_path = item.mapped.engine_relative_path;
        snapshot.title = src.title;
        snapshot.artist = src.artist;
        snapshot.album = src.album;
        snapshot.genre = src.genre;
        snapshot.comment = src.comment;
        snapshot.composer = src.composer;
        const int year = parse_int_prefix(src.year);
        if (year > 0) {
            snapshot.year = year;
        }
        const int track_number = parse_int_prefix(src.tracknumber);
        if (track_number > 0) {
            snapshot.track_number = track_number;
        }
        if (src.bitrate > 0) {
            snapshot.bitrate = src.bitrate;
        }
        if (src.bpm > 0) {
            snapshot.bpm = src.bpm;
        }
        snapshot.rating = std::clamp(src.rating * 20, 0, 100);
        snapshot.duration = std::chrono::milliseconds{
            static_cast<int64_t>(std::llround(src.duration_sec * 1000.0))};
        snapshot.key = map_key(src.key_id);

        std::error_code ec;
        const auto dest_size = std::filesystem::file_size(item.mapped.dest_file, ec);
        snapshot.file_bytes = ec ? static_cast<unsigned long long>(std::max<int64_t>(src.filesize, 0))
                                 : dest_size;

        const double sample_rate = src.samplerate > 0 ? src.samplerate : 44100.0;
        const auto frame_count = static_cast<int64_t>(std::llround(src.duration_sec * sample_rate));
        snapshot.sample_rate = sample_rate;
        snapshot.sample_count = static_cast<unsigned long long>(std::max<int64_t>(frame_count, 0));
        snapshot.average_loudness = 0;

        const auto cue = main_cue_frames(src);
        snapshot.main_cue = cue.value_or(0.0);

        if (auto beats = MixxxBeats::decode(sample_rate, src.beats_version, src.beats)) {
            std::vector<djinterop::beatgrid_marker> grid;
            if (try_make_engine_beatgrid(*beats, cue, frame_count, grid)) {
                snapshot.beatgrid = std::move(grid);
            }
        }

        snapshot.hot_cues.resize(kMaxHotCuesOrLoops);
        snapshot.loops.resize(kMaxHotCuesOrLoops);
        for (const auto& cue_row : src.cues) {
            if (cue_row.hotcue < 0 || cue_row.hotcue >= kMaxHotCuesOrLoops) {
                continue;
            }
            if (cue_row.position_frames < 0) {
                continue;
            }
            if (cue_row.type == kCueHotCue) {
                djinterop::hot_cue hot;
                hot.label = cue_row.label.empty()
                                ? ("Cue " + std::to_string(cue_row.hotcue + 1))
                                : cue_row.label;
                hot.sample_offset = cue_row.position_frames;
                hot.color = color_from_mixxx(cue_row.color);
                snapshot.hot_cues[cue_row.hotcue] = hot;
            } else if (cue_row.type == kCueLoop && cue_row.length_frames > 0) {
                djinterop::loop loop;
                loop.label = cue_row.label.empty()
                                 ? ("Loop " + std::to_string(cue_row.hotcue + 1))
                                 : cue_row.label;
                loop.start_sample_offset = cue_row.position_frames;
                loop.end_sample_offset = cue_row.position_frames + cue_row.length_frames;
                loop.color = color_from_mixxx(cue_row.color);
                snapshot.loops[cue_row.hotcue] = loop;
            }
        }

        if (!options.no_waveforms) {
            std::optional<int> analysis_id = src.waveform_analysis_id;
            if (!analysis_id) {
                analysis_id = src.wavesummary_analysis_id;
            }
            if (analysis_id) {
                const auto path = options.analysis_dir / std::to_string(*analysis_id);
                if (auto wave = load_engine_waveform(path, frame_count, sample_rate, schema)) {
                    snapshot.waveform = std::move(*wave);
                }
            }
        }

        exported.emplace(src.id, db.create_track(snapshot));
        ++written;
        if (!snapshot.waveform.empty()) {
            ++waveforms_written;
        }
        if (!snapshot.beatgrid.empty()) {
            ++beatgrids_written;
        }
        bool wrote_cues = false;
        for (const auto& hot : snapshot.hot_cues) {
            if (hot) {
                wrote_cues = true;
                break;
            }
        }
        if (!wrote_cues) {
            for (const auto& loop : snapshot.loops) {
                if (loop) {
                    wrote_cues = true;
                    break;
                }
            }
        }
        if (wrote_cues) {
            ++cues_written;
        }

        const bool milestone = (written % 500 == 0) && written != total_tracks;
        progress.update(write_progress_text(), milestone);
    }
    progress.finish(write_progress_text());

    progress.stage("Writing crates and playlists");

    const bool nested_crates = db.supports_feature(djinterop::feature::supports_nested_crates);
    const bool nested_playlists = db.supports_feature(djinterop::feature::supports_nested_playlists);
    std::optional<djinterop::crate> crate_root;
    std::optional<djinterop::playlist> playlist_root;
    if (nested_crates) {
        crate_root = db.create_root_crate("Mixxx");
        for (const auto& item : plan.tracks) {
            crate_root->add_track(exported.at(item.mixxx->id));
        }
    }
    if (nested_playlists) {
        playlist_root = db.create_root_playlist("Mixxx Playlists");
    }

    std::unordered_set<std::string> crate_names;
    for (const auto& crate : plan.crates) {
        const auto name = unique_name(crate.name, crate_names);
        auto ext = crate_root ? crate_root->create_sub_crate(name) : db.create_root_crate(name);
        int count = 0;
        std::unordered_set<int64_t> seen;
        for (auto track_id : crate.track_ids) {
            auto it = exported.find(track_id);
            if (it == exported.end() || !seen.insert(track_id).second) {
                continue;
            }
            ext.add_track(it->second);
            ++count;
        }
        stats.crate_counts.emplace_back(name, count);
        ++stats.crates_exported;
    }

    const bool dupes_ok = db.supports_feature(djinterop::feature::playlists_support_duplicate_tracks);
    std::unordered_set<std::string> playlist_names;
    for (const auto& playlist : plan.playlists) {
        const auto name = unique_name(playlist.name, playlist_names);
        auto ext = playlist_root ? playlist_root->create_sub_playlist(name)
                                 : db.create_root_playlist(name);
        int count = 0;
        std::unordered_set<int64_t> seen;
        for (auto track_id : playlist.track_ids) {
            auto it = exported.find(track_id);
            if (it == exported.end()) {
                continue;
            }
            if (!dupes_ok && !seen.insert(track_id).second) {
                continue;
            }
            ext.add_track_back(it->second);
            ++count;
        }
        stats.playlist_counts.emplace_back(name, count);
        ++stats.playlists_exported;
    }

    db.verify();
    // Drop the high-level handle before touching the SQLite file on disk.
    db = djinterop::engine::create_temporary_database(schema);

    progress.stage("Running integrity verification");
    const auto temp_mdb = temp_library / "Database2" / "m.db";
    checkpoint_db(temp_mdb);
    verify_engine_db(temp_library);

    const auto dest_library = options.dest_root / "Engine Library";
    const auto dest_db2 = dest_library / "Database2";
    const auto dest_mdb = dest_db2 / "m.db";
    std::filesystem::create_directories(dest_db2);

    progress.stage("Running atomic swap / backup");
    if (std::filesystem::exists(dest_mdb)) {
        const auto stamp = std::to_string(
            std::chrono::system_clock::now().time_since_epoch().count());
        const auto backup_dir = std::filesystem::temp_directory_path() / "mixxx-to-engine-backup";
        std::filesystem::create_directories(backup_dir);
        const auto backup = backup_dir / ("m.db." + stamp);
        copy_db_file(dest_mdb, backup);
        if (std::filesystem::exists(dest_mdb.string() + "-wal")) {
            copy_db_file(dest_mdb.string() + "-wal", backup.string() + "-wal");
        }
        stats.backup_path = backup;
    }

    const auto staged = dest_db2 / "m.db.mixxx-to-engine.tmp";
    copy_db_file(temp_mdb, staged);
    std::filesystem::rename(staged, dest_mdb);
    if (std::filesystem::exists(dest_mdb.string() + "-wal")) {
        std::filesystem::remove(dest_mdb.string() + "-wal");
    }
    if (std::filesystem::exists(dest_mdb.string() + "-shm")) {
        std::filesystem::remove(dest_mdb.string() + "-shm");
    }

    verify_engine_db(dest_library);
    std::filesystem::remove_all(temp_root);
    progress.finish("Engine Library database written and verified");
}

}  // namespace mte
