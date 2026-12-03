/**
 * @file SmokeTestScreenAudit.h
 * @brief 自動テストプレイの間、画面を間を空けて写し取り、白飛び（ハレーション）と文字の見づらさを調べる部品を定義するファイル
 * @note 写し取る時に GPU を待つので、決めた秒数おきにだけ調べる、一瞬の光は数えず続いた時だけ知らせる
 */
#pragma once
#include "DirectXCommon.h"
#include <cstdint>
#include <map>
#include <ostream>
#include <set>
#include <string>

namespace engine {

/** @brief 画面の見た目（白飛び・文字の見づらさ）の見張り */
class SmokeTestScreenAudit {
public:
    /** @brief 見張りの決め事（手順の表で変えられる） */
    struct Settings {
        float intervalSeconds = 1.0f; ///< 何秒おきに画面を写し取って調べるか（0 以下なら調べない）
        float blownOutRatio = 0.35f; ///< ゲームの絵のうち、ほぼ真っ白の画素がこの割合を超えたら白飛びを疑う
        int blownOutSamples = 3; ///< 白飛びを疑う画面がこの回数続いたら知らせる（一瞬の光は数えない）
        float textContrastMin = 2.0f; ///< 文字の色と後ろの明るさの比がこれより低いと見づらい（見やすさの目安は 3 以上）
        int textSamples = 2; ///< 見づらい文字がこの回数続いたら知らせる
        float textMinAlpha = 0.6f; ///< これより薄い文字（出入りの途中）は調べない
    };

    /**
     * @brief 見張りを始める（文字の位置と色の記録を始める）
     * @param dxCommon 描画の基盤（nullptr なら何もしない）
     * @param settings 決め事
     * @param intervalFrames 何回の更新おきに調べるか
     */
    void Start(DirectXCommon* dxCommon, const Settings& settings, uint64_t intervalFrames);
    /** @brief 見張りをやめる（頼んだ写し取りを取り消し、文字の記録をやめる） */
    void Stop();
    /**
     * @brief 1回の更新ごとに呼ぶ（間が来たら、次に描く画面を写し取るよう頼む）
     * @param settled 画面の切り替えが落ち着いているか（読み込み中や切り替えの幕は調べない）
     * @param scene 今の画面の名前
     */
    void Tick(bool settled, const std::string& scene);
    /** @brief 報告の最後に、調べた回数と一番悪かった値を書く */
    void WriteSummary(std::ostream& out) const;

private:
    /** @brief 写し取った画面を調べる */
    void Analyze(const DirectXCommon::FrameSample& sample, const std::string& scene);
    /** @brief ゲームの絵のうち、ほぼ真っ白の画素が多すぎないか調べる */
    void CheckBlownOut(const DirectXCommon::FrameSample& sample, const std::string& scene);
    /** @brief この画面で描いた文字ごとに、文字の色と後ろの明るさの差が小さすぎないか調べる */
    void CheckTexts(const DirectXCommon::FrameSample& sample, const std::string& scene);

    DirectXCommon* dxCommon_ = nullptr; ///< 描画の基盤
    Settings settings_; ///< 決め事
    uint64_t intervalFrames_ = 0; ///< 何回の更新おきに調べるか
    uint64_t framesSinceSample_ = 0; ///< 前に調べてからの更新の回数
    bool running_ = false; ///< 見張っているか
    bool waiting_ = false; ///< 写し取りを頼んで、まだ受け取っていないか
    int blownOutStreak_ = 0; ///< 白飛びを疑う画面が続いた回数
    std::map<std::string, int> lowContrastStreaks_; ///< 文字ごとの、見づらい画面が続いた回数
    std::set<std::string> reportedTexts_; ///< もう知らせた文字（同じ文字を何度も知らせない）
    uint64_t sampleCount_ = 0; ///< 調べた画面の数
    float worstBlownOutRatio_ = 0.0f; ///< 一番白かった画面の、ほぼ真っ白の画素の割合
    float worstContrast_ = 0.0f; ///< 一番見づらかった文字の明るさの比（0 なら調べた文字が無い）
    std::string worstContrastText_; ///< 一番見づらかった文字
};

} // namespace engine
