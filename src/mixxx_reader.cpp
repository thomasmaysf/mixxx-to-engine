#include "mixxx_reader.hpp"

#include "sqlite_util.hpp"

#include <unordered_map>

namespace mte {
namespace {

constexpr double kEngineChannels = 2.0;
constexpr double kLegacyInvalidEnginePosition = -1.0;

double engine_to_frames(double engine_pos) {
    if (engine_pos == kLegacyInvalidEnginePosition) {
        return -1;
    }
    return engine_pos / kEngineChannels;
}

}  // namespace

MixxxLibrary read_mixxx_library(const std::filesystem::path& snapshot_db) {
    auto db = SqliteDb::open_readonly(snapshot_db);
    MixxxLibrary library;
    library.schema_version = static_cast<int>(
        db.query_int("SELECT value FROM settings WHERE name='mixxx.schema.version'"));
    if (library.schema_version == 0) {
        library.schema_version = static_cast<int>(db.query_int("PRAGMA user_version"));
    }

    std::unordered_map<int64_t, size_t> index_by_id;

    {
        SqliteStmt stmt(db,
                        "SELECT library.id, track_locations.location, library.title, library.artist, "
                        "library.album, library.genre, library.year, library.comment, library.composer, "
                        "library.tracknumber, library.filetype, library.key, library.key_id, "
                        "library.duration, library.bitrate, library.samplerate, library.channels, "
                        "library.bpm, library.rating, library.cuepoint, track_locations.filesize, "
                        "library.beats_version, library.beats, library.mixxx_deleted, "
                        "track_locations.fs_deleted "
                        "FROM library "
                        "INNER JOIN track_locations ON library.location = track_locations.id");
        while (stmt.step()) {
            if (stmt.column_int(23) != 0) {
                continue;
            }
            MixxxTrack track;
            track.id = stmt.column_int(0);
            track.location = stmt.column_text(1);
            track.title = stmt.column_text(2);
            track.artist = stmt.column_text(3);
            track.album = stmt.column_text(4);
            track.genre = stmt.column_text(5);
            track.year = stmt.column_text(6);
            track.comment = stmt.column_text(7);
            track.composer = stmt.column_text(8);
            track.tracknumber = stmt.column_text(9);
            track.filetype = stmt.column_text(10);
            track.key_text = stmt.column_text(11);
            track.key_id = static_cast<int>(stmt.column_int(12));
            track.duration_sec = stmt.column_double(13);
            track.bitrate = static_cast<int>(stmt.column_int(14));
            track.samplerate = static_cast<int>(stmt.column_int(15));
            track.channels = static_cast<int>(stmt.column_int(16));
            track.bpm = stmt.column_double(17);
            track.rating = static_cast<int>(stmt.column_int(18));
            track.cuepoint_engine = stmt.column_double(19);
            track.filesize = stmt.column_int(20);
            track.beats_version = stmt.column_text(21);
            track.beats = stmt.column_blob(22);
            index_by_id[track.id] = library.tracks.size();
            library.tracks.push_back(std::move(track));
        }
    }

    {
        SqliteStmt stmt(db,
                        "SELECT track_id, type, position, length, hotcue, label, color FROM cues");
        while (stmt.step()) {
            const auto track_id = stmt.column_int(0);
            auto it = index_by_id.find(track_id);
            if (it == index_by_id.end()) {
                continue;
            }
            MixxxCue cue;
            cue.type = static_cast<int>(stmt.column_int(1));
            cue.position_frames = engine_to_frames(stmt.column_double(2));
            cue.length_frames = stmt.column_double(3) / kEngineChannels;
            cue.hotcue = static_cast<int>(stmt.column_int(4));
            cue.label = stmt.column_text(5);
            cue.color = static_cast<uint32_t>(stmt.column_int(6));
            library.tracks[it->second].cues.push_back(std::move(cue));
        }
    }

    {
        SqliteStmt stmt(db, "SELECT id, track_id, type FROM track_analysis");
        while (stmt.step()) {
            const int analysis_id = static_cast<int>(stmt.column_int(0));
            const auto track_id = stmt.column_int(1);
            const int type = static_cast<int>(stmt.column_int(2));
            auto it = index_by_id.find(track_id);
            if (it == index_by_id.end()) {
                continue;
            }
            if (type == 1) {
                library.tracks[it->second].waveform_analysis_id = analysis_id;
            } else if (type == 2) {
                library.tracks[it->second].wavesummary_analysis_id = analysis_id;
            }
        }
    }

    {
        SqliteStmt stmt(db, "SELECT id, name, show FROM crates");
        while (stmt.step()) {
            MixxxCrate crate;
            crate.id = stmt.column_int(0);
            crate.name = stmt.column_text(1);
            crate.show = stmt.column_int(2) != 0;
            library.crates.push_back(std::move(crate));
        }
        SqliteStmt tracks(db, "SELECT crate_id, track_id FROM crate_tracks");
        std::unordered_map<int64_t, size_t> crate_index;
        for (size_t i = 0; i < library.crates.size(); ++i) {
            crate_index[library.crates[i].id] = i;
        }
        while (tracks.step()) {
            auto it = crate_index.find(tracks.column_int(0));
            if (it != crate_index.end()) {
                library.crates[it->second].track_ids.push_back(tracks.column_int(1));
            }
        }
    }

    {
        SqliteStmt stmt(db, "SELECT id, name, hidden FROM Playlists ORDER BY position, id");
        while (stmt.step()) {
            MixxxPlaylist playlist;
            playlist.id = stmt.column_int(0);
            playlist.name = stmt.column_text(1);
            playlist.hidden = static_cast<int>(stmt.column_int(2));
            library.playlists.push_back(std::move(playlist));
        }
        std::unordered_map<int64_t, size_t> playlist_index;
        for (size_t i = 0; i < library.playlists.size(); ++i) {
            playlist_index[library.playlists[i].id] = i;
        }
        SqliteStmt tracks(db,
                          "SELECT playlist_id, track_id FROM PlaylistTracks ORDER BY playlist_id, position, id");
        while (tracks.step()) {
            auto it = playlist_index.find(tracks.column_int(0));
            if (it != playlist_index.end()) {
                library.playlists[it->second].track_ids.push_back(tracks.column_int(1));
            }
        }
    }

    return library;
}

}  // namespace mte
