#pragma once

#include <filesystem>
#include <string>

namespace fixture {

struct Paths {
    std::filesystem::path root;
    std::filesystem::path mixxx_db;
    std::filesystem::path analysis_dir;
    std::filesystem::path source_root;
    std::filesystem::path dest_root;
};

Paths create(const std::filesystem::path& root);

}  // namespace fixture
