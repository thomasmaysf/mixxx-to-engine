#include "beats.hpp"

#include "protobuf_lite.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <djinterop/engine/engine.hpp>

namespace mte {
namespace {

constexpr double kSnapEpsilon = 0.01;

}  // namespace

std::optional<MixxxBeats> MixxxBeats::decode(double sample_rate,
                                             const std::string& version,
                                             const std::vector<uint8_t>& blob) {
    if (sample_rate <= 0 || version.empty() || blob.empty()) {
        return std::nullopt;
    }
    MixxxBeats beats;
    beats.sample_rate_ = sample_rate;

    if (version == "BeatGrid-2.0" || version == "BeatGrid-1.0") {
        ProtoBeatGrid grid;
        if (decode_beatgrid(blob, grid)) {
            beats.bpm_ = *grid.bpm;
            beats.first_marker_ = static_cast<double>(*grid.first_beat_frame);
        } else if (blob.size() == 16) {
            double bpm = 0;
            double first = 0;
            std::memcpy(&bpm, blob.data(), 8);
            std::memcpy(&first, blob.data() + 8, 8);
            beats.bpm_ = bpm;
            beats.first_marker_ = first;
        } else {
            return std::nullopt;
        }
        if (beats.bpm_ <= 0) {
            return std::nullopt;
        }
        return beats;
    }

    if (version == "BeatMap-1.0") {
        ProtoBeatMap map;
        if (!decode_beatmap(blob, map)) {
            return std::nullopt;
        }
        beats.is_map_ = true;
        for (int32_t frame : map.frames) {
            beats.map_frames_.push_back(static_cast<double>(frame));
        }
        const double span = beats.map_frames_.back() - beats.map_frames_.front();
        if (span <= 0) {
            return std::nullopt;
        }
        beats.bpm_ = 60.0 * sample_rate * static_cast<double>(beats.map_frames_.size() - 1) / span;
        beats.first_marker_ = beats.map_frames_.front();
        return beats;
    }

    return std::nullopt;
}

double MixxxBeats::beat_length() const {
    return sample_rate_ * 60.0 / bpm_;
}

double MixxxBeats::beat_length_near(double frame) const {
    if (!is_map_) {
        return beat_length();
    }
    if (frame <= map_frames_.front()) {
        return map_frames_[1] - map_frames_[0];
    }
    if (frame >= map_frames_.back()) {
        return map_frames_.back() - map_frames_[map_frames_.size() - 2];
    }
    auto it = std::lower_bound(map_frames_.begin(), map_frames_.end(), frame);
    if (it == map_frames_.begin()) {
        return map_frames_[1] - map_frames_[0];
    }
    return *it - *std::prev(it);
}

double MixxxBeats::next_beat_at_or_after(double frame) const {
    if (!is_map_) {
        const double length = beat_length();
        const double n = std::ceil((frame - first_marker_) / length - 1e-9);
        return first_marker_ + n * length;
    }
    auto it = std::lower_bound(map_frames_.begin(), map_frames_.end(), frame - 1e-6);
    if (it != map_frames_.end()) {
        return *it;
    }
    const double last_len = map_frames_.back() - map_frames_[map_frames_.size() - 2];
    const double extra = std::ceil((frame - map_frames_.back()) / last_len - 1e-9);
    return map_frames_.back() + extra * last_len;
}

double MixxxBeats::prev_beat_before(double frame) const {
    const double next = next_beat_at_or_after(frame);
    if (std::fabs(next - frame) <= 1e-6) {
        return next_beat_at_or_after(frame - beat_length_near(frame) * 0.5);
    }
    if (!is_map_) {
        return next - beat_length();
    }
    auto it = std::lower_bound(map_frames_.begin(), map_frames_.end(), frame - 1e-6);
    if (it == map_frames_.begin()) {
        return map_frames_.front() - (map_frames_[1] - map_frames_[0]);
    }
    if (it == map_frames_.end()) {
        if (frame > map_frames_.back() + 1e-6) {
            const double last_len = map_frames_.back() - map_frames_[map_frames_.size() - 2];
            const double prev = next - last_len;
            return prev;
        }
        return map_frames_.back();
    }
    return *std::prev(it);
}

double MixxxBeats::first_beat() const {
    return next_beat_at_or_after(0.0);
}

double MixxxBeats::find_prev_beat(double frame) const {
    // Mixxx findNthBeat(position, -1): previous beat strictly before position,
    // unless position is exactly on a beat, in which case the beat before it.
    const double next = next_beat_at_or_after(frame);
    if (std::fabs(next - frame) <= 1e-6) {
        return prev_beat_before(frame);
    }
    return prev_beat_before(next);
}

double MixxxBeats::find_closest_beat(double frame) const {
    const double next = next_beat_at_or_after(frame);
    const double prev = find_prev_beat(frame + 1e-7);
    if (!std::isfinite(prev)) {
        return next;
    }
    return (next - frame > frame - prev) ? prev : next;
}

double MixxxBeats::find_n_beats_from(double position, int beats) const {
    if (beats == 0) {
        return position;
    }
    double pos = next_beat_at_or_after(position);
    if (beats > 0) {
        // Mixxx findNthBeat: if n>0, decrement then advance. findNthBeat(pos, 1)
        // is the next beat at or after pos.
        for (int i = 1; i < beats; ++i) {
            pos = next_beat_at_or_after(pos + 1e-4);
        }
        return pos;
    }
    if (std::fabs(pos - position) <= 1e-6) {
        // On a beat: Mixxx adds 1 to negative n before iterating.
        ++beats;
    }
    while (beats < 0) {
        pos = prev_beat_before(pos);
        ++beats;
    }
    return pos;
}

int MixxxBeats::num_beats_in_range(double start, double end) const {
    double snapped = start;
    const double closest = find_closest_beat(start);
    const double length = beat_length_near(start);
    if (length > 0 && std::fabs(closest - start) / length < kSnapEpsilon) {
        snapped = closest;
    }

    double last = 0;
    int i = 1;
    while (last < end) {
        last = find_n_beats_from(snapped, i);
        if (i > 1000000) {
            break;
        }
        ++i;
    }
    return i - 2;
}

bool try_make_engine_beatgrid(const MixxxBeats& beats,
                              std::optional<double> main_cue_frames,
                              int64_t frame_count,
                              std::vector<djinterop::beatgrid_marker>& out) {
    if (!beats.valid() || frame_count <= 0) {
        return false;
    }

    const double first_beat = beats.first_beat();
    const double cue = main_cue_frames.value_or(first_beat);
    const double cue_beat = beats.find_closest_beat(cue);
    int num_beats_to_cue = beats.num_beats_in_range(first_beat, cue_beat);
    if (num_beats_to_cue < 0) {
        num_beats_to_cue = 0;
    }
    const double first_bar = beats.find_n_beats_from(cue_beat, -1 * (num_beats_to_cue & ~0x3));
    const double last_beat = beats.find_prev_beat(static_cast<double>(frame_count));
    const int num_beats = beats.num_beats_in_range(first_bar, last_beat);
    if (num_beats <= 0) {
        // Constant-tempo fallback: first beat to last beat before the end.
        const int fallback_beats = beats.num_beats_in_range(first_beat, last_beat);
        if (fallback_beats <= 0) {
            return false;
        }
        std::vector<djinterop::beatgrid_marker> grid{
            {0, first_beat},
            {fallback_beats, last_beat},
        };
        try {
            out = djinterop::engine::normalize_beatgrid(std::move(grid), frame_count);
        } catch (const std::exception&) {
            return false;
        }
        return out.size() >= 2;
    }

    std::vector<djinterop::beatgrid_marker> grid{
        {0, first_bar},
        {num_beats, last_beat},
    };
    try {
        out = djinterop::engine::normalize_beatgrid(std::move(grid), frame_count);
    } catch (const std::exception&) {
        return false;
    }
    return out.size() >= 2;
}

}  // namespace mte
