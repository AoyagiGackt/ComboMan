/**
 * @file OptionsScene.h
 * @brief BGM/SE音量を調整するオプション画面のシーンを管理するファイル
 */
#pragma once
#include "Audio.h"
#include "BaseScene.h"
#include "CommandListView.h"
#include "DirectXCommon.h"
#include "FontRenderer.h"
#include "ImGuiManager.h"
#include "Input.h"
#include "Sprite.h"
#include "SpriteCommon.h"
#include "UIMenu.h"
#include <memory>
namespace engine::game {
using engine::Audio;
using engine::DirectXCommon;
using engine::Input;
using engine::graphics::ImGuiManager;
using engine::graphics::Sprite;
using engine::graphics::SpriteCommon;

/**
 * @brief BGM VOLUME / SE VOLUME / COMMAND LIST / BACK を選択するオプション画面
 * @note カーソル移動はW/S、選択中がBGM/SEの行ならA/D（または←→）で音量を10%刻みで増減する
 * 変更は即座にAudioへ反映しGameSettingsManager::Save()で永続化する
 * COMMAND LIST を選ぶとコマンド表のページへ切り替わる（ページは状態パターンで持つ）
 */
class OptionsScene : public BaseScene {
public:
    /** @brief 設定画面のメニューと文字を用意する */
    void Initialize(DirectXCommon* dxCommon, Input* input, Audio* audio) override;
    /** @brief 設定画面の資源を解放する */
    void Finalize() override;
    /** @brief 設定画面を1フレーム進める */
    void Update() override;
    /** @brief 設定画面を描画する */
    void Draw() override;

private:
    /** @brief オプション画面の1ページ（設定の一覧 / コマンド表） */
    class IPage {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IPage() = default;
        /** @brief 入力を受け付ける（ページの切り替えもここで行う） */
        virtual void Update(OptionsScene& scene) const = 0;
        /** @brief 文字とパネルを積む */
        virtual void Draw(OptionsScene& scene) const = 0;
    };
    /** @brief 音量と振動を変える設定の一覧のページ */
    class SettingsPage;
    /** @brief 武器ごとの技の入力を見せるコマンド表のページ */
    class CommandListPage;
    /** @brief 設定のページの共有インスタンスを返す */
    static const IPage& Settings();
    /** @brief コマンド表のページの共有インスタンスを返す */
    static const IPage& CommandList();

    /** @brief 設定の一覧ページの入力処理 */
    void UpdateSettings();
    /** @brief 設定の一覧ページの描画 */
    void DrawSettings();

    /** @brief 現在カーソルが合っている行が音量行なら音量を+delta（-1.0〜1.0）だけ増減する */
    void AdjustVolumeAtCursor(float delta);

    DirectXCommon* dxCommon_ = nullptr; ///< 描画の共通部、Initialize で借りる
    Input* input_ = nullptr; ///< 入力、Initialize で借りる
    Audio* audio_ = nullptr; ///< メニューとコマンド表の効果音を鳴らす、Initialize で借りる

    std::unique_ptr<SpriteCommon> spriteCommon_; ///< このシーンのスプライトの共通設定
    std::unique_ptr<Sprite> bgSprite_; ///< 背景の画像
    FontRenderer fontRenderer_; ///< 項目と説明の文字
    UIMenu menu_; ///< 設定の一覧の項目とカーソル
    CommandListView commandList_; ///< コマンド表のページの表示
    const IPage* page_ = nullptr; ///< 表示中のページ

    static constexpr int kRowBgmVolume = 0; ///< 設定の一覧の BGM の音量の行
    static constexpr int kRowSeVolume = 1; ///< 効果音の音量の行
    static constexpr int kRowVibration = 2; ///< パッドの振動の行
    static constexpr int kRowCommandList = 3; ///< コマンド表へ進む行
    static constexpr int kRowBack = 4; ///< 前の画面へ戻る行
};

} // namespace engine::game
