/**
 * @file HeavyFrameLog.h
 * @brief 重かったフレームの内訳をファイルに残す処理（HeavyFrameLog）の宣言
 */
#pragma once
#include <chrono>
#include <cstdint>
#include <string>

namespace engine::graphics {

/**
 * @brief 手元で再現しない重さを調べられるよう重かったフレームの内訳をlog/heavy_frames.txtに残す
 * @note 配布版でも残し遊んだ人からこのファイルをもらえばどこが重いか分かる
 *       記録のしすぎで重くならないよう書く間隔と1回の起動で書く数に上限がある
 */
class HeavyFrameLog {
public:
    /** @brief 記録の先頭に書くGPUの名前を受け取る */
    explicit HeavyFrameLog(std::string gpuName);
    /** @brief 記録に添える場面の名前を渡す */
    void SetPlace(const std::string& place) {
        place_ = place;
    }
    /** @brief 終えたフレームが重かったかを調べる（FrameProfiler::EndFrameの後に毎フレーム呼ぶ） */
    void Update();

private:
    /** @brief 今のフレームのCPUの内訳を1行の文にする */
    std::string DescribeCpu(float frameMs) const;
    /** @brief 届いているGPUの内訳を1行の文にする */
    static std::string DescribeGpu();
    /** @brief 溜めた文をファイルに足す（最初の1回だけ前回の記録を消す） */
    void WritePending();

    std::string gpuName_; ///< GPUの名前
    std::string place_; ///< 今の場面の名前
    std::string pendingText_; ///< GPUの結果を待っている記録（空なら無い）
    uint64_t pendingFrame_ = 0; ///< pendingText_のフレームの通し番号
    std::chrono::steady_clock::time_point lastRecorded_ {}; ///< 最後に記録した時刻
    int recordedCount_ = 0; ///< この起動で記録した数
    bool fileStarted_ = false; ///< この起動でファイルに書き始めたか
};

} // namespace engine::graphics
