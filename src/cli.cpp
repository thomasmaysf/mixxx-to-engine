#include "cli.hpp"

#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace mte {
namespace {

std::filesystem::path home_dir() {
    if (const char* home = std::getenv("HOME")) {
        return home;
    }
    throw std::runtime_error("HOME is not set; pass --mixxx-db explicitly");
}

std::vector<std::string> split_csv(const std::string& value) {
    std::vector<std::string> out;
    std::stringstream ss(value);
    std::string item;
    while (std::getline(ss, item, ',')) {
        const auto start = item.find_first_not_of(" \t");
        const auto end = item.find_last_not_of(" \t");
        if (start == std::string::npos) {
            continue;
        }
        out.push_back(item.substr(start, end - start + 1));
    }
    return out;
}

std::string require_value(int argc, char** argv, int& i, const std::string& flag) {
    if (i + 1 >= argc) {
        throw std::runtime_error(flag + " requires a value");
    }
    return argv[++i];
}

}  // namespace

std::filesystem::path default_mixxx_db() {
    const auto home = home_dir();
    const auto flatpak = home / ".var/app/org.mixxx.Mixxx/.mixxx/mixxxdb.sqlite";
    if (std::filesystem::exists(flatpak)) {
        return flatpak;
    }
    return home / ".mixxx/mixxxdb.sqlite";
}

std::string usage_text() {
    return
        "mixxx-to-engine — export a Mixxx 2.5 library to Engine DJ without copying audio\n"
        "\n"
        "Usage:\n"
        "  mixxx-to-engine --source-root <dir> --dest-root <dir> [options]\n"
        "\n"
        "Required:\n"
        "  --source-root <dir>     Mixxx music root, e.g. /home/thomasmay/Music\n"
        "  --dest-root <dir>       USB/drive root that already holds the same folders\n"
        "\n"
        "Options:\n"
        "  --mixxx-db <path>       Mixxx SQLite library (read-only).\n"
        "                          Default: ~/.var/app/org.mixxx.Mixxx/.mixxx/mixxxdb.sqlite\n"
        "                          Fallback: ~/.mixxx/mixxxdb.sqlite\n"
        "  --analysis-dir <dir>    Mixxx waveform analysis directory.\n"
        "                          Default: <mixxx-db-dir>/analysis\n"
        "  --schema <version>      Engine schema (default: 3.0.0).\n"
        "                          Valid: 1.6.0 1.7.1 1.9.1 1.11.1 1.13.0 1.13.1 1.13.2\n"
        "                                 1.15.0 1.17.0 1.18.0-desktop 1.18.0-os\n"
        "                                 2.18.0 2.20.1 2.20.2 2.20.3 2.21.0 2.21.1 2.21.2\n"
        "                                 3.0.0 3.0.1 3.0.2\n"
        "  --crates <name,...>     Export only these crate and/or playlist names.\n"
        "                          Default: visible crates (show=1) and user playlists (hidden=0)\n"
        "  --dry-run               Scan and print the plan without writing anything\n"
        "  --no-waveforms          Skip waveform decoding (metadata, cues, beatgrids only)\n"
        "  --quiet, -q             Suppress live progress output on stderr\n"
        "  --help                  Show this help\n"
        "  --version               Show version\n"
        "\n"
        "The tool never copies, modifies, or deletes audio files. Track paths in\n"
        "Engine Library/Database2/m.db point at the existing files under --dest-root.\n";
}

Options parse_args(int argc, char** argv) {
    Options opt;
    bool mixxx_db_set = false;
    bool analysis_dir_set = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            opt.help = true;
        } else if (arg == "--version") {
            opt.version = true;
        } else if (arg == "--dry-run") {
            opt.dry_run = true;
        } else if (arg == "--no-waveforms") {
            opt.no_waveforms = true;
        } else if (arg == "--quiet" || arg == "-q") {
            opt.quiet = true;
        } else if (arg == "--mixxx-db") {
            opt.mixxx_db = require_value(argc, argv, i, arg);
            mixxx_db_set = true;
        } else if (arg == "--analysis-dir") {
            opt.analysis_dir = require_value(argc, argv, i, arg);
            analysis_dir_set = true;
        } else if (arg == "--source-root") {
            opt.source_root = require_value(argc, argv, i, arg);
        } else if (arg == "--dest-root") {
            opt.dest_root = require_value(argc, argv, i, arg);
        } else if (arg == "--schema") {
            opt.schema = require_value(argc, argv, i, arg);
        } else if (arg == "--crates") {
            opt.crate_filter = split_csv(require_value(argc, argv, i, arg));
            if (opt.crate_filter.empty()) {
                throw std::runtime_error("--crates requires at least one name");
            }
        } else {
            throw std::runtime_error("unknown argument: " + arg);
        }
    }

    if (opt.help || opt.version) {
        return opt;
    }
    if (!mixxx_db_set) {
        opt.mixxx_db = default_mixxx_db();
    }
    if (!analysis_dir_set) {
        opt.analysis_dir = opt.mixxx_db.parent_path() / "analysis";
    }
    if (opt.source_root.empty()) {
        throw std::runtime_error("--source-root is required");
    }
    if (opt.dest_root.empty()) {
        throw std::runtime_error("--dest-root is required");
    }
    return opt;
}

}  // namespace mte
