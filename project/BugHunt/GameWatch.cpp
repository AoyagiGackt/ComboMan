/** @file GameWatch.cpp
 * @brief ゲームが固まっていないかを外から見る処理の実装
 */
#include "GameWatch.h"
#include <DbgHelp.h>
#include <algorithm>

#pragma comment(lib, "Dbghelp.lib")

namespace bugHunt {
namespace {
constexpr std::chrono::minutes kHangLimit { 2 }; // 一番長い読み込みより十分に長く取る
constexpr std::chrono::minutes kStartLimit { 5 }; // 自動テストが始まるまでの起動の長さの上限
constexpr std::chrono::milliseconds kMaxCheckGap { 1000 }; // PCがスリープしていた時間を固まった時間に数えないための上限
} // namespace

GameWatch::GameWatch(HANDLE process, DWORD processId)
    : process_(process), processId_(processId), lastCheck_(std::chrono::steady_clock::now()) {}

/** @brief 開いた共有メモリを閉じる */
GameWatch::~GameWatch() {
    if (block_ != nullptr) {
        UnmapViewOfFile(block_);
    }
    if (mapping_ != nullptr) {
        CloseHandle(mapping_);
    }
}

/** @brief ゲームより先に見始めるので開けるまで何度でも試す */
void GameWatch::TryOpen() {
    if (mapping_ == nullptr) {
        mapping_ = OpenFileMappingW(FILE_MAP_READ, FALSE, engine::SmokeTestHeartbeatName(processId_).c_str());
    }
    if (mapping_ == nullptr || block_ != nullptr) {
        return;
    }
    block_ = static_cast<const engine::SmokeTestHeartbeatBlock*>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, sizeof(engine::SmokeTestHeartbeatBlock)));
    if (block_ != nullptr) {
        quiet_ = {};
    }
}

/** @brief 進んだ回数が変わらない時間を数える */
bool GameWatch::IsHung() {
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = (std::min)(std::chrono::duration_cast<std::chrono::milliseconds>(now - lastCheck_), kMaxCheckGap);
    lastCheck_ = now;
    if (block_ == nullptr) {
        TryOpen();
    }
    const int64_t beat = block_ != nullptr ? block_->beat : 0;
    // デバッガーで止めて調べている間は固まったことにしない
    BOOL debugged = FALSE;
    CheckRemoteDebuggerPresent(process_, &debugged);
    if (beat != lastBeat_ || debugged) {
        lastBeat_ = beat;
        quiet_ = {};
        return false;
    }
    quiet_ += elapsed;
    return quiet_ >= (block_ != nullptr ? kHangLimit : kStartLimit);
}

/** @brief 最後に知らされた場所を写す */
std::string GameWatch::LastPlace() const {
    if (block_ == nullptr) {
        return std::string();
    }
    const char* end = std::find(block_->place, block_->place + engine::SmokeTestHeartbeatBlock::kPlaceCapacity, '\0');
    return std::string(block_->place, end);
}

/** @brief 最後に知らされたフレーム数を返す */
uint64_t GameWatch::LastFrame() const {
    return block_ != nullptr ? block_->frame : 0;
}

/** @brief 全部のスレッドの様子を書く */
bool GameWatch::WriteDump(const std::filesystem::path& path) const {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    const BOOL written = MiniDumpWriteDump(process_, processId_, file, MiniDumpWithThreadInfo, nullptr, nullptr, nullptr);
    CloseHandle(file);
    if (!written) {
        std::filesystem::remove(path, error);
    }
    return written != FALSE;
}
} // namespace bugHunt
