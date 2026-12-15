/**
 * @file QuitConfirmDialog.h
 * @brief 全シーンで共通の終了確認に使う入力状態と描画資源
 */
#pragma once
#include "FontRenderer.h"
#include "SpriteCommon.h"

namespace engine {
class Input;
}

namespace engine::game {
/** @brief シーンを止めたまま終了を選べるように背景の控えと確認用の部品をゲーム全体で保有する */
class QuitConfirmDialog {
public:
    /** @brief 描画基盤が使える間に暗幕と選択欄と文字を準備する */
    void Initialize(DirectXCommon* graphics);
    /** @brief 開くたびに安全な方の選択肢へ戻す */
    void Open();
    /** @brief 選択中はシーンへの入力を止める */
    bool IsOpen() const { return open_; }
    /** @brief 戻る操作で確認を閉じて終了が選ばれた場合だけ真を返す */
    bool Update(const Input& input);
    /** @brief シーンが再び進むと以前の背景を使えなくする */
    void InvalidateBackground() { captured_ = false; }
    /** @brief 画面サイズが変わったら控えを合わせ直して使える背景があるかを返す */
    bool PrepareBackground();
    /** @brief シーン遷移まで描いた背景を保存または復元して選択中の項目を重ねる */
    void Draw(const Input& input);

private:
    graphics::SpriteCommon sprites_;
    FontRenderer font_;
    graphics::Sprite overlay_;
    graphics::Sprite highlight_;
    Microsoft::WRL::ComPtr<ID3D12Resource> background_;
    bool captured_ = false;
    bool open_ = false;
    bool yesSelected_ = false;
};
} // namespace engine::game
