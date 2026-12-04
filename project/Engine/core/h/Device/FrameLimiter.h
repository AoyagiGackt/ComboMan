/**
 * @file FrameLimiter.h
 * @brief 1秒に目標のフレーム数より速く進まないよう、フレームの終わりに待つクラスを定義するファイル
 */
#pragma once
#include <chrono>

namespace engine {

/** @brief 前のフレームの終わりから目標の時間が経つまで待って、フレームの速さをそろえる */
class FrameLimiter {
public:
    /** @brief 測り始める（描画の基盤を作る時に1回） */
    void Reset();
    /** @brief 前に呼んでから1フレームの目標の時間に満たなければ、満ちるまで待つ（無効なら何もしない） */
    void Wait();
    /**
     * @brief 待つかを決める
     * @note 自動テストを速く回す時だけ false にする（VSync を切っても、これが有効なら目標の速さで待つ）
     */
    void SetEnabled(bool enabled) {
        enabled_ = enabled;
    }

private:
    std::chrono::steady_clock::time_point reference_; ///< 前のフレームを終えた時刻
    bool enabled_ = true; ///< 目標のフレーム数より速く進まないよう待つか
};

} // namespace engine
