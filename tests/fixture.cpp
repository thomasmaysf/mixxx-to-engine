#include "fixture.hpp"

#include "protobuf_lite.hpp"
#include "sqlite_util.hpp"
#include "waveform.hpp"

#include <fstream>
#include <stdexcept>

namespace fixture {
namespace {

void write_bytes(const std::filesystem::path& path, const std::vector<uint8_t>& data) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

void write_dummy_audio(const std::filesystem::path& path, const std::string& tag) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << "FAKEAUDIO:" << tag;
}

void bind_blob(sqlite3_stmt* stmt, int index, const std::vector<uint8_t>& blob) {
    sqlite3_bind_blob(stmt, index, blob.data(), static_cast<int>(blob.size()), SQLITE_TRANSIENT);
}

}  // namespace

Paths create(const std::filesystem::path& root) {
    std::filesystem::remove_all(root);
    Paths paths;
    paths.root = root;
    paths.mixxx_db = root / "mixxx" / "mixxxdb.sqlite";
    paths.analysis_dir = root / "mixxx" / "analysis";
    paths.source_root = root / "source";
    paths.dest_root = root / "dest";
    std::filesystem::create_directories(paths.analysis_dir);
    std::filesystem::create_directories(paths.source_root);
    std::filesystem::create_directories(paths.dest_root);

    const auto src_flac = paths.source_root / "Lossless" / "alpha.flac";
    const auto src_mp3 = paths.source_root / "Mp3" / "beta.mp3";
    const auto src_missing = paths.source_root / "Lossy" / "missing.ogg";
    const auto src_opus = paths.source_root / "complete" / "skip.opus";
    write_dummy_audio(src_flac, "alpha");
    write_dummy_audio(src_mp3, "beta");
    write_dummy_audio(src_missing, "missing");
    write_dummy_audio(src_opus, "opus");
    write_dummy_audio(paths.dest_root / "Lossless" / "alpha.flac", "alpha");
    write_dummy_audio(paths.dest_root / "Mp3" / "beta.mp3", "beta");
    write_dummy_audio(paths.dest_root / "complete" / "skip.opus", "opus");
    std::filesystem::create_directories(paths.dest_root / "Lossy");

    sqlite3* db = nullptr;
    std::filesystem::create_directories(paths.mixxx_db.parent_path());
    if (sqlite3_open(paths.mixxx_db.c_str(), &db) != SQLITE_OK) {
        throw std::runtime_error("failed to create fixture Mixxx DB");
    }

    const char* schema = R"SQL(
CREATE TABLE settings (name TEXT UNIQUE NOT NULL, value TEXT, locked INTEGER DEFAULT 0, hidden INTEGER DEFAULT 0);
INSERT INTO settings(name, value) VALUES ('mixxx.schema.version', '39');
CREATE TABLE track_locations (
  id INTEGER PRIMARY KEY, location varchar(512) UNIQUE, filename varchar(512),
  directory varchar(512), filesize INTEGER, fs_deleted INTEGER, needs_verification INTEGER);
CREATE TABLE library (
  id INTEGER PRIMARY KEY, artist TEXT, title TEXT, album TEXT, year TEXT, genre TEXT,
  tracknumber TEXT, location INTEGER, comment TEXT, duration FLOAT, bitrate INTEGER,
  samplerate INTEGER, cuepoint INTEGER, bpm FLOAT, channels INTEGER, mixxx_deleted INTEGER,
  rating INTEGER, key TEXT, composer TEXT, filetype TEXT, beats BLOB, beats_version TEXT,
  beats_sub_version TEXT, bpm_lock INTEGER, key_id INTEGER);
CREATE TABLE cues (
  id INTEGER PRIMARY KEY, track_id INTEGER, type INTEGER, position REAL, length REAL,
  hotcue INTEGER, label TEXT, color INTEGER);
CREATE TABLE crates (id INTEGER PRIMARY KEY, name TEXT UNIQUE, count INTEGER, show INTEGER, locked INTEGER);
CREATE TABLE crate_tracks (crate_id INTEGER, track_id INTEGER, UNIQUE(crate_id, track_id));
CREATE TABLE Playlists (id INTEGER PRIMARY KEY, name TEXT, position INTEGER, hidden INTEGER, locked INTEGER);
CREATE TABLE PlaylistTracks (id INTEGER PRIMARY KEY, playlist_id INTEGER, track_id INTEGER, position INTEGER);
CREATE TABLE track_analysis (
  id INTEGER PRIMARY KEY, track_id INTEGER, type INTEGER, description TEXT, version TEXT, data_checksum TEXT);
)SQL";
    char* err = nullptr;
    if (sqlite3_exec(db, schema, nullptr, nullptr, &err) != SQLITE_OK) {
        std::string message = err ? err : "schema failed";
        sqlite3_free(err);
        sqlite3_close(db);
        throw std::runtime_error(message);
    }

    auto insert_location = [&](int id, const std::filesystem::path& path, int size) {
        sqlite3_stmt* stmt = nullptr;
        sqlite3_prepare_v2(db,
                           "INSERT INTO track_locations(id, location, filename, directory, filesize, fs_deleted) "
                           "VALUES (?, ?, ?, ?, ?, 0)",
                           -1, &stmt, nullptr);
        sqlite3_bind_int(stmt, 1, id);
        sqlite3_bind_text(stmt, 2, path.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, path.filename().c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, path.parent_path().c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 5, size);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    };

    insert_location(1, src_flac, 16);
    insert_location(2, src_mp3, 16);
    insert_location(3, src_missing, 16);
    insert_location(4, src_opus, 16);

    const auto grid = mte::encode_beatgrid(128.0, 0);
    const auto map = mte::encode_beatmap({0, 20672, 41344, 62016, 82688});
    std::vector<int32_t> low(64), mid(64), high(64);
    for (int i = 0; i < 64; ++i) {
        low[i] = 40 + (i % 20);
        mid[i] = 80 + (i % 15);
        high[i] = 120 + (i % 10);
    }
    const auto wave = mte::encode_waveform(low, mid, high);
    write_bytes(paths.analysis_dir / "10", mte::qt_compress(wave));
    write_bytes(paths.analysis_dir / "11", mte::qt_compress(wave));

    auto insert_track = [&](int id, const char* title, const char* artist, const char* album,
                            const char* filetype, const std::vector<uint8_t>& beats,
                            const char* beats_version, double cue_engine) {
        sqlite3_stmt* stmt = nullptr;
        sqlite3_prepare_v2(db,
                           "INSERT INTO library(id, artist, title, album, year, genre, tracknumber, location, "
                           "comment, duration, bitrate, samplerate, cuepoint, bpm, channels, mixxx_deleted, "
                           "rating, key, composer, filetype, beats, beats_version, beats_sub_version, bpm_lock, key_id) "
                           "VALUES (?, ?, ?, ?, '2020', 'House', '3', ?, 'fixture', 8.0, 320, 44100, ?, 128.0, 2, 0, "
                           "4, 'Am', 'Composer', ?, ?, ?, '', 0, 22)",
                           -1, &stmt, nullptr);
        sqlite3_bind_int(stmt, 1, id);
        sqlite3_bind_text(stmt, 2, artist, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, title, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, album, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 5, id);
        sqlite3_bind_double(stmt, 6, cue_engine);
        sqlite3_bind_text(stmt, 7, filetype, -1, SQLITE_TRANSIENT);
        bind_blob(stmt, 8, beats);
        sqlite3_bind_text(stmt, 9, beats_version, -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    };

    insert_track(1, "Alpha", "Artist A", "Album A", "flac", grid, "BeatGrid-2.0", 0);
    insert_track(2, "Beta", "Artist B", "Album B", "mp3", map, "BeatMap-1.0", 0);
    insert_track(3, "Missing", "Artist C", "Album C", "ogg", grid, "BeatGrid-2.0", -1);
    insert_track(4, "Opus", "Artist D", "Album D", "opus", grid, "BeatGrid-2.0", -1);

    sqlite3_exec(db,
                 "INSERT INTO cues(track_id, type, position, length, hotcue, label, color) VALUES "
                 "(1, 2, 0, 0, -1, '', 0),"
                 "(1, 1, 88200, 0, 0, 'Intro', 12930056),"
                 "(1, 4, 176400, 88200, 1, 'Break', 3327556),"
                 "(2, 1, 44100, 0, 0, 'Drop', 16711680);",
                 nullptr, nullptr, nullptr);

    sqlite3_exec(db,
                 "INSERT INTO crates(id, name, count, show, locked) VALUES "
                 "(1, 'Warmup', 2, 1, 0),"
                 "(2, 'Hidden Crate', 1, 0, 0);"
                 "INSERT INTO crate_tracks(crate_id, track_id) VALUES (1, 1),(1, 2),(2, 1);"
                 "INSERT INTO Playlists(id, name, position, hidden, locked) VALUES "
                 "(1, 'Peak Time', 1, 0, 0),"
                 "(2, 'History', 2, 2, 0);"
                 "INSERT INTO PlaylistTracks(playlist_id, track_id, position) VALUES "
                 "(1, 2, 1),(1, 1, 2),(1, 1, 3),(2, 1, 1);"
                 "INSERT INTO track_analysis(id, track_id, type, description, version, data_checksum) VALUES "
                 "(10, 1, 1, 'waveform', 'Waveform-5.0', '0'),"
                 "(11, 2, 2, 'waveform summary', 'WaveformSummary-5.0', '0');",
                 nullptr, nullptr, nullptr);

    sqlite3_close(db);
    return paths;
}

}  // namespace fixture
