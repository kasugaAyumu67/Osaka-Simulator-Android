#include "platform/clock.h"

#include <algorithm>
#include <thread>

namespace osaka::platform {

MonotonicClock::MonotonicClock() {
    reset();
}

void MonotonicClock::reset() {
    const auto now = Clock::now();
    start_time_ = now;
    last_tick_ = now;
    last_dt_sec_ = 0.0;
    last_raw_ms_ = 0.0;
    accum_ms_ = 0.0;
    avg_frame_ms_ = 16.6667;
    accum_frames_ = 0;
    frame_count_ = 0;
}

double MonotonicClock::tick(double max_dt_sec) {
    const auto now = Clock::now();
    const double raw_ms = std::chrono::duration<double, std::milli>(now - last_tick_).count();
    last_tick_ = now;

    last_raw_ms_ = std::max(0.0, raw_ms);
    last_dt_sec_ = std::clamp(last_raw_ms_ * 0.001, 0.0, max_dt_sec);
    ++frame_count_;

    // 60-frame rolling average matching Hg_FrameTimer_Tick (VA 0x00465DF0).
    accum_ms_ += last_raw_ms_;
    ++accum_frames_;
    if (accum_frames_ >= 60u) {
        avg_frame_ms_ = accum_ms_ / static_cast<double>(accum_frames_);
        accum_ms_ = 0.0;
        accum_frames_ = 0;
    }

    return last_dt_sec_;
}

void MonotonicClock::pace_frame(double target_fps) const {
    if (target_fps <= 0.0) {
        return;
    }
    const auto target_dur = std::chrono::duration<double>(1.0 / target_fps);
    const auto elapsed = Clock::now() - last_tick_;
    if (elapsed < target_dur) {
        std::this_thread::sleep_for(target_dur - elapsed);
    }
}

double MonotonicClock::total_seconds() const {
    return std::chrono::duration<double>(Clock::now() - start_time_).count();
}

} // namespace osaka::platform
