#pragma once

// Monotonic frame timer and optional frame pacer replacing WINMM timeGetTime().
// Reversed from Hg_ResetFrameTimer (VA 0x00465EB0), Hg_FrameTimer_Tick (VA 0x00465DF0),
// Hg_Clock_Reset (VA 0x00475340), Hg_Clock_ElapsedMs (VA 0x00475370), and target-ms table (VA 0x004E6148).

#include <chrono>
#include <cstdint>

namespace osaka::platform {

class MonotonicClock {
public:
    using Clock = std::chrono::steady_clock;

    MonotonicClock();

    void reset();

    // Advances the frame clock and returns delta time in seconds clamped to [0, max_dt_sec].
    // Updates the 60-frame rolling average matching Hg_FrameTimer_Tick (VA 0x00465DF0).
    double tick(double max_dt_sec = 0.1);

    // Sleeps remaining time if elapsed frame duration is below 1000 / target_fps ms.
    void pace_frame(double target_fps) const;

    double last_dt_seconds() const { return last_dt_sec_; }
    double last_raw_ms() const { return last_raw_ms_; }
    double avg_frame_ms() const { return avg_frame_ms_; }
    double avg_fps() const { return (avg_frame_ms_ > 1e-6) ? (1000.0 / avg_frame_ms_) : 0.0; }
    double total_seconds() const;
    uint64_t frame_count() const { return frame_count_; }

private:
    Clock::time_point start_time_;
    Clock::time_point last_tick_;
    double last_dt_sec_ = 0.0;
    double last_raw_ms_ = 0.0;
    double accum_ms_ = 0.0;
    double avg_frame_ms_ = 16.6667;
    uint32_t accum_frames_ = 0;
    uint64_t frame_count_ = 0;
};

} // namespace osaka::platform
