/**
 * @file TrainingScene.cpp
 * @brief アクション操作練習用シーン（TrainingScene）の初期化と基本更新フローの実装
 */
#include "TrainingScene.h"
#include "FeelTier.h"
#include "EngineContext.h"
#include "ParticleManager.h"
#include "GameAudio.h"
// 乱数の種を共通の窓口から取得する
#include "RandomSeed.h"
#include "GameSounds.h"
#include "SceneVisualTuning.h"
#include "HitEffectLibrary.h"
#include "CombatTuning.h"
#include "TextBufferCapacity.h"
#include "WeaponSlotHud.h"
#include "AwakenGaugeHud.h"
#include "TrainingHud.h"
#include "AudioBridge.h"
#include "FrameProfiler.h"
#include "GameConstants.h"
#include "ModelManager.h"
#include "PlayerBridge.h"
#include "SSAOEffect.h"
#include "SceneFlow.h"
#include "SceneManager.h"
#include "ScreenFlash.h"
#include "SlashMark.h"
#include "StageEditor.h"
#include "UILayout.h"
#include "UiTheme.h"
#include "TimeManager.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#ifdef _DEBUG
#include "EventBus.h"
#include "Logger.h"
#endif
#ifdef USE_IMGUI
#include <imgui.h>
#endif
using namespace engine::graphics;

namespace engine::game {
namespace {
constexpr const char* kGameplayParticlesPath = "Resources/particles/gameplay.json"; // 本編の粒の種類の一覧
} // namespace

// バトルテストへのワープポータル
static constexpr float kWarpLabelRaise = 36.0f; // ポータルの上の点から文字の上端までを持ち上げる高さ
static constexpr const char* kLayoutName = "training";

// デバッグ表示
static constexpr Vector2 kDebugTextPosition = { 1140.0f, 4.0f };

/** @brief シーンの初期化プレイヤー・ステージ・UIを構築する */
void TrainingScene::Initialize(DirectXCommon* dxCommon, Input* input, Audio* audio) {
    spriteCommon_ = InitializeCommonResources(dxCommon, input, audio, dxCommon_, input_, audio_);
    audio_->PlaySceneBGM(bgmKey::kTraining);

    InitializeCoreSystems();
    InitializeStageModels();
    InitializePlayerAndBullets();
    InitializeWeaponPickups();
    InitializeHudAndEffects();

#ifdef _DEBUG
    // ビジュアルスクリプティングVMの動作確認用スモークテスト（エディタUIはまだ無い）
    testGraph_ = graphIO::Load("Resources/Graphs/test_graph.json");
    /** @brief 唯一のEventBusインスタンスを取得する（未生成なら生成する） */
    EventBus::GetInstance()->Subscribe("low_hp_warning", [] {
        Logger::LogInfo("[GraphTest] low_hp_warning fired");
    });
    /** @brief 唯一のEventBusインスタンスを取得する（未生成なら生成する） */
    EventBus::GetInstance()->Subscribe("hp_checked", [] {
        Logger::LogInfo("[GraphTest] hp_checked fired");
    });
    testGraphRuntime_.Start(&testGraph_);
#endif
}

/** @brief Initialize()の下請け マネージャ取得・各種Common初期化・カメラ生成を行う */
void TrainingScene::InitializeCoreSystems() {
    srvManager_ = engine::Services().srvManager;
    weaponManager_ = WeaponManager::GetInstance();

    BuildRenderFoundation(dxCommon_, srvManager_, "training", { modelCommon_, objectCommon_, shadowManager_, camera_ });
    skydome_ = std::make_unique<Skydome>();
    skydome_->InitializeDefault(modelCommon_.get());
    sceneShared::ApplyStageSky(skydome_.get(), GetEditorLevelPath());
    sceneShared::ConnectStageSkyToEditor(GetStageEditor(), skydome_.get());
    // 敵の見本で本編と同じ演出を出すので、本編の粒の種類をそのまま作る
    pm_ = engine::Services().particles;
    sceneShared::CreateParticleGroupsFromJson(pm_, kGameplayParticlesPath);
}

/** @brief Initialize()の下請け ワープポータルを初期化する */
void TrainingScene::InitializeStageModels() {
    modelBlock_ = engine::Services().models->GetOrLoad(modelCommon_.get(),
        "Resources/block/block.obj",
        "Resources/block/block.png");

    warpPortals_.emplace_back().Initialize(modelCommon_.get(),
        { CombatTune().trainingWarpX, CombatTune().trainingGroundY, 0.0f }, SceneVisualTuning::Training().warpPortalColor);
    enemyGallery_.Initialize(modelCommon_.get(), warpPortals_);
}

/** @brief Initialize()の下請け プレイヤーと弾丸プールを初期化する */
void TrainingScene::InitializePlayerAndBullets() {
    sceneShared::InitializePlayerAndBullets(player_, bulletPool_, modelCommon_.get(), modelBlock_, audio_);
}

/** @brief Initialize()の下請け 配置武器ピックアップ（アセット表に基づく実体生成）を初期化する */
void TrainingScene::InitializeWeaponPickups() {
    weaponPickups_.Initialize(modelCommon_.get());
}

/** @brief Initialize()の下請け 覚醒ゲージUI・フォント・斬撃線・SSAO・プロファイラを初期化する */
void TrainingScene::InitializeHudAndEffects() {

    fontRenderer_.Initialize(spriteCommon_.get());
    pauseMenu_.Initialize(spriteCommon_.get(), &fontRenderer_, audio_, kLayoutName,
        {
            "タイトルに戻る", [] {
                SceneFlow::GetInstance()->Transition("TRAINING", "title", "TITLE");
            }
        });
    pauseMenu_.InitializeCommandPreview(modelCommon_.get());
    InitializeWeaponSlotHud();
    SlashMark::GetInstance()->Initialize(spriteCommon_.get());

    SSAOEffect::GetInstance()->Initialize(dxCommon_, srvManager_);
}

/** @brief 武器スロットのHUDを用意する */
void TrainingScene::InitializeWeaponSlotHud() {
    hud_.Add(std::make_unique<TrainingHud>());
    hud_.Add(std::make_unique<AwakenGaugeHud>());
    hud_.Add(std::make_unique<WeaponSlotHud>());
    hud_.Initialize({ *spriteCommon_, *modelCommon_, *dxCommon_, *weaponManager_ });
    UpdateWeaponSlotHud();
}

/** @brief 武器スロットのHUDを今の装備に合わせて更新する */
void TrainingScene::UpdateWeaponSlotHud() {
    HudFrame frame { *camera_, gameConstants::kFrameDeltaTime, player_->GetAwakenGauge(), player_->IsAwakened(), warpPulseTimer_ };
    frame.input = input_;
    hud_.Update(frame);
}

/** @brief 武器スロットのHUDを描画する */
void TrainingScene::DrawWeaponSlotHud() {
    hud_.Draw();
}

/** @brief 入力・物理・パーティクルを毎フレーム更新する */
void TrainingScene::Update() {
    skydome_->Update(camera_.get());
    fontRenderer_.Reset();

    // 一時停止中はゲームを止める（HUDは描画側で隠す）、Backspaceもポーズを閉じるのに使うため先に判定する
    const bool paused = pauseMenu_.Update(input_);
    // 配置物と敵はBaseSceneがUpdateの後に更新するので、ポーズ中はそちらも止める
    GetStageEditor().SetGameplayHeld(paused);
    if (paused) {
        return;
    }

    if (input_->TriggerKey(DIK_BACK)) {
        audio_->PlayMenuSelect();
        SceneFlow::GetInstance()->Transition("TRAINING", "title", "TITLE");
        return;
    }
    if (input_->TriggerKey(DIK_TAB) || input_->TriggerButton(XINPUT_GAMEPAD_BACK)) {
        audio_->PlayMenuSelect();
        SceneFlow::GetInstance()->Transition("TRAINING", "map", "MAP");
        return;
    }

    // ステージエディタ表示中の一時停止（GetStageEditor().IsVisible()）分岐はBaseScene::Tick()が面倒を見る
    // （表示中はこのUpdate()自体が呼ばれずRefreshVisualTransformsForEditor()が代わりに呼ばれる）

    // モーションエディタでプレビューしている間はゲームを止め、見た目と武器の持ち替えだけ進める
    if (motionEditor_.Update(input_, *player_, weaponManager_->GetCurrent().type)) {
        sceneShared::UpdateWeaponCycle(input_, weaponManager_, weaponCycleTimer_, true);
        RefreshVisualTransformsForEditor();
        return;
    }
    sceneShared::UpdateWeaponCycle(input_, weaponManager_, weaponCycleTimer_);
    UpdatePlayerAndBullets();
    UpdateWeaponPickups();
    // 見本のボスの技はステージエディタが敵を動かす前に決める（エディタはUpdateの後に敵を動かす）
    enemyGallery_.Update(*player_, input_, audio_, GetStageEditor(), pm_, gameConstants::kFrameDeltaTime);
    UpdateCameraAndEnvironment();
    UpdateWeaponSlotHud();

#ifdef _DEBUG
    testGraphRuntime_.Update(engine::Services().time->GetDeltaTime());
#endif

    bool nearWarp = sceneShared::UpdatePortalTransition(input_, player_->GetPosition(), CombatTune().trainingWarpX, CombatTune().trainingWarpProximity, "TRAINING", "battle_test", "BATTLETEST", audio_);
    DrawHud(nearWarp);
}

/** @brief エディタ表示中（ゲームプレイ停止中）にプレイヤーの見た目だけ追従させる */
void TrainingScene::RefreshVisualTransformsForEditor() {
    fontRenderer_.Reset();
    // ステージエディタ表示中はゲームプレイ（プレイヤー操作・カメラ追従）を丸ごと止める
    // （BattleTestSceneと同じ規約、TimeManagerのタイムスケールだけでは
    // このシーンの各種Updateが固定dtで動いてしまい止まらないため、BaseScene::Tick()がUpdate()の代わりにこちらを呼ぶ）
    player_->RefreshVisualTransforms();
    for (auto& portal : warpPortals_) {
        portal.RefreshTransforms();
    }
    weaponPickups_.RefreshVisuals();
    UpdateWeaponSlotHud();
    DrawHud(false);
}

/** @brief プレイヤーとスピン連射弾を更新する */
void TrainingScene::UpdatePlayerAndBullets() {
    // 乱舞用ダミーターゲット（正面8ユニット先）
    {
        const Vector3 pp = player_->GetPosition();
        const auto stageColliders = GetStageEditor().GetSolidColliders();
        // 投げた武器は敵の体では止めず、地形だけで止める
        const auto terrain = GetStageEditor().GetTerrainColliders();
        player_->UpdateWeaponThrow(input_, terrain);
        player_->Update(input_, { pp.x + player_->GetLastDirX() * CombatTune().trainingFacingTargetDistance, pp.y, 0.0f }, false, !stageColliders.empty());
        gameSounds::PlayPlayerActions(*player_);
        sceneShared::RestorePlayerAtWall(*player_, pp, terrain);
        player_->ResolveBlockCollision(stageColliders);
        sceneShared::RestorePlayerAtWall(*player_, pp, terrain);
        player_->RefreshVisualTransforms();
    }

    // ── スペースキー スピン連射 ──────────────────────────────────────
    sceneShared::UpdateSpinShotFire(player_.get(), bulletPool_);
    bulletPool_.Update();

    // ── フィニッシャースラッシュ（ゲージ満タン消費）───────────────────
    if (player_->JustFinisherSlash()) {
        engine::Services().time->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopFinisherSlash));
        ScreenFlash::GetInstance()->Request(SceneVisualTuning::Training().finisherFlashColor, HitEffectLibrary::GetInstance()->SceneParticles().shakeFinisherSlashDur);

        static std::mt19937 sRng { engine::RandomSeed::Next() };
        std::uniform_real_distribution<float> angleDist(0.0f, gameConstants::kTwoPi);
        std::uniform_real_distribution<float> offXDist(-gameConstants::kCameraHalfW, gameConstants::kCameraHalfW);
        std::uniform_real_distribution<float> offYDist(-gameConstants::kCameraHalfH, gameConstants::kCameraHalfH);
        std::uniform_real_distribution<float> lenDist(SceneVisualTuning::Training().slashLineLengthMin, SceneVisualTuning::Training().slashLineLengthMax);
        const Vector3& cam = camera_->GetTranslate();
        for (int i = 0; i < CombatTune().finisherSlashLines; ++i) {
            const float ang = angleDist(sRng);
            const Vector2 dir = { std::cos(ang), std::sin(ang) };
            const Vector2 center = { cam.x + offXDist(sRng), cam.y + offYDist(sRng) };
            const float len = lenDist(sRng);
            sceneShared::SpawnSlashMarkWorld(
                { center.x - dir.x * len, center.y - dir.y * len },
                { center.x + dir.x * len, center.y + dir.y * len },
                cam.x, cam.y, SceneVisualTuning::Training().slashLineColor, SceneVisualTuning::Training().slashLineThickness, SceneVisualTuning::Training().slashLineSeconds);
        }
    }
    SlashMark::GetInstance()->Update(gameConstants::kFrameDeltaTime);
}

/** @brief カメラ追従、影、ワープポータル演出を更新する */
void TrainingScene::UpdateCameraAndEnvironment() {
    // トレーニングと敵の見本のエリアは離れているので、カメラはプレイヤーのいる側の地形の中だけを映す
    sceneShared::UpdateCameraFollow(camera_.get(), player_->GetPosition(),
        enemyGallery_.AreaSolids(GetStageEditor().GetSolidColliders(), player_->GetPosition().x));
    skydome_->Update(camera_.get());
    player_->RefreshVisualTransforms();

    shadowManager_->Update(objectCommon_->GetLightDirection());
    Object3d::SetLightViewProjection(shadowManager_->GetLightViewProjection());
    // GetStageEditor().UpdateObjects()はBaseScene::Tick()がUpdate()の後に一括して呼ぶ

    warpPulseTimer_ += gameConstants::kFrameDeltaTime;
    float pulse = SceneVisualTuning::Training().warpPulseBase + SceneVisualTuning::Training().warpPulseAmplitude * std::sin(warpPulseTimer_ * SceneVisualTuning::Training().warpPulseSpeed);
    const Vector4& portalColor = SceneVisualTuning::Training().warpPortalColor;
    for (auto& portal : warpPortals_) {
        portal.Update(gameConstants::kFrameDeltaTime,
            { portalColor.x * pulse, portalColor.y * pulse, portalColor.z * pulse, SceneVisualTuning::Training().warpPulseAlpha });
    }
}

/** @brief 配置された武器へ触れたときの装備切り替えを更新する */
void TrainingScene::UpdateWeaponPickups() {
    if (weaponPickups_.Update(player_->GetPosition(), *weaponManager_, gameConstants::kFrameDeltaTime)) {
        hud_.Notify(HudEvent::kWeaponAcquired);
        ScreenFlash::GetInstance()->Request(SceneVisualTuning::Training().pickupFlashColor, SceneVisualTuning::Training().pickupFlashSeconds);
    }
}

/** @brief HUD全体（武器一覧・デバッグ情報・操作説明・覚醒ゲージ）を描画する */
void TrainingScene::DrawHud(bool nearWarpPortal) {
    hud_.QueueText(fontRenderer_);
    DrawWeaponHud(nearWarpPortal);
    enemyGallery_.QueueText(fontRenderer_, *camera_, *input_, GetStageEditor(), player_->GetPosition().x);
    DrawDebugHud();
}

/** @brief 武器一覧とワープポータルのラベルを描画する */
void TrainingScene::DrawWeaponHud(bool nearWarpPortal) {
    // ワープラベル（ポータルの上）
    if (nearWarpPortal) {
        const Vector3& cam = camera_->GetTranslate();
        float sx, sy;
        sceneShared::WorldToScreen(CombatTune().trainingWarpX, SceneVisualTuning::Training().warpLabelWorldY, cam.x, cam.y, sx, sy);
        UILayout& layout = UILayout::Get(kLayoutName);
        // 後ろに板を敷き、ポータルの真上に中央そろえで出す
        uiDraw::Label(fontRenderer_, input_->ExpandPrompts(L"[ {Interact} ] 実戦トレーニングへ"), sx, sy - kWarpLabelRaise,
            layout.Float("portal.label_scale", SceneVisualTuning::Training().warpLabelScale), layout.Color("portal.label_color", SceneVisualTuning::Training().warpLabelColor),
            uiDraw::Align::kCenter);
    }
}

/** @brief デバッグ情報（FPS）を描画する */
void TrainingScene::DrawDebugHud() {
    // ── デバッグ情報（右上隅） ──────────────────────────────────────
#ifdef _DEBUG
    {
        char dbgBuf[textBufferCapacity::kIdentifier];
        float fps = FrameProfiler::GetInstance()->GetFPS();
        float ms = FrameProfiler::GetInstance()->GetMs();
        std::snprintf(dbgBuf, sizeof(dbgBuf), "%.0f FPS  %.2f ms", fps, ms);
        fontRenderer_.DrawString(dbgBuf, kDebugTextPosition.x, kDebugTextPosition.y, SceneVisualTuning::Training().debugTextScale, SceneVisualTuning::Training().debugTextColor);
    }
#endif
}

/** @brief ステージとプレイヤーを描画する */
void TrainingScene::Draw() {
    ID3D12GraphicsCommandList* cmd = dxCommon_->GetCommandList();

    // シャドウパス
    {
        const ScopedGpuSection gpuSection("影");
        shadowManager_->RunShadowPass(cmd, modelCommon_.get());
    }

    // SSAOノーマルキャプチャパス
    auto* ssao = SSAOEffect::GetInstance();
    if (ssao->IsEnabled()) {
        const ScopedGpuSection gpuSection("SSAO の法線");
        ssao->BeginNormalCapture(dxCommon_, camera_.get());
        GetStageEditor().DrawObjectNormals();
        for (auto& portal : warpPortals_) {
            portal.DrawForNormalCapture();
        }
        ssao->EndNormalCapture(dxCommon_);
    }

    // メイン3D描画
    dxCommon_->SetBackBufferRenderTarget();

    modelCommon_->CommonDrawSettings();
    objectCommon_->SetDefaultLight(cmd);
    shadowManager_->SetShadowMap(cmd, srvManager_);
    skydome_->Draw();

    for (auto& portal : warpPortals_) {
        portal.Draw();
    }
    weaponPickups_.Draw();
    bulletPool_.Draw();
    player_->Draw();
    pm_->Update(camera_.get());
    pm_->Draw(camera_.get());

    // ステージエディタの配置ブロックはここで描く（HUDテキストより前＝ブロックがUIパネルに重ならないように）
    // BaseScene::Render()側の自動呼び出しはWasObjectsDrawnThisFrame()で自動的にスキップされる
    GetStageEditor().DrawObjects();

    // SSAO計算 → ブラー → 乗算合成
    if (ssao->IsEnabled()) {
        const ScopedGpuSection gpuSection("SSAO の合成");
        ssao->Compute(dxCommon_, camera_.get());
        ssao->Blur(dxCommon_);
        dxCommon_->SetBackBufferRenderTarget(); // バックバッファに戻す
        ssao->Apply(dxCommon_, srvManager_);
    }
    // 2Dスプライト（テキストUI）
    spriteCommon_->CommonDrawSettings();
    if (pauseMenu_.IsPaused()) {
        // 一時停止中はHUDを隠してポーズメニューだけを見せる
        pauseMenu_.Draw(input_);
    } else {
        DrawWeaponSlotHud();
        SlashMark::GetInstance()->Draw();
        GetStageEditor().DrawUIText(fontRenderer_);
    }
    fontRenderer_.Draw();
    if (pauseMenu_.IsPaused()) {
        pauseMenu_.DrawCommandPreview({ dxCommon_, modelCommon_.get(), objectCommon_.get(), shadowManager_.get(), srvManager_,
            dxCommon_->GetCurrentBackBufferHandle() });
        spriteCommon_->CommonDrawSettings();
    }
}

/** @brief リソースを解放する */
void TrainingScene::Finalize() {
    pm_->ClearAllGroups();
    pm_->ClearFields();
    motionEditor_.Close(*player_);
    PlayerBridge::GetInstance()->ReleasePlayer(player_.get());
    SlashMark::GetInstance()->Clear();
}

} // namespace engine::game
