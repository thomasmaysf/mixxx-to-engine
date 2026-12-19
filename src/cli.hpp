#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mte {

struct Options {
    std::filesystem::path mixxx_db;
    std::filesystem::path analysis_dir;
    std::filesystem::path source_root;
    std::filesystem::path dest_root;
    std::string schema = "3.0.0";
    std::vector<std::string> crate_filter;
    bool dry_run = false;
    bool no_waveforms = false;
    bool quiet = false;
    bool help = false;
    bool version = false;
};

std::filesystem::path default_mixxx_db();
std::string usage_text();
Options parse_args(int argc, char** argv);

}  // namespace mte
