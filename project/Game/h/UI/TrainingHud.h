/**
 * @file TrainingHud.h
 * @brief トレーニングの説明・ナビゲーション表示を担当するHUD要素を定義するファイル
 */
#pragma once
#include "HudLayer.h"
#include "Sprite.h"
namespace engine::game {
/**
 * @brief トレーニングの説明・ナビゲーション・背景パネルを管理する
 * @note トレーニングシーンだけが HudLayer に足す部品、操作の案内の文字は今の入力機器に合わせて Input のキー名に置き換える
 */
class TrainingHud final : public IHudWidget {
public:
    /** @brief トレーニング用HUDのスプライトを用意する */
    void Initialize(const HudServices& services) override;
    /** @brief トレーニング用HUDの表示を更新する */
    void Update(const HudFrame& frame) override;
    /** @brief トレーニング用HUDの文字を描画予約する */
    void QueueText(FontRenderer& font) const override;
    /** @brief トレーニング用HUDを描画する */
    void Draw() override;
private:
    Vector2 weaponAnchor_ = {};
    Vector2 controlsAnchor_ = {};
    Vector2 navigationPosition_ = {};
    std::unique_ptr<engine::graphics::Sprite> navigation_;
    std::unique_ptr<engine::graphics::Sprite> accent_;
    std::unique_ptr<engine::graphics::Sprite> weaponPanel_;
};
}
