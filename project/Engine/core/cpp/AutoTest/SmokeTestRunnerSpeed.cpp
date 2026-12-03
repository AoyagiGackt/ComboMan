/**
 * @file SmokeTestRunnerSpeed.cpp
 * @brief 自動テストプレイの速回しの速さ（キーで上げ下げ・窓の題名に出す・選んだ速さを覚える）を実装するファイル
 * @note SmokeTestRunner の速さまわりだけを SmokeTestRunner.cpp から分けて置いている（クラスは SmokeTestRunner のまま）
 */
#include "SmokeTestRunner.h"
#include "Input.h"
#include "Logger.h"
#include <Windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

namespace engine {

namespace {
constexpr int kAsyncKeyHeldBit = 0x8000; // GetAsyncKeyState で、今押されていることを表すビット
constexpr int kSpeedSteps[] = { 1, 2, 4, 8, 16, 32, SmokeTestRunner::kMaxUpdatesPerDraw }; // 速さのキーで切り替える段（この下に 等速 がある）
constexpr const char* kSpeedMemoryDirectory = "smoke_test";
constexpr const char* kSpeedMemoryPath = "smoke_test/test_speed.txt"; // 速さのキーで最後に選んだ速さ（次に始める時もこの速さ）
constexpr int kRealtimeSpeedValue = 0; // 覚えた速さのうち等速を表す値

/** @brief 前に速さのキーで選んだ速さを読む（無い・読めない時は空、kRealtimeSpeedValue は等速） */
std::optional<int> LoadRememberedSpeed() {
    std::ifstream file(kSpeedMemoryPath);
    int speed = -1;
    if (!(file >> speed) || speed < kRealtimeSpeedValue || speed > SmokeTestRunner::kMaxUpdatesPerDraw) {
        return std::nullopt;
    }
    return speed;
}

/** @brief 速さのキーで選んだ速さを覚える（等速は kRealtimeSpeedValue） */
void SaveRememberedSpeed(int speed) {
    std::error_code error;
    std::filesystem::create_directories(kSpeedMemoryDirectory, error);
    std::ofstream file(kSpeedMemoryPath, std::ios::trunc);
    file << speed << std::endl;
}
} // namespace

/** @brief 前に速さのキーで選んだ速さがあれば、それで始める（再生と --realtime の時は決まった速さのまま） */
void SmokeTestRunner::ApplyRememberedSpeed() {
    if (replay_.IsPlaying() || realtimeRequested_) {
        return;
    }
    if (const std::optional<int> remembered = LoadRememberedSpeed()) {
        if (*remembered == kRealtimeSpeedValue) {
            realtimeRequested_ = true;
        } else {
            updatesPerDraw_ = *remembered;
        }
    }
}

/** @brief PageUp / PageDown（テンキーの + / - でも可）で速回しの速さを上げ下げする */
void SmokeTestRunner::UpdateSpeedKeys() {
    // 再生で見つけた所を見せている間は等速のままにする
    if (input_ == nullptr || replayRealtime_) {
        return;
    }
    // ゲームの窓か起動役のコンソールが前に出ている時だけ読む
    // （DirectInput はゲームの窓が前に出ている時しか読めないので、Windows から直接読む）
    const HWND foreground = GetForegroundWindow();
    const bool focused = foreground != nullptr
        && (foreground == input_->GetWindowHandle() || foreground == static_cast<HWND>(launcherWindow_));
    const auto held = [focused](int primaryKey, int secondaryKey) {
        return focused && ((GetAsyncKeyState(primaryKey) & kAsyncKeyHeldBit) != 0 || (GetAsyncKeyState(secondaryKey) & kAsyncKeyHeldBit) != 0);
    };
    const bool upHeld = held(VK_PRIOR, VK_ADD);
    const bool downHeld = held(VK_NEXT, VK_SUBTRACT);
    const bool up = upHeld && !speedUpHeld_;
    const bool down = downHeld && !speedDownHeld_;
    speedUpHeld_ = upHeld;
    speedDownHeld_ = downHeld;
    if (up == down) {
        return;
    }
    if (up) {
        // 等速からは x1 へ、それ以外は今より大きい段のうち一番小さい段へ（一番上ならそのまま）
        if (realtimeRequested_) {
            realtimeRequested_ = false;
            updatesPerDraw_ = kSpeedSteps[0];
        } else {
            const auto next = std::upper_bound(std::begin(kSpeedSteps), std::end(kSpeedSteps), updatesPerDraw_);
            updatesPerDraw_ = next != std::end(kSpeedSteps) ? *next : kMaxUpdatesPerDraw;
        }
    } else if (!realtimeRequested_) {
        // x1 からは等速へ、それ以外は今より小さい段のうち一番大きい段へ
        const auto lower = std::lower_bound(std::begin(kSpeedSteps), std::end(kSpeedSteps), updatesPerDraw_);
        if (lower == std::begin(kSpeedSteps)) {
            realtimeRequested_ = true;
        } else {
            updatesPerDraw_ = *std::prev(lower);
        }
    }
    Logger::LogInfo(realtimeRequested_ ? std::string("[SmokeTest] 速さ: 等速")
                                       : "[SmokeTest] 速さ: x" + std::to_string(updatesPerDraw_));
    // 次の回・次に起動した時もこの速さで始める（再生で選んだ速さは覚えない）
    if (!replay_.IsPlaying()) {
        SaveRememberedSpeed(realtimeRequested_ ? kRealtimeSpeedValue : updatesPerDraw_);
    }
    ShowSpeedInTitle();
}

/** @brief 今の速さをウィンドウの題名に書き足す */
void SmokeTestRunner::ShowSpeedInTitle() {
    const HWND window = input_ != nullptr ? input_->GetWindowHandle() : nullptr;
    if (window == nullptr) {
        return;
    }
    // 元の題名は初めての時に覚え、以後はその後ろに今の速さと変え方を足す
    constexpr int kTitleCapacity = 256;
    if (baseWindowTitle_.empty()) {
        wchar_t title[kTitleCapacity] = {};
        GetWindowTextW(window, title, kTitleCapacity);
        baseWindowTitle_ = title;
    }
    // 再生で見つけた所を見せている間も等速と出す
    const std::wstring speed = WantsRealtime() ? std::wstring(L"等速") : L"x" + std::to_wstring(updatesPerDraw_);
    SetWindowTextW(window, (baseWindowTitle_ + L"  [自動テスト 速さ " + speed + L"  PageUp/PageDown で変更]").c_str());
}

} // namespace engine
