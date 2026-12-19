#include "cli.hpp"
#include "engine_writer.hpp"
#include "export_job.hpp"
#include "fixture.hpp"
#include "path_mapper.hpp"
#include "sqlite_util.hpp"

#include <djinterop/djinterop.hpp>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <vector>

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& message) {
    if (!cond) {
        std::cerr << "FAIL: " << message << "\n";
        ++g_failures;
    } else {
        std::cout << "PASS: " << message << "\n";
    }
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string shell_quote(const std::string& value) {
    std::string out = "'";
    for (char c : value) {
        if (c == '\'') {
            out += "'\\''";
        } else {
            out += c;
        }
    }
    out += "'";
    return out;
}

int run_cli(const std::vector<std::string>& args,
            const std::filesystem::path& stdout_path,
            const std::filesystem::path& stderr_path) {
    std::ostringstream cmd;
    cmd << shell_quote(MIXXX_TO_ENGINE_BIN);
    for (const auto& arg : args) {
        cmd << ' ' << shell_quote(arg);
    }
    cmd << " >" << shell_quote(stdout_path.string())
        << " 2>" << shell_quote(stderr_path.string());
    const int status = std::system(cmd.str().c_str());
    if (status == -1) {
        return -1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return 1;
}

}  // namespace

int main() {
    const auto root = std::filesystem::temp_directory_path() / "mixxx-to-engine-test";
    const auto paths = fixture::create(root);

    const auto dest_flac_before = read_file(paths.dest_root / "Lossless" / "alpha.flac");
    const auto dest_mp3_before = read_file(paths.dest_root / "Mp3" / "beta.mp3");
    const auto mixxx_before = std::filesystem::file_size(paths.mixxx_db);
    const auto mixxx_mtime = std::filesystem::last_write_time(paths.mixxx_db);

    expect(mte::usage_text().find("--quiet") != std::string::npos, "help documents --quiet");
    expect(mte::usage_text().find("-q") != std::string::npos, "help documents -q");

    {
        char arg0[] = "mixxx-to-engine";
        char source[] = "--source-root";
        char source_val[] = "/tmp/source";
        char dest[] = "--dest-root";
        char dest_val[] = "/tmp/dest";
        char quiet[] = "--quiet";
        char* argv[] = {arg0, source, source_val, dest, dest_val, quiet};
        const auto parsed = mte::parse_args(6, argv);
        expect(parsed.quiet, "parse --quiet");
    }
    {
        char arg0[] = "mixxx-to-engine";
        char source[] = "--source-root";
        char source_val[] = "/tmp/source";
        char dest[] = "--dest-root";
        char dest_val[] = "/tmp/dest";
        char quiet[] = "-q";
        char* argv[] = {arg0, source, source_val, dest, dest_val, quiet};
        const auto parsed = mte::parse_args(6, argv);
        expect(parsed.quiet, "parse -q");
    }

    {
        mte::PathMapper mapper(paths.source_root, paths.dest_root);
        std::string reason;
        auto mapped = mapper.map_track_path(paths.source_root / "Lossless" / "alpha.flac", reason);
        expect(mapped.has_value(), "mapper finds dest flac");
        if (mapped) {
            expect(mapped->engine_relative_path == "../Lossless/alpha.flac",
                   "mapper engine relative path");
        }
        mapped = mapper.map_track_path(paths.source_root / "Lossy" / "missing.ogg", reason);
        expect(!mapped.has_value(), "mapper skips missing dest file");
        mapped = mapper.map_track_path("/tmp/outside/track.flac", reason);
        expect(!mapped.has_value(), "mapper skips path outside source root");

        const auto dest_only = paths.dest_root / "Lossless" / "dest-only.flac";
        {
            std::ofstream out(dest_only, std::ios::binary);
            out << "FAKEAUDIO:dest-only";
        }
        mapped = mapper.map_track_path(paths.source_root / "Lossless" / "dest-only.flac", reason);
        expect(mapped.has_value(), "mapper uses dest exists() without requiring the source file");
        std::filesystem::remove(dest_only);
    }

    // Seed an existing Engine DB so backup/swap is exercised.
    {
        const auto existing = paths.dest_root / "Engine Library";
        std::filesystem::create_directories(existing);
        auto db = djinterop::engine::create_database(
            existing, djinterop::engine::engine_schema::schema_3_0_0);
        djinterop::track_snapshot snap;
        snap.relative_path = "../old.mp3";
        snap.title = "Old";
        db.create_track(snap);
    }

    mte::Options dry;
    dry.mixxx_db = paths.mixxx_db;
    dry.analysis_dir = paths.analysis_dir;
    dry.source_root = paths.source_root;
    dry.dest_root = paths.dest_root;
    dry.schema = "3.0.0";
    dry.dry_run = true;
    dry.quiet = true;
    expect(mte::run_export(dry) == 0, "dry-run succeeds");
    expect(read_file(paths.dest_root / "Lossless" / "alpha.flac") == dest_flac_before,
           "dry-run leaves dest audio untouched");

    mte::Options opt = dry;
    opt.dry_run = false;
    opt.quiet = true;
    expect(mte::run_export(opt) == 0, "export succeeds");

    expect(read_file(paths.dest_root / "Lossless" / "alpha.flac") == dest_flac_before,
           "export does not modify dest flac");
    expect(read_file(paths.dest_root / "Mp3" / "beta.mp3") == dest_mp3_before,
           "export does not modify dest mp3");
    expect(std::filesystem::file_size(paths.mixxx_db) == mixxx_before, "Mixxx DB size unchanged");
    expect(std::filesystem::last_write_time(paths.mixxx_db) == mixxx_mtime, "Mixxx DB mtime unchanged");
    expect(!std::filesystem::exists(paths.dest_root / "mixxx-export"),
           "does not create mixxx-export folder");

    const auto engine_dir = paths.dest_root / "Engine Library";
    const auto mdb = engine_dir / "Database2" / "m.db";
    expect(std::filesystem::exists(mdb), "wrote Engine Library/Database2/m.db");

    auto sql = mte::SqliteDb::open_readwrite(mdb);
    expect(sql.query_text("PRAGMA integrity_check") == "ok", "PRAGMA integrity_check");
    mte::SqliteStmt fk(sql, "PRAGMA foreign_key_check");
    expect(!fk.step(), "PRAGMA foreign_key_check");
    sql.close();

    auto db = djinterop::engine::load_database(engine_dir);
    db.verify();
    const auto tracks = db.tracks();
    expect(tracks.size() == 2, "exported two playable tracks");

    bool saw_alpha = false;
    bool saw_beta = false;
    for (const auto& track : tracks) {
        const auto snap = track.snapshot();
        if (snap.title && *snap.title == "Alpha") {
            saw_alpha = true;
            expect(snap.relative_path && *snap.relative_path == "../Lossless/alpha.flac",
                   "alpha relative path");
            expect(snap.artist && *snap.artist == "Artist A", "alpha artist");
            expect(snap.album && *snap.album == "Album A", "alpha album");
            expect(snap.genre && *snap.genre == "House", "alpha genre");
            expect(snap.comment && *snap.comment == "fixture", "alpha comment");
            expect(snap.composer && *snap.composer == "Composer", "alpha composer");
            expect(snap.year && *snap.year == 2020, "alpha year");
            expect(snap.bpm && std::fabs(*snap.bpm - 128.0) < 0.01, "alpha bpm");
            expect(snap.key && *snap.key == djinterop::musical_key::a_minor, "alpha key");
            expect(snap.bitrate && *snap.bitrate == 320, "alpha bitrate");
            expect(!snap.beatgrid.empty(), "alpha beatgrid present");
            if (snap.beatgrid.size() >= 2) {
                expect(snap.beatgrid.front().index == -4, "alpha beatgrid starts at index -4");
                const double spb = (snap.beatgrid[1].sample_offset - snap.beatgrid[0].sample_offset) /
                                   (snap.beatgrid[1].index - snap.beatgrid[0].index);
                expect(std::fabs(spb - (44100.0 * 60.0 / 128.0)) < 1.0,
                       "alpha beatgrid spacing matches 128 BPM");
            }
            expect(snap.hot_cues.size() >= 1 && snap.hot_cues[0].has_value(), "alpha hot cue");
            if (snap.hot_cues.size() >= 1 && snap.hot_cues[0]) {
                expect(snap.hot_cues[0]->label == "Intro", "alpha hot cue label");
                expect(std::fabs(snap.hot_cues[0]->sample_offset - 44100.0) < 1.0,
                       "alpha hot cue converted from engine samples to frames");
            }
            expect(snap.loops.size() >= 2 && snap.loops[1].has_value(), "alpha loop");
            if (snap.loops.size() >= 2 && snap.loops[1]) {
                expect(snap.loops[1]->label == "Break", "alpha loop label");
                expect(std::fabs(snap.loops[1]->start_sample_offset - 88200.0) < 1.0, "alpha loop start");
                expect(std::fabs(snap.loops[1]->end_sample_offset - 132300.0) < 1.0, "alpha loop end");
            }
            expect(snap.waveform.size() == 1024, "alpha overview waveform has 1024 entries");
        }
        if (snap.title && *snap.title == "Beta") {
            saw_beta = true;
            expect(snap.relative_path && *snap.relative_path == "../Mp3/beta.mp3", "beta relative path");
            expect(!snap.beatgrid.empty(), "beta beatmap exported as beatgrid");
            expect(snap.hot_cues.size() >= 1 && snap.hot_cues[0].has_value(), "beta hot cue");
            expect(!snap.waveform.empty(), "beta waveform summary exported");
        }
    }
    expect(saw_alpha && saw_beta, "found Alpha and Beta tracks");

    auto crate_root = db.root_crate_by_name("Mixxx");
    expect(crate_root.has_value(), "Mixxx root crate exists");
    if (crate_root) {
        auto warmup = crate_root->sub_crate_by_name("Warmup");
        expect(warmup.has_value(), "Warmup crate exported");
        if (warmup) {
            expect(warmup->tracks().size() == 2, "Warmup crate has 2 tracks");
        }
        expect(!crate_root->sub_crate_by_name("Hidden Crate").has_value(),
               "hidden crate was not exported");
    }

    auto playlist_root = db.root_playlist_by_name("Mixxx Playlists");
    expect(playlist_root.has_value(), "Mixxx Playlists root exists");
    if (playlist_root) {
        auto peak = playlist_root->sub_playlist_by_name("Peak Time");
        expect(peak.has_value(), "Peak Time playlist exported");
        if (peak) {
            expect(peak->tracks().size() == 2, "playlist duplicates were removed");
        }
        expect(!playlist_root->sub_playlist_by_name("History").has_value(),
               "hidden playlist was not exported");
    }

    mte::Options filtered = opt;
    filtered.crate_filter = {"Warmup"};
    filtered.dry_run = true;
    expect(mte::run_export(filtered) == 0, "crate filter dry-run succeeds");

    // Re-run should back up the previous m.db.
    expect(mte::run_export(opt) == 0, "second export succeeds");
    bool found_backup = false;
    const auto backup_dir = std::filesystem::temp_directory_path() / "mixxx-to-engine-backup";
    if (std::filesystem::exists(backup_dir)) {
        for (const auto& entry : std::filesystem::directory_iterator(backup_dir)) {
            if (entry.path().filename().string().rfind("m.db.", 0) == 0) {
                found_backup = true;
            }
        }
    }
    expect(found_backup, "existing m.db was backed up");

    const auto cli_out = root / "cli-stdout.txt";
    const auto cli_err = root / "cli-stderr.txt";
    const std::vector<std::string> dry_args = {
        "--mixxx-db", paths.mixxx_db.string(),
        "--analysis-dir", paths.analysis_dir.string(),
        "--source-root", paths.source_root.string(),
        "--dest-root", paths.dest_root.string(),
        "--dry-run",
    };
    expect(run_cli(dry_args, cli_out, cli_err) == 0, "CLI dry-run succeeds");
    const auto dry_err = read_file(cli_err);
    const auto dry_out = read_file(cli_out);
    expect(dry_err.find("Snapshotting and reading mixxxdb.sqlite") != std::string::npos,
           "dry-run reports snapshot/read progress");
    expect(dry_err.find("Loaded ") != std::string::npos &&
               dry_err.find(" tracks, ") != std::string::npos,
           "dry-run reports loaded track/crate/playlist counts");
    expect(dry_err.find("Scanning and mapping tracks") != std::string::npos,
           "dry-run reports scan/map progress");
    expect(dry_out.find("Dry run summary") != std::string::npos,
           "dry-run summary stays on stdout");

    auto quiet_args = dry_args;
    quiet_args.push_back("--quiet");
    expect(run_cli(quiet_args, cli_out, cli_err) == 0, "CLI --quiet dry-run succeeds");
    expect(read_file(cli_err).find("Snapshotting") == std::string::npos,
           "--quiet suppresses progress on stderr");
    expect(read_file(cli_out).find("Dry run summary") != std::string::npos,
           "--quiet still prints the stdout summary");

    quiet_args.back() = "-q";
    expect(run_cli(quiet_args, cli_out, cli_err) == 0, "CLI -q dry-run succeeds");
    expect(read_file(cli_err).find("Scanning and mapping") == std::string::npos,
           "-q suppresses scan progress");

    const std::vector<std::string> export_args = {
        "--mixxx-db", paths.mixxx_db.string(),
        "--analysis-dir", paths.analysis_dir.string(),
        "--source-root", paths.source_root.string(),
        "--dest-root", paths.dest_root.string(),
    };
    expect(run_cli(export_args, cli_out, cli_err) == 0, "CLI export succeeds");
    const auto export_err = read_file(cli_err);
    expect(export_err.find("Writing Engine Library database") != std::string::npos,
           "export reports database write progress");
    expect(export_err.find("Writing crates and playlists") != std::string::npos,
           "export reports crate/playlist write stage");
    expect(export_err.find("Running integrity verification") != std::string::npos,
           "export reports integrity verification");
    expect(export_err.find("Running atomic swap / backup") != std::string::npos,
           "export reports atomic swap/backup");

    auto quiet_export = export_args;
    quiet_export.push_back("--quiet");
    expect(run_cli(quiet_export, cli_out, cli_err) == 0, "CLI --quiet export succeeds");
    expect(read_file(cli_err).find("Writing Engine Library database") == std::string::npos,
           "--quiet suppresses export progress");

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All tests passed\n";
    return 0;
}
