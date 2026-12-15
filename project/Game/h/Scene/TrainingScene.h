/**
 * @file TrainingScene.h
 * @brief アクション操作を自由に練習できるトレーニングシーンを定義するファイル
 */
#pragma once
#include "TrainingWeaponPickups.h"
#include "EnemyGallery.h"
#include "HudLayer.h"
#include <array>
#include <memory>
#include <vector>

#include "Audio.h"
#include "BaseScene.h"
#include "BulletPool.h"
#include "Camera.h"
#include "DirectXCommon.h"
#include "FontRenderer.h"
#include "GpuProfiler.h"
#include "ImGuiManager.h"
#include "Input.h"
#include "Model.h"
#include "ModelCommon.h"
#include "Object3d.h"
#include "Object3dCommon.h"
#include "ComboMotionEditor.h"
#include "PauseMenu.h"
#include "Player.h"
#include "SceneShared.h"
#include "ShadowManager.h"
#include "Skydome.h"
#include "Sprite.h"
#include "SpriteCommon.h"
#include "SrvManager.h"
#include "WarpCrystalPortal.h"
#include "WeaponManager.h"
#ifdef _DEBUG
#include "GraphRuntime.h"
#include "GraphTypes.h"
#endif
namespace engine::game {
using engine::Audio;
using engine::DirectXCommon;
using engine::Input;
using engine::graphics::Camera;
using engine::graphics::GpuProfiler;
using engine::graphics::ImGuiManager;
using engine::graphics::Model;
using engine::graphics::ModelCommon;
using engine::graphics::Object3d;
using engine::graphics::Object3dCommon;
using engine::graphics::ShadowManager;
using engine::graphics::Skydome;
using engine::graphics::Sprite;
using engine::graphics::SpriteCommon;
using engine::graphics::SrvManager;

/**
 * @brief アクション操作の練習用シーン
 * @note ランデータを消費せずにプレイヤー操作を試せる
 * Backspaceでタイトルへ、Tabでステージ選択(マップ)シーンへ戻る
 */
class TrainingScene : public BaseScene {
public:
    /** @brief シーンの初期化プレイヤー・ステージ・UIを構築する */
    void Initialize(DirectXCommon* dxCommon, Input* input, Audio* audio) override;
    /** @brief リソースを解放する */
    void Finalize() override;
    /** @brief 入力・物理・パーティクルを毎フレーム更新する */
    void Update() override;
    /** @brief ステージとプレイヤーを描画する */
    void Draw() override;

    /** @brief トレーニングのプレイヤー、エディタの試し遊びとトリガーの判定がこの位置と見た目を使う */
    Player* GetEditorPlayer() const override {
        return player_.get();
    }

    // BaseScene::Init()/Tick()からのStageEditor自動配線フック
    std::string GetEditorLevelPath() const override {
        return "Resources/Levels/training.json";
    }
    /** @brief トレーニングが持つモデルの共通設定、エディタが置いた配置物のモデルを作る時に使う */
    ModelCommon* GetEditorModelCommon() override {
        return modelCommon_.get();
    }
    /** @brief トレーニングのゲームの視点のカメラ、エディタを開いている間は編集の視点として動かす */
    Camera* GetEditorCamera() override {
        return camera_.get();
    }
    /** @brief 配置した敵の演出（回復役の輪など）にも本編と同じ粒を使わせる */
    engine::graphics::ParticleManager* GetEditorParticleManager() override {
        return pm_;
    }
    /** @brief エディタ表示中（ゲームプレイ停止中）にプレイヤーの見た目だけ追従させる */
    void RefreshVisualTransformsForEditor() override;
    /** @brief 画面左下のキー一覧に足すトレーニングだけの行 */
    const char* GetHotkeyOverlayExtra() const override {
        return "F7: モーションエディタ";
    }

private:
    /** @brief Initialize()の下請け マネージャ取得・各種Common初期化・カメラ生成を行う */
    void InitializeCoreSystems();
    /** @brief Initialize()の下請け ワープポータルを初期化する */
    void InitializeStageModels();
    /** @brief Initialize()の下請け プレイヤーと弾丸プールを初期化する */
    void InitializePlayerAndBullets();
    /** @brief Initialize()の下請け 配置武器ピックアップ（アセット表に基づく実体生成）を初期化する */
    void InitializeWeaponPickups();
    /** @brief Initialize()の下請け 覚醒ゲージUI・フォント・斬撃線・SSAO・プロファイラを初期化する */
    void InitializeHudAndEffects();
    /** @brief 武器スロットのHUDを用意する */
    void InitializeWeaponSlotHud();
    /** @brief 武器スロットのHUDを今の装備に合わせて更新する */
    void UpdateWeaponSlotHud();
    /** @brief 武器スロットのHUDを描画する */
    void DrawWeaponSlotHud();

    /** @brief プレイヤーとスピン連射弾を更新する */
    void UpdatePlayerAndBullets();
    /** @brief カメラ追従、影、ワープポータル演出を更新する */
    void UpdateCameraAndEnvironment();
    /** @brief HUD全体（武器一覧・デバッグ情報・操作説明・覚醒ゲージ）を描画する */
    void DrawHud(bool nearWarpPortal);
    /** @brief 武器一覧とワープポータルのラベルを描画する */
    void DrawWeaponHud(bool nearWarpPortal);
    /** @brief デバッグ情報（FPS、PBRマテリアルエディタ、プロファイラ）を描画する */
    void DrawDebugHud();
    /** @brief 配置された武器へ触れたときの装備切り替えを更新する */
    void UpdateWeaponPickups();

    DirectXCommon* dxCommon_ = nullptr;
    Input* input_ = nullptr;
    Audio* audio_ = nullptr;
    SrvManager* srvManager_ = nullptr;

    std::unique_ptr<SpriteCommon> spriteCommon_;
    std::unique_ptr<ModelCommon> modelCommon_;
    std::unique_ptr<Object3dCommon> objectCommon_;
    std::unique_ptr<ShadowManager> shadowManager_;
    std::unique_ptr<Camera> camera_;
    /** @brief ステージの空を描く天球 */
    std::unique_ptr<Skydome> skydome_;

    // 武器とポータルに使うモデル
    Model* modelBlock_ = nullptr; // 実体はModelManagerが所有・共有する

    // ワープポータル（テストステージへ、敵の見本のエリアの入口と出口もここに並ぶ）
    std::vector<WarpCrystalPortal> warpPortals_;

    // プレイヤー
    std::unique_ptr<Player> player_;

    // 弾丸（スピン連射）
    BulletPool bulletPool_;

    // 武器選択
    WeaponManager* weaponManager_ = nullptr;
    float weaponCycleTimer_ = 0.0f;

    TrainingWeaponPickups weaponPickups_;

    engine::graphics::ParticleManager* pm_ = nullptr; ///< 粒の管理（共有の物を借りる、敵の見本の演出を本編と同じ粒で出す）

    EnemyGallery enemyGallery_; ///< 奥にある敵の見本のエリア（ポータルの行き来・名前・ボスの技の見本）

    // ワープ演出タイマー（近づいたら点滅）
    float warpPulseTimer_ = 0.0f;

    // 覚醒ゲージUI
    HudLayer hud_;

    FontRenderer fontRenderer_;
    PauseMenu pauseMenu_; ///< Pauseキーで開く一時停止画面（退出項目はタイトルへ戻る）
    ComboMotionEditor motionEditor_; ///< F7で開く、コンボの段ごとのモーションの調整（開いている間はゲームを止める）

#ifdef _DEBUG
    // ビジュアルスクリプティングVMの動作確認用（Resources/Graphs/test_graph.jsonを読み込んで実行する）
    // エディタ本体（imgui-node-editor等でグラフを組むUI）はまだ無く、VM単体の動作検証用
    GraphDesc testGraph_;
    GraphRuntime testGraphRuntime_;
#endif
};

} // namespace engine::game
