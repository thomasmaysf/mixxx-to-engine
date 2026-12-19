#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mte {

struct MixxxCue {
    int type = 0;
    double position_frames = -1;
    double length_frames = 0;
    int hotcue = -1;
    std::string label;
    uint32_t color = 0;
};

struct MixxxTrack {
    int64_t id = 0;
    std::string location;
    std::string title;
    std::string artist;
    std::string album;
    std::string genre;
    std::string year;
    std::string comment;
    std::string composer;
    std::string tracknumber;
    std::string filetype;
    std::string key_text;
    int key_id = 0;
    double duration_sec = 0;
    int bitrate = 0;
    int samplerate = 0;
    int channels = 2;
    double bpm = 0;
    int rating = 0;
    double cuepoint_engine = -1;
    int64_t filesize = 0;
    std::string beats_version;
    std::vector<uint8_t> beats;
    std::vector<MixxxCue> cues;
    std::optional<int> waveform_analysis_id;
    std::optional<int> wavesummary_analysis_id;
};

struct MixxxCrate {
    int64_t id = 0;
    std::string name;
    bool show = true;
    std::vector<int64_t> track_ids;
};

struct MixxxPlaylist {
    int64_t id = 0;
    std::string name;
    int hidden = 0;
    std::vector<int64_t> track_ids;
};

struct MixxxLibrary {
    int schema_version = 0;
    std::vector<MixxxTrack> tracks;
    std::vector<MixxxCrate> crates;
    std::vector<MixxxPlaylist> playlists;
};

MixxxLibrary read_mixxx_library(const std::filesystem::path& snapshot_db);

}  // namespace mte
