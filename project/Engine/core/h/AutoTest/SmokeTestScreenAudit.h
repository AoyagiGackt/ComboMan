/**
 * @file SmokeTestScreenAudit.h
 * @brief 自動テストプレイの間、画面を間を空けて写し取り、白飛び（ハレーション）と文字の見づらさを調べる部品を定義するファイル
 * @note 写し取る時にGPUを待つので、決めた秒数おきにだけ調べる、一瞬の光は数えず続いた時だけ知らせる
 */
#pragma once
#include "DirectXCommon.h"
#include <cstdint>
#include <map>
#include <ostream>
#include <set>
#include <string>

namespace engine {

/** @brief 画面の見た目（白飛び・文字の見づらさ）の監視 */
class SmokeTestScreenAudit {
public:
    /** @brief 監視の決め事（手順の表で変えられる） */
    struct Settings {
        static constexpr float kOverflowTolerance = 2.0f; ///< overflowToleranceの既定値
        static constexpr float kPanelOverlapRatio = 0.5f; ///< panelOverlapRatioの既定値
        static constexpr float kPanelMinSide = 8.0f; ///< panelMinSideの既定値
        static constexpr float kPanelMinAlpha = 0.25f; ///< panelMinAlphaの既定値
        float overflowTolerance = kOverflowTolerance; ///< 文字が板や画面からこの距離までなら、はみ出しとみなさない（内部解像度の画面の座標）
        float panelOverlapRatio = kPanelOverlapRatio; ///< 文字の面積のこの割合以上が板に重なっているのに収まっていなければ、板からのはみ出しとみなす
        float panelMinSide = kPanelMinSide; ///< 幅か高さがこれより小さい板（縁の線・区切り線）は調べるのに使わない
        float panelMinAlpha = kPanelMinAlpha; ///< これより透明な板は調べるのに使わない
        float intervalSeconds = 1.0f; ///< 何秒おきに画面を写し取って調べるか（0以下なら調べない）
        float blownOutRatio = 0.35f; ///< ゲームの絵のうち、ほぼ真っ白の画素がこの割合を超えたら白飛びを疑う
        int blownOutSamples = 3; ///< 白飛びを疑う画面がこの回数続いたら知らせる（一瞬の光は数えない）
        float textContrastMin = 2.0f; ///< 文字の色と後ろの明るさの比がこれより低いと見づらい（見やすさの目安は3以上）
        int textSamples = 2; ///< 見づらい文字がこの回数続いたら知らせる
        float textMinAlpha = 0.6f; ///< これより薄い文字（出入りの途中）は調べない
    };

    /**
     * @brief 監視を始める（文字の位置と色の記録を始める）
     * @param dxCommon 描画の基盤（nullptrなら何もしない）
     * @param settings 決め事
     * @param intervalFrames 何回の更新おきに調べるか
     */
    void Start(DirectXCommon* dxCommon, const Settings& settings, uint64_t intervalFrames);
    /** @brief 監視をやめる（頼んだ写し取りを取り消して文字の記録をやめる） */
    void Stop();
    /**
     * @brief 1回の更新ごとに呼ぶ（間が来たら、次に描く画面を写し取るよう頼む）
     * @param settled 画面の切り替えが落ち着いているか（読み込み中や切り替えの幕は調べない）
     * @param scene 今の画面の名前
     */
    void Tick(bool settled, const std::string& scene);
    /** @brief 指定した画面の描画を待ち、検査が済んだら真を返す */
    bool AuditLayout(const std::string& page);
    /** @brief 巡回中の画面を描き終えた時に矩形を調べる */
    void OnDrawn();
    /** @brief 手順が終わった時に残った検査を取り消す */
    void CancelLayout();
    /** @brief 報告の最後に、調べた回数と一番悪かった値を書く */
    void WriteSummary(std::ostream& out) const;

private:
    /** @brief 写し取った画面を調べる */
    void Analyze(const ScreenCapture::FrameSample& sample, const std::string& scene);
    /** @brief ゲームの絵のうち、ほぼ真っ白の画素が多すぎないか調べる */
    void CheckBlownOut(const ScreenCapture::FrameSample& sample, const std::string& scene);
    /** @brief この画面で描いた文字ごとに、文字の色と後ろの明るさの差が小さすぎないか調べる */
    void CheckTexts(const ScreenCapture::FrameSample& sample, const std::string& scene);

    /**
     * @brief 描いた文字が画面の端に掛かっていないか、重なった板の外へはみ出していないか調べる
     * @param checkPanels 板からのはみ出しも調べるか（止まったメニューの画面だけ、遊んでいる間は文字も板も動いて誤報になる）
     */
    void CheckLayout(const std::string& scene, bool checkPanels);

    std::string pendingPage_; ///< AuditLayoutで調べるよう頼まれている画面の名前（空なら頼まれていない）
    bool pageChecked_ = false; ///< pendingPage_を描き終えて調べたか
    std::set<std::string> checkedPages_; ///< AuditLayoutで調べた画面の名前（報告に数を出す）
    std::set<std::string> overflowSubjects_; ///< はみ出しを知らせた文字（同じ文字を何度も知らせない）
    DirectXCommon* dxCommon_ = nullptr; ///< 描画の基盤
    Settings settings_; ///< 決め事
    uint64_t intervalFrames_ = 0; ///< 何回の更新おきに調べるか
    uint64_t framesSinceSample_ = 0; ///< 前に調べてからの更新の回数
    bool running_ = false; ///< 監視しているか
    bool waiting_ = false; ///< 写し取りを頼んで、まだ受け取っていないか
    std::string lastScene_; ///< 異なる場面の写し取りを連続した異常として数えないために使う
    int blownOutStreak_ = 0; ///< 白飛びを疑う画面が続いた回数
    std::map<std::string, int> lowContrastStreaks_; ///< 文字ごとの、見づらい画面が続いた回数
    std::set<std::string> reportedTexts_; ///< もう知らせた文字（同じ文字を何度も知らせない）
    uint64_t sampleCount_ = 0; ///< 調べた画面の数
    float worstBlownOutRatio_ = 0.0f; ///< 一番白かった画面の、ほぼ真っ白の画素の割合
    float worstContrast_ = 0.0f; ///< 一番見づらかった文字の明るさの比（0なら調べた文字が無い）
    std::string worstContrastText_; ///< 一番見づらかった文字
};

} // namespace engine
