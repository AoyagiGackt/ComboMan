/** @file GameWatch.h
 * @brief 起動したゲームが固まっていないかを外から見る
 */
#pragma once
#include "../Engine/core/h/AutoTest/SmokeTestHeartbeat.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <chrono>
#include <filesystem>
#include <string>

namespace bugHunt {
/** @brief ゲームが共有メモリに書く知らせを読み進まなくなったら固まったとみなす */
class GameWatch {
public:
    /** @brief 見るゲームを受け取る（ハンドルは借りるだけ） */
    GameWatch(HANDLE process, DWORD processId);
    /** @brief 共有メモリを手放す */
    ~GameWatch();
    GameWatch(const GameWatch&) = delete;
    GameWatch& operator=(const GameWatch&) = delete;

    /** @brief 待っている間に繰り返し呼び固まったとみなしたらtrueを返す */
    bool IsHung();
    /** @brief 自動テストが始まる前に固まったか */
    bool HungBeforeStart() const {
        return block_ == nullptr;
    }
    /** @brief 最後に知らされた場所（まだ知らせが無ければ空） */
    std::string LastPlace() const;
    /** @brief 最後に知らされたフレーム数 */
    uint64_t LastFrame() const;
    /** @brief 止まっている様子をVisual Studioで開けるファイルに書く */
    bool WriteDump(const std::filesystem::path& path) const;

private:
    /** @brief ゲームが共有メモリを作っていれば開く */
    void TryOpen();

    HANDLE process_; ///< 見るゲーム（借りもの）
    DWORD processId_; ///< 見るゲームのプロセスの番号
    HANDLE mapping_ = nullptr; ///< 共有メモリのハンドル
    const engine::SmokeTestHeartbeatBlock* block_ = nullptr; ///< ゲームが書いた知らせ（まだ無ければnullptr）
    int64_t lastBeat_ = 0; ///< 前に見た時の進んだ回数
    std::chrono::milliseconds quiet_ {}; ///< 進まなくなってからの時間
    std::chrono::steady_clock::time_point lastCheck_; ///< 前に見た時刻
};
} // namespace bugHunt
