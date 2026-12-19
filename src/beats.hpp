#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <djinterop/performance_data.hpp>

namespace mte {

class MixxxBeats {
public:
    static std::optional<MixxxBeats> decode(double sample_rate,
                                            const std::string& version,
                                            const std::vector<uint8_t>& blob);

    double first_beat() const;
    double find_closest_beat(double frame) const;
    int num_beats_in_range(double start, double end) const;
    double find_n_beats_from(double position, int beats) const;
    double find_prev_beat(double frame) const;
    bool valid() const { return sample_rate_ > 0 && bpm_ > 0; }

private:
    double sample_rate_ = 0;
    double bpm_ = 0;
    double first_marker_ = 0;
    std::vector<double> map_frames_;
    bool is_map_ = false;

    double beat_length() const;
    double beat_length_near(double frame) const;
    double next_beat_at_or_after(double frame) const;
    double prev_beat_before(double frame) const;
    bool usable_beat_length(double length) const;
    long long next_beat_index(double frame) const;
    double frame_at_beat_index(long long index) const;
};

bool try_make_engine_beatgrid(const MixxxBeats& beats,
                              std::optional<double> main_cue_frames,
                              int64_t frame_count,
                              std::vector<djinterop::beatgrid_marker>& out);

}  // namespace mte
