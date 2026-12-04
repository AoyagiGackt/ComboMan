/**
 * @file GamepadRumble.cpp
 * @brief ゲームパッドの振動を制御する
 */
#include "GamepadRumble.h"
#include "Input.h"
#include <algorithm>
#include <chrono>
#include <cmath>
namespace engine {
namespace {
constexpr DWORD kUserIndex = 0; // 震わせるパッド（1台目）
constexpr float kMotorMaximum = 65535.0f; // XInput のモーターの強さの最大値
}
/** @brief すべての振動要求が同じモーター出力を更新するための共有インスタンスを返す */
GamepadRumble* GamepadRumble::GetInstance() {
    static GamepadRumble sInstance;
    return &sInstance;
}
/** @brief 前回この関数を呼んでからの経過秒数を返す、初回は 0 */
float GamepadRumble::RealDeltaSeconds() {
    const auto now = std::chrono::steady_clock::now();
    static auto sPrevious = now;
    const float elapsed = std::chrono::duration<float>(now - sPrevious).count();
    sPrevious = now;
    return elapsed;
}
/** @brief 両モーターの強さを 0〜1 に収め継続中の振動と重なる場合はモーターごとに強い方を採用する */
void GamepadRumble::Request(float low, float high, float seconds) {
    if (!enabled_ || !std::isfinite(low) || !std::isfinite(high) || !std::isfinite(seconds) || seconds <= 0.0f) {
        return;
    }
    // 減衰後の強さと新しい強さを比較する
    const float ratio = durationSeconds_ > 0.0f ? remainingSeconds_ / durationSeconds_ : 0.0f;
    low_ = (std::max)(low_ * ratio, std::clamp(low, 0.0f, 1.0f));
    high_ = (std::max)(high_ * ratio, std::clamp(high, 0.0f, 1.0f));
    durationSeconds_ = (std::max)(remainingSeconds_, seconds);
    remainingSeconds_ = durationSeconds_;
    Send(low_, high_);
}
/** @brief 経過秒数を残り時間から引き残り時間の割合に応じて出力を下げる */
void GamepadRumble::Update(float realDeltaSeconds) {
    if (remainingSeconds_ <= 0.0f || !std::isfinite(realDeltaSeconds) || realDeltaSeconds <= 0.0f) {
        return;
    }
    remainingSeconds_ = (std::max)(0.0f, remainingSeconds_ - realDeltaSeconds);
    const float ratio = remainingSeconds_ / durationSeconds_;
    Send(low_ * ratio, high_ * ratio);
}
/** @brief 残り時間を破棄し両モーターの出力を 0 にする */
void GamepadRumble::Stop() {
    low_ = 0.0f;
    high_ = 0.0f;
    remainingSeconds_ = 0.0f;
    durationSeconds_ = 0.0f;
    Send(0.0f, 0.0f);
}
/** @brief 無効に切り替えると進行中の振動も停止する */
void GamepadRumble::SetEnabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled_) {
        Stop();
    }
}
/** @brief 新しい振動要求を受け付ける状態かを返す */
bool GamepadRumble::IsEnabled() const {
    return enabled_;
}
/** @brief 両モーターの出力を16ビットに換算し前回と同じ値なら再送を省く */
void GamepadRumble::Send(float low, float high) {
    const auto lowValue = static_cast<uint16_t>(low * kMotorMaximum);
    const auto highValue = static_cast<uint16_t>(high * kMotorMaximum);
    if (lowValue == sentLow_ && highValue == sentHigh_) {
        return;
    }
    XINPUT_VIBRATION vibration {};
    vibration.wLeftMotorSpeed = lowValue;
    vibration.wRightMotorSpeed = highValue;
    XInputSetState(kUserIndex, &vibration);
    sentLow_ = lowValue;
    sentHigh_ = highValue;
}
} // namespace engine
