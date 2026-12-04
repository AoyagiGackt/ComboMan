/**
 * @file FrameLimiter.cpp
 * @brief フレームの速さをそろえる待ちの実装
 */
#include "FrameLimiter.h"
#include "EngineConstants.h"
#include <cstdint>
#include <thread>

namespace engine {
namespace {
constexpr float kFpsMargin = 65.0f; // これより速いフレームだけ待つ（目標より少し遅いフレームまで待つと、かえって遅れる）
constexpr float kMicrosecondsPerSecond = 1000000.0f; // 1秒のマイクロ秒
constexpr std::chrono::microseconds kSleepStep(1); // 目標の時間に満ちるまで繰り返す短い眠り
} // namespace

/** @brief 測り始める */
void FrameLimiter::Reset() {
    reference_ = std::chrono::steady_clock::now();
}

/** @brief 1フレームの目標の時間に満ちるまで待つ */
void FrameLimiter::Wait() {
    if (!enabled_) {
        return;
    }
    const std::chrono::microseconds minTime(static_cast<uint64_t>(kMicrosecondsPerSecond / engineConstants::kTargetFps));
    const std::chrono::microseconds minCheckTime(static_cast<uint64_t>(kMicrosecondsPerSecond / kFpsMargin));
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - reference_);
    // 目標より速く終わったフレームだけ、目標の時間になるまで短い眠りを繰り返す
    if (elapsed < minCheckTime) {
        while (std::chrono::steady_clock::now() - reference_ < minTime) {
            std::this_thread::sleep_for(kSleepStep);
        }
    }
    reference_ = std::chrono::steady_clock::now();
}

} // namespace engine
