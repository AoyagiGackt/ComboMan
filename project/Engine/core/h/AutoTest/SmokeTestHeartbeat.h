/**
 * @file SmokeTestHeartbeat.h
 * @brief 自動テスト中のゲームが動き続けていることと今いる場所を起動役へ知らせる共有メモリ
 * @note ゲームが完全に固まると自分では何も書けないので外から見ている起動役が最後の様子を読む
 *       起動役のプロジェクトもこのヘッダーを読むためWindows.hやエンジンの型は持ち込まない
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace engine {

/** @brief ゲームが書いて起動役が読む知らせの中身 */
struct SmokeTestHeartbeatBlock {
    static constexpr size_t kPlaceCapacity = 768; ///< 場所の文の大きさ（終わりの印を含む）
    volatile int64_t beat = 0; ///< 1回進むごとに増える数（変わらなければ固まっている）
    volatile uint64_t frame = 0; ///< 自動テストを始めてからのフレーム数
    char place[kPlaceCapacity] = {}; ///< 今の手順と画面（UTF-8）
};

/** @brief ゲームのプロセスの番号から共有メモリの名前を決める */
inline std::wstring SmokeTestHeartbeatName(unsigned long processId) {
    return L"Local\\BugHuntHeartbeat_" + std::to_wstring(processId);
}

/** @brief ゲームの側で知らせを書く */
class SmokeTestHeartbeat {
public:
    SmokeTestHeartbeat() = default;
    /** @brief 共有メモリを手放す */
    ~SmokeTestHeartbeat();
    SmokeTestHeartbeat(const SmokeTestHeartbeat&) = delete;
    SmokeTestHeartbeat& operator=(const SmokeTestHeartbeat&) = delete;

    /** @brief 共有メモリを作る（作れなくても自動テストはそのまま続ける） */
    void Start();
    /** @brief 1回進んだことと今いる場所を知らせる */
    void Beat(uint64_t frame, const std::string& place);
    /** @brief 場所は変えずに動いていることだけを知らせる */
    void Beat();

private:
    /** @brief 共有メモリを手放す */
    void Close();

    void* mapping_ = nullptr; ///< 共有メモリのハンドル
    SmokeTestHeartbeatBlock* block_ = nullptr; ///< 書き込む場所（始めていなければnullptr）
    std::string lastPlace_; ///< 最後に書いた場所（変わった時だけ写すため）
};

} // namespace engine
