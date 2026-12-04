/**
 * @file AwakenGaugeHud.h
 * @brief 覚醒ゲージの表示を担当するHUD要素を定義するファイル
 */
#pragma once
#include "HudLayer.h"
#include "Sprite.h"
#include <string>

namespace engine::game {
/**
 * @brief 覚醒ゲージの資源・表示値・ラベルを外へ露出させず管理する
 * @note シーンの HudLayer が持つ部品の1つ、ゲージの量と覚醒中かは毎フレーム HudFrame で受け取り Player を直接参照しない
 *       本編・訓練・トレーニングの各シーンが同じ部品を使う
 */
class AwakenGaugeHud final : public IHudWidget {
public:
    /** @brief 覚醒ゲージと覚醒できる量の印のスプライトを用意する */
    void Initialize(const HudServices& services) override;
    /** @brief 覚醒ゲージの量と表示、R/F の使える・使えないを更新する */
    void Update(const HudFrame& frame) override;
    /** @brief 見出しと覚醒中の表示または R/F の案内（使える時だけ明るく）を描画予約する */
    void QueueText(FontRenderer& font) const override;
    /** @brief 覚醒ゲージと覚醒できる量の印を描画する */
    void Draw() override;
private:
    /** @brief 見出しの行の下敷きの幅（覚醒中と覚醒していない時の長い方、ゲージもこの幅にそろえる） */
    float LabelBackingWidth() const;

    std::unique_ptr<engine::graphics::Sprite> background_;
    std::unique_ptr<engine::graphics::Sprite> foreground_;
    std::unique_ptr<engine::graphics::Sprite> marker_; ///< 覚醒できる量を示す縦線
    float gauge_ = 0.0f;
    Vector2 position_ = {}; ///< ゲージ左上（UILayoutから毎フレーム読む）
    bool awakened_ = false;
    float pulse_ = 1.0f;
    float threshold_ = 0.0f; ///< 覚醒できるゲージ量（player_params.json の awakenActivationThreshold）
    bool awakenReady_ = false; ///< 今 R で覚醒できるか
    bool finisherReady_ = false; ///< 今 F でフィニッシャーを出せるか（満タン）
    std::wstring awakenPrompt_; ///< 覚醒の案内（割り当てたキー名に置き換え済み）
    std::wstring finisherPrompt_; ///< フィニッシャーの案内（割り当てたキー名に置き換え済み）
};
}
