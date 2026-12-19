#include "beats.hpp"
#include "protobuf_lite.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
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

double elapsed_ms(const std::chrono::steady_clock::time_point& start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

std::vector<uint8_t> raw_grid_v1(double bpm, double first_beat) {
    std::vector<uint8_t> blob(16);
    std::memcpy(blob.data(), &bpm, 8);
    std::memcpy(blob.data() + 8, &first_beat, 8);
    return blob;
}

}  // namespace

int main() {
    constexpr double kSampleRate = 44100.0;
    constexpr double kTwoHoursSec = 2.0 * 60.0 * 60.0;
    const auto two_hour_frames = static_cast<int64_t>(kTwoHoursSec * kSampleRate);

    {
        const auto blob = mte::encode_beatgrid(128.0, 0);
        auto beats = mte::MixxxBeats::decode(kSampleRate, "BeatGrid-2.0", blob);
        expect(beats.has_value(), "decode 128 BPM BeatGrid-2.0");
        if (beats) {
            expect(beats->num_beats_in_range(10.0, 10.0) == 0, "end == start returns 0");
            expect(beats->num_beats_in_range(20.0, 10.0) == 0, "end < start returns 0");
            const double length = kSampleRate * 60.0 / 128.0;
            expect(beats->num_beats_in_range(0.0, length) == 1, "one beat interval counted");
            expect(std::fabs(beats->find_n_beats_from(0.0, 5) - 4.0 * length) < 1e-6,
                   "find_n_beats_from(+5) is O(1) arithmetic");
            expect(std::fabs(beats->find_n_beats_from(4.0 * length, -4) - length) < 1e-6,
                   "find_n_beats_from(-4) walks back with Mixxx on-beat adjustment");

            std::vector<djinterop::beatgrid_marker> grid;
            const auto start = std::chrono::steady_clock::now();
            const bool ok = mte::try_make_engine_beatgrid(*beats, 0.0, two_hour_frames, grid);
            const double ms = elapsed_ms(start);
            expect(ok && grid.size() >= 2, "2-hour BeatGrid converts");
            expect(ms < 1.0, "2-hour BeatGrid try_make_engine_beatgrid < 1 ms");
            if (ms >= 1.0) {
                std::cerr << "  elapsed " << ms << " ms\n";
            }
        }
    }

    {
        std::vector<int32_t> frames;
        frames.reserve(16000);
        const int32_t step = 20672;
        for (int i = 0; i < 16000; ++i) {
            frames.push_back(i * step);
        }
        const auto blob = mte::encode_beatmap(frames);
        auto beats = mte::MixxxBeats::decode(kSampleRate, "BeatMap-1.0", blob);
        expect(beats.has_value(), "decode 16000-beat BeatMap");
        if (beats) {
            expect(beats->num_beats_in_range(0.0, 10.0 * step) == 10, "BeatMap range uses binary search");
            expect(std::fabs(beats->find_n_beats_from(0.0, 100) - 99.0 * step) < 1e-6,
                   "BeatMap find_n_beats_from(+100)");
            std::vector<djinterop::beatgrid_marker> grid;
            const auto start = std::chrono::steady_clock::now();
            const bool ok = mte::try_make_engine_beatgrid(
                *beats, 0.0, static_cast<int64_t>(frames.back()) + step, grid);
            const double ms = elapsed_ms(start);
            expect(ok && grid.size() >= 2, "16000-beat BeatMap converts");
            expect(ms < 1.0, "16000-beat BeatMap try_make_engine_beatgrid < 1 ms");
            if (ms >= 1.0) {
                std::cerr << "  elapsed " << ms << " ms\n";
            }
        }
    }

    {
        // Tiny beat length: previously last never reached end and the O(N^2)
        // loop ran toward the 1,000,000 cap.
        const auto blob = raw_grid_v1(1.0e12, 0.0);
        auto beats = mte::MixxxBeats::decode(kSampleRate, "BeatGrid-1.0", blob);
        expect(beats.has_value(), "decode degenerate tiny-length BeatGrid");
        if (beats) {
            std::vector<djinterop::beatgrid_marker> grid;
            const auto start = std::chrono::steady_clock::now();
            const bool ok = mte::try_make_engine_beatgrid(*beats, 0.0, two_hour_frames, grid);
            const double ms = elapsed_ms(start);
            expect(!ok, "degenerate tiny-length BeatGrid is rejected");
            expect(ms < 1.0, "degenerate BeatGrid try_make_engine_beatgrid < 1 ms");
            if (ms >= 1.0) {
                std::cerr << "  elapsed " << ms << " ms\n";
            }
        }
    }

    {
        const double nan = std::nan("");
        const auto blob = raw_grid_v1(nan, 0.0);
        auto beats = mte::MixxxBeats::decode(kSampleRate, "BeatGrid-1.0", blob);
        expect(!beats.has_value(), "NaN BPM BeatGrid is rejected at decode");
    }

    {
        const auto blob = mte::encode_beatmap({0, 100, 100, 200});
        auto beats = mte::MixxxBeats::decode(kSampleRate, "BeatMap-1.0", blob);
        expect(!beats.has_value(), "non-increasing BeatMap is rejected at decode");
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All beat tests passed\n";
    return 0;
}
