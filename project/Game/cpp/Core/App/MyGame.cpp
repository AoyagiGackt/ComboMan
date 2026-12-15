/**
 * @file MyGame.cpp
 * @brief Frameworkを継承したゲーム固有の初期化・更新・描画・シーン遷移制御（MyGame）の実装
 */
#include "MyGame.h"
#include "GpuProfiler.h"
#include "QuitConfirmDialog.h"
#include "TextDrawLog.h"
#include "EngineContext.h"
#include "GameActions.h"
#include "GameAudio.h"
#include "AnimationBlendTuning.h"
#include "AssetPack.h"
#include "Audio.h"
#include "BossBattleDirector.h"
#include "BossMotion.h"
#include "ClearScene.h"
#include "ComboMotion.h"
#include "CombatTuning.h"
#include "EnemyTuning.h"
#include "BitmapFontRenderer.h"
#include "EnemyBodyTuning.h"
#include "JsonHelper.h"
#include "EnemyLookTuning.h"
#include "EnemyFightStyle.h"
#include "EnemyBehaviorPattern.h"
#include "EnemyTypeLibrary.h"
#include "FinalBossTuning.h"
#include "GameRules.h"
#include "GameSounds.h"
#include "HitEffectLibrary.h"
#include "JsonConfigEditor.h"
#include "EditorUI.h"
#include "KickedBombPool.h"
#include "MonsterTraitTuning.h"
#include "WeaponFinisherTuning.h"
#include "FinisherPatternTuning.h"
#include "PlayerDefeat.h"
#include "BossExecution.h"
#include "PlayerTuning.h"
#include "ResultBackdrop.h"
#include "StageLiberation.h"
#include "StyleMeter.h"
#include "Logger.h"
#include "FrameProfiler.h"
#include "GameConstants.h"
#include "GamePlayScene.h"
#include "GameSettings.h"
#include "GamepadRumble.h"
#include "GrayscaleEffect.h"
#include "HsvFilter.h"
#include "ImGuiControlPanel.h"
#include "ImageFilter.h"
#include "Object3d.h"
#include "Object3dRenderQueue.h"
#include "ParticleManager.h"
#include "PipelineCache.h"
#include "InputBuffer.h"
#include "RenderPassGraph.h"
#include "PostEffectRenderTarget.h"
#include "SaveData.h"
#include "SceneFactory.h"
#include "SceneManager.h"
#include "ScoreManager.h"
#include "ScreenFlash.h"
#include "TextureManager.h"
#include "TimeManager.h"
#include "TitleScene.h"
#include "VignetteEffect.h"
#include <chrono>
#include <format>
#include <SrvManager.h>
#ifdef USE_IMGUI
#include "EditorFlowRow.h"
#include "EditorHub.h"
#include <imgui.h>
#endif
using namespace engine::graphics;

namespace engine {
namespace {
constexpr double kFileTimeTicksPerMillisecond = 10000.0; // FILETIMEは100ナノ秒単位
constexpr const char* kFontConfigPath = "Resources/Config/fonts.json"; // 文字の絵に使うフォントの指定

/** @brief 文字の絵に使うフォントをfonts.jsonから決める（書いていなければWindowsのフォント） */
void ConfigureGameFonts() {
    const nlohmann::json root = JsonHelper::Load(kFontConfigPath);
    if (!root.is_object()) {
        return;
    }
    FontRenderer::SetFontFiles(root.value("ascii", std::string()), root.value("japanese", std::string()));
    FontRenderer::SetOutlinePixels(root.value("outlinePixels", FontRenderer::kDefaultOutlinePixels));
    FontRenderer::SetOutlineOpacity(root.value("outlineOpacity", FontRenderer::kDefaultOutlineOpacity));
    FontRenderer::SetSyntheticBold(root.value("syntheticBold", true));
}
/** @brief 遅れを取り戻す2回目以降の更新に使ってよい、1回の描画あたりの時間（秒、1回分の更新の半分） */
constexpr double kCatchUpBudgetSeconds = engineConstants::kFrameDeltaTime * 0.5;

/** @brief exeのプロセスが作られてからの経過ミリ秒（main()より前の起動処理も含めて測るため） */
double MillisecondsSinceProcessStart() {
    FILETIME creation {}, exitTime {}, kernel {}, user {};
    GetProcessTimes(GetCurrentProcess(), &creation, &exitTime, &kernel, &user);
    FILETIME now {};
    GetSystemTimePreciseAsFileTime(&now);
    const ULARGE_INTEGER start { { creation.dwLowDateTime, creation.dwHighDateTime } };
    const ULARGE_INTEGER current { { now.dwLowDateTime, now.dwHighDateTime } };
    return static_cast<double>(current.QuadPart - start.QuadPart) / kFileTimeTicksPerMillisecond;
}

/** @brief ロード時間の比較用に、目印付きでログへ出す（素材の読み方のモードも添える） */
void LogLoadProfile(const std::string& label) {
    const char* mode = engine::Services().assetPack->GetMode() == AssetPack::Mode::kUse ? "use"
        : engine::Services().assetPack->IsCooking() ? "cook" : "off";
    Logger::Log("[LoadProfile] " + label + ": " + std::to_string(static_cast<int>(MillisecondsSinceProcessStart()))
        + " ms（exe起動から, pak=" + mode + "）");
}

#ifdef USE_IMGUI
/**
 * @brief 今のシーンの名前と、戻る・前へ・次へ・一覧から選んで移動する操作を描く
 * @note 前へ・次へは開始シーンの一覧の順に進み、端まで行くと反対の端へ回る
 */
void DrawSceneNavigation() {
    using game::SceneManager;
    SceneManager* scenes = SceneManager::GetInstance();
    const std::string& current = scenes->GetCurrentSceneName();
    const int count = SceneManager::GetDebugStartSceneCount();
    const int currentIndex = SceneManager::FindDebugStartSceneIndex(current);
    ImGui::Text("今のシーン: %s", SceneManager::SceneLabelFor(current).c_str());

    // さっきまで開いていたシーンへ戻る
    const bool canGoBack = scenes->CanGoBack();
    const std::string backLabel = canGoBack
        ? "戻る（" + SceneManager::SceneLabelFor(scenes->PreviousSceneName()) + "）"
        : std::string("戻る");
    ImGui::BeginDisabled(!canGoBack);
    if (ImGui::Button(backLabel.c_str())) {
        scenes->GoBack();
    }
    ImGui::EndDisabled();

    // 一覧の順で1つ前と1つ後のシーン（一覧に無いシーンにいる時は先頭と末尾から）
    const int previousIndex = currentIndex < 0 ? count - 1 : (currentIndex + count - 1) % count;
    const int nextIndex = currentIndex < 0 ? 0 : (currentIndex + 1) % count;
    const std::string previousLabel = std::string("< 前: ") + SceneManager::GetDebugStartSceneLabel(previousIndex);
    const std::string nextLabel = std::string("次: ") + SceneManager::GetDebugStartSceneLabel(nextIndex) + " >";
    // 入りきらなければ次の行へ回す（シーンの名前が長くてもはみ出さない）
    editor::FlowRow row;
    if (row.Button(previousLabel.c_str())) {
        scenes->OpenSceneFromEditor(SceneManager::GetDebugStartSceneName(previousIndex));
    }
    if (row.Button(nextLabel.c_str())) {
        scenes->OpenSceneFromEditor(SceneManager::GetDebugStartSceneName(nextIndex));
    }

    // 一覧から選んで直接移動する（今のシーンを選び直すと最初からやり直せる）
    ImGui::TextDisabled("シーンを選んで移動");
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##sceneJump", SceneManager::SceneLabelFor(current).c_str())) {
        for (int index = 0; index < count; ++index) {
            if (ImGui::Selectable(SceneManager::GetDebugStartSceneLabel(index), index == currentIndex)) {
                scenes->OpenSceneFromEditor(SceneManager::GetDebugStartSceneName(index));
            }
        }
        ImGui::EndCombo();
    }
}

/** @brief 場面の名前を、F8の一覧に出す日本語の名前にする（表に無ければそのまま） */
std::string ScenePlaceLabel(const std::string& sceneName) {
    // 場面の名前と一覧に出す名前
    static constexpr std::pair<const char*, const char*> kPlaceLabels[] = {
        { "TITLE", "タイトル" }, { "MAP", "ステージ選択" }, { "GAMEPLAY", "本編" }, { "TRAINING", "トレーニング" },
        { "BATTLETEST", "戦闘テスト" }, { "OPTIONS", "オプション" }, { "CLEAR", "クリア" }, { "GAMEOVER", "ゲームオーバー" },
    };
    for (const auto& [name, label] : kPlaceLabels) {
        if (sceneName == name) {
            return label;
        }
    }
    return sceneName;
}

/** @brief 調整値エディタの対象フォルダと、保存したらすぐ読み直す設定ファイルを登録する */
void SetupConfigEditor() {
    auto* editor = JsonConfigEditor::GetInstance();
    editor->Initialize("Resources/Config", "Resources/Config/UI/tuning_labels.json", "Resources");
    // ここに無いファイルは保存しても次回起動時の反映になる（起動時に部品の数を決める演出などは、途中で読み直すと数が合わなくなるため登録しない）
    editor->SetReloadCallback("player_params.json", [] { game::PlayerTuning::Reload(); });
    editor->SetReloadCallback("combat_tuning.json", [] { game::CombatTuning::GetInstance()->Reload(); });
    editor->SetReloadCallback("animation_blend.json", [] { game::AnimationBlendTuning::Reload(); });
    editor->SetReloadCallback("enemy_looks.json", [] { game::EnemyLookTuning::Reload(); });
    editor->SetReloadCallback("enemy_behavior_patterns.json", [] { game::EnemyBehaviorPattern::Reload(); });
    editor->SetReloadCallback("enemy_fight_styles.json", [] { game::EnemyFightStyle::Reload(); });
    editor->SetReloadCallback("enemy_bodies.json", [] { game::enemyBody::Reload(); });
    editor->SetReloadCallback("enemy_params.json", [] { game::EnemyTuning::GetInstance()->Reload(); });
    editor->SetReloadCallback("enemy_types.json", [] { game::EnemyTypeLibrary::GetInstance()->Reload(); });
    editor->SetReloadCallback("game_rules.json", [] { game::GameRules::GetInstance()->Reload(); });
    editor->SetReloadCallback("hit_effects.json", [] { game::HitEffectLibrary::GetInstance()->Reload(); });
    editor->SetReloadCallback("style_meter.json", [] { game::StyleMeter::ReloadTuning(); });
    editor->SetReloadCallback("player_defeat.json", [] { game::PlayerDefeat::ReloadTuning(); });
    editor->SetReloadCallback("boss_execution.json", [] { game::BossExecution::ReloadTuning(); });
    editor->SetReloadCallback("stage_liberation.json", [] { game::StageLiberation::ReloadTuning(); });
    editor->SetReloadCallback("result_backdrop.json", [] { game::ResultBackdrop::ReloadTuning(); });
    editor->SetReloadCallback("clear_scene.json", [] { game::ClearScene::ReloadTuning(); });
    // 撃ち出す剣の数は闘技場を開いた時に決まるが、呼ぶ本数は剣の数で止めるので読み直してもよい
    editor->SetReloadCallback("final_boss.json", [] { game::FinalBossTuningStore::Reload(); });
    // ボスの名前と技の並びは、次に戦うボスを結び付けた時から使われる
    editor->SetReloadCallback("boss_battle.json", [] { game::BossBattleTuningStore::Reload(); });
    // ボスの技ごとの動きは、読み直した次のフレームから使われる
    editor->SetReloadCallback("boss_motion.json", [] { game::BossMotionLibrary::Reload(); });
    // 飛んでいる爆弾の見た目は最初に読み込んだモデルのまま（速さや当たりの大きさは読み直せる）
    editor->SetReloadCallback("bomb_kick.json", [] { game::BombKickTuningStore::Reload(); });
    // 締めの動作の数値と演出は読み直せる（打ち上げ技の有無はコンボの表を作る起動時だけ見る）
    editor->SetReloadCallback("weapon_finishers.json", [] { game::WeaponFinisherTuning::Reload(); });
    editor->SetReloadCallback("finisher_patterns.json", [] { game::FinisherPatternTuning::Reload(); });
    editor->SetReloadCallback("monster_traits.json", [] { game::MonsterTraitTuning::Reload(); });
    editor->SetReloadCallback("sounds.json", [] { game::gameSounds::Reload(); });
    editor->SetReloadCallback("bgm.json", [] { Audio::ReloadBGMConfig(); });
}
#endif
} // namespace
using namespace engine::game;

/** @brief 確認画面の描画資源は基盤の初期化後に用意する */
MyGame::MyGame() = default;

/** @brief 所有する確認画面の型が確定した場所で破棄する */
MyGame::~MyGame() = default;

/** @brief 自動テストと確認中の再押下はそのまま終了判定へ渡す */
bool MyGame::ShouldEndOnEscape() {
    if (smokeTest_.IsRunning() || quitConfirmDialog_->IsOpen()) {
        return true;
    }
    quitConfirmDialog_->Open();
    return false;
}

/** @brief 重かったフレームの記録にはシーンの名前を添える */
std::string MyGame::PlaceName() const {
    return SceneManager::GetInstance()->GetCurrentSceneName();
}

/** @brief ゲーム固有の初期化処理 */
void MyGame::Initialize() {
    // 自動テストで起動していれば、乱数を作る物より先に乱数の元の種を決める（同じ種なら同じ動きになる）
    SmokeTestRunner::ApplySeedFromCommandLine(gameSmokeTest_);

    // 技の動きは設定の中で一番大きく最初のフレームで読むと画面が止まるので先に裏で読み始める
    motionLoader_ = std::jthread([] {
        const auto start = std::chrono::steady_clock::now();
        game::ComboMotionLibrary::GetInstance();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
        Logger::LogInfo("[LoadProfile] 技の動きの読み込み（裏）: " + std::to_string(elapsed.count()) + " ms");
    });

    // 基盤の初期化
    Framework::Initialize();
    GetInput()->SetActionTable(GameActionTable());
    GetInput()->SetPromptResolver(ResolveMovementPrompt);
    // 曲の表とメニュー音はゲームが決めて、エンジンの音へ渡す
    ConfigureGameAudio(*GetAudio());
    // 文字の絵は最初のシーンで作るので、その前にフォントを決める
    ConfigureGameFonts();

    // 工場を作る
    sceneFactory_ = std::make_unique<SceneFactory>();

    // SceneManagerに工場を教える
    SceneManager::GetInstance()->SetSceneFactory(sceneFactory_.get());

    // 最初のBGMが鳴る前に、保存済みの音量設定を反映する
    GameSettingsManager::GetInstance()->Load();
    GamepadRumble::GetInstance()->SetEnabled(GameSettingsManager::GetInstance()->Get().vibration);
    const GameSettings& s = GameSettingsManager::GetInstance()->Get();
    GetAudio()->SetBGMVolume(s.bgmVolume);
    GetAudio()->SetSEVolume(s.seVolume);

    // タイトルのメニュー判定より前にセーブを読み込む
    SaveDataManager::GetInstance()->Load();

    // 最初のシーンを工場経由でセットする
    LogLoadProfile("エンジン初期化完了");
    SceneManager::GetInstance()->Initialize(
        GetDirectXCommon(),
        GetInput(),
        GetAudio(),
        GetImGuiManager());
    LogLoadProfile("タイトル準備完了");

    // シーンを切り替えても同じ確認画面の描画資源を使う
    quitConfirmDialog_ = std::make_unique<game::QuitConfirmDialog>();
    quitConfirmDialog_->Initialize(GetDirectXCommon());

    // スコアランキングを読み込む（コンティニューデータと通算記録はシーン生成の前に読み込み済み）
    ScoreManager::GetInstance()->LoadScores();

    // スクリーンフラッシュ初期化
    ScreenFlash::GetInstance()->Initialize(GetDirectXCommon());

    // --smoke-testで起動したら自動テストプレイを始める（画面の更新を待たずに速く回すためVSyncは切る）
    // --realtimeも付けた時は、人が画面を見ながら確かめられるよう、ふだんの速さのまま進める
    if (smokeTest_.StartIfRequested(GetInput(), GetDirectXCommon(), gameSmokeTest_) && !smokeTest_.WantsRealtime()) {
        GetDirectXCommon()->SetVSyncEnabled(false);
        // 1秒60フレームで待つのもやめ、手順の表のspeedの回数だけ1回の描画の間にゲームを進める
        GetDirectXCommon()->GetFrameLimiter().SetEnabled(false);
        fastSmokeTest_ = true;
    }

#ifdef USE_IMGUI
    SetupConfigEditor();
#endif
}

/** @brief ゲーム固有の更新処理（自動テストの速回しの時は、1回描くごとに何回か進める） */
void MyGame::Update() {
    // 確認中は入力だけを取り直し閉じる操作を背後のシーンへ渡さない
    if (quitConfirmDialog_->IsOpen()) {
        Framework::Update();
        // 曲は再生しながら読み足しているので止めると途中で途切れる
        GetAudio()->Update(gameConstants::kFrameDeltaTime);
        if (!GetInput()->TriggerKey(DIK_ESCAPE) && quitConfirmDialog_->Update(*GetInput())) {
            RequestEnd();
        }
        frameClock_.Reset();
        GetImGuiManager()->End();
        return;
    }
    quitConfirmDialog_->InvalidateBackground();

    // 自動テストの速さが等速と速回しの間で変わったら（再生で見つけた所が近づいた時・PageUp / PageDown）、
    // VSyncと1秒60フレームの待ちを合わせ直す
    const bool wantsFast = smokeTest_.IsRunning() && !smokeTest_.WantsRealtime();
    if (wantsFast != fastSmokeTest_) {
        GetDirectXCommon()->SetVSyncEnabled(!wantsFast);
        GetDirectXCommon()->GetFrameLimiter().SetEnabled(!wantsFast);
        fastSmokeTest_ = wantsFast;
    }
    // 1回の更新で進める時間は固定のまま、重くて描画が遅れた時だけ遅れた分の回数を回す（速回しの自動テストは決まった回数）
    const int updates = fastSmokeTest_ ? smokeTest_.GetUpdatesPerDraw() : frameClock_.UpdatesThisFrame();
    const auto loopStart = std::chrono::steady_clock::now();
    for (int i = 0; i < updates; ++i) {
        // 更新そのものが重いPCでは、取り戻しの更新を重ねるほど次の描画が遅れてさらに遅れる
        // 決めた時間を使い切ったら残りは取り戻さず、遅れは捨てる（速回しの自動テストは回数どおり回す）
        if (i > 0 && !fastSmokeTest_
            && std::chrono::duration<double>(std::chrono::steady_clock::now() - loopStart).count() >= kCatchUpBudgetSeconds) {
            break;
        }
        // 描かなかった回のImGuiのフレームは、次を始める前に閉じておく
        if (i > 0) {
            GetImGuiManager()->EndFrameWithoutRender();
        }
        UpdateOnce();
        // 追いつき更新で押下が消える前に基盤の終了判定へ渡す
        if (IsEndRequested() || GetInput()->TriggerKey(DIK_ESCAPE)) {
            return;
        }
    }
}

#ifdef USE_IMGUI
/** @brief エンジンの状態と描画の切り替えと音量を並べる */
void MyGame::DrawEngineStatus() {
    GpuProfiler::GetInstance()->DrawImGuiContents();
    ImGui::Separator();
    ImGui::Text("Gamepad %s", GetInput()->IsGamepadConnected() ? "Connected" : "Disconnected");
    // 配置物の描画を複数のスレッドでバンドルへ記録するか（切って重さを比べられる）
    bool parallelRecording = ParallelBundleRecorder::IsEnabled();
    if (ImGui::Checkbox("配置物の描画を複数のスレッドで記録", &parallelRecording)) {
        ParallelBundleRecorder::SetEnabled(parallelRecording);
    }
    bool hotReloadEnabled = engine::Services().textures->IsHotReloadEnabled();
    if (ImGui::Checkbox("ゲーム中のテクスチャホットリロード", &hotReloadEnabled)) {
        engine::Services().textures->SetHotReloadEnabled(hotReloadEnabled);
    }

    // 画面外の3Dの物を描かない判定（切ると全部描くので、数と重さを比べられる）
    bool frustumCulling = Object3d::IsFrustumCullingEnabled();
    if (ImGui::Checkbox("画面外の物を描かない", &frustumCulling)) {
        Object3d::SetFrustumCullingEnabled(frustumCulling);
    }
    ImGui::Text("3D の物  描いた %u  画面外で省いた %u", lastDrawnObjects_, lastCulledObjects_);
    // 配置物をモデルごと・手前からの順に並べて描くか（切ると置いた順のまま描くので、重さを比べられる）
    bool sortObjects = Object3dRenderQueue::IsSortingEnabled();
    if (ImGui::Checkbox("配置物を並べ替えて描く", &sortObjects)) {
        Object3dRenderQueue::SetSortingEnabled(sortObjects);
    }
    // 同じモデル・同じ見た目の配置物を1回の命令でまとめて描くか（並べ替えを切ると使わない）
    bool instancing = Object3dRenderQueue::IsInstancingEnabled();
    if (ImGui::Checkbox("同じ配置物をまとめて1回で描く", &instancing)) {
        Object3dRenderQueue::SetInstancingEnabled(instancing);
    }
    ImGui::Text("配置物  描いた %u  命令 %u  まとめ描き %u", lastQueueStats_.drawn, lastQueueStats_.drawCalls, lastQueueStats_.instancedObjects);
    // 捨てられたGPUの資源のうち、GPUが使い終わるのを待っている数
    ImGui::Text("解放待ちの GPU 資源 %zu", GetDirectXCommon()->GetDeferredReleaseQueue().GetPendingCount());
    // GPUが数えて描いた粒の数（数フレーム前の値を読み戻したもの）
    ImGui::Text("生きている粒 %u", engine::Services().particles->GetGpuAliveParticleCount());
    // パイプラインの保存と再利用（2回目の起動から取り出せる数が増える）と、シェーダーのホットリロード
    const PipelineCache::Stats pipelineStats = PipelineCache::GetInstance()->GetStats();
    ImGui::Text("パイプライン  保存から %u  新しく %u  %.1f ms  読み直し %u", pipelineStats.hits, pipelineStats.misses,
        pipelineStats.createMilliseconds, pipelineStats.reloaded);
    bool shaderHotReload = PipelineCache::GetInstance()->IsHotReloadEnabled();
    if (ImGui::Checkbox("ゲーム中のシェーダーホットリロード", &shaderHotReload)) {
        PipelineCache::GetInstance()->SetHotReloadEnabled(shaderHotReload);
    }

    bool vsync = GetDirectXCommon()->IsVSyncEnabled();
    if (ImGui::Checkbox("VSync", &vsync)) {
        GetDirectXCommon()->SetVSyncEnabled(vsync);
    }

    GameSettings settings = GameSettingsManager::GetInstance()->Get();
    bool settingsChanged = false;
    settingsChanged |= ImGui::SliderFloat("BGM", &settings.bgmVolume, 0.0f, 1.0f);
    settingsChanged |= ImGui::SliderFloat("SE", &settings.seVolume, 0.0f, 1.0f);
    if (settingsChanged) {
        GetAudio()->SetBGMVolume(settings.bgmVolume);
        GetAudio()->SetSEVolume(settings.seVolume);
        GameSettingsManager::GetInstance()->Apply(settings);
        GameSettingsManager::GetInstance()->Save();
    }
}
#endif

#ifdef USE_IMGUI
/** @brief F8で開くエディタとツールの窓を描く */
void MyGame::DrawEditorHubWindow() {
    auto* editorHub = editor::EditorHub::GetInstance();
    const bool panelOpen = ImGui::Begin("エディタとツール (F8)", &showEngineDiagnostics_);
    if (panelOpen) {
        // 今のシーンで使えるエディタを、キーを覚えなくても開けるように並べる
        ImGui::SeparatorText("シーンの移動");
        DrawSceneNavigation();
        ImGui::SeparatorText("エディタ");
        editorHub->DrawList();
        // 調整値のJSONをテキストエディタなどで直した時に、起動し直さずにまとめて反映する
        if (ImGui::Button("実行中に反映できる設定を読み直す")) {
            const JsonConfigEditor::ReloadAllResult reloaded = JsonConfigEditor::GetInstance()->ReloadAll();
            configReloadStatus_ = std::format("ゲームへ {} 個読み直しました、ほかの設定ファイルは次の起動から反映されます", reloaded.gameReloaded);
            if (reloaded.keptUnsaved > 0) {
                configReloadStatus_ += std::format("（調整値エディタで保存していない {} 個は変更を残すため表示をそのままにしました）", reloaded.keptUnsaved);
            }
        }
        if (ImGui::IsItemHovered()) {
            graphics::editorUI::TooltipWrapped("途中で読み直しても安全な設定ファイルだけが対象です、敵の数や部品の数など起動の時に決まる物は次の起動から反映されます");
        }
        if (!configReloadStatus_.empty()) {
            graphics::editorUI::TextDisabledWrapped("%s", configReloadStatus_.c_str());
        }
        ImGui::SeparatorText("エンジンの状態");
        DrawEngineStatus();
    }
    ImGui::End();
}
#endif

#ifdef USE_IMGUI
/** @brief どの場面でも使えるエディタの開閉を受け付けて描く */
void MyGame::UpdateEditors() {
    // F8でエディタの一覧とエンジン共通の実行時診断を開閉する
    if (GetInput()->TriggerKey(DIK_F8)) {
        showEngineDiagnostics_ = !showEngineDiagnostics_;
    }
    // どのシーンでも使えるエディタも一覧に載せ、一覧で押されたら開閉する
    auto* editorHub = editor::EditorHub::GetInstance();
    if (editorHub->Offer("tuning", "調整値エディタ", "", "プレイヤーや敵の強さ、演出の長さなどの数値を日本語の名前と説明を見ながら直します",
            JsonConfigEditor::GetInstance()->IsOpen())) {
        JsonConfigEditor::GetInstance()->Toggle();
    }
    if (editorHub->Offer("sound", "音の割り当て", "", "効果音や曲をどの場面で鳴らすかを選びます", showSoundAssignEditor_)) {
        showSoundAssignEditor_ = !showSoundAssignEditor_;
    }
    if (editorHub->Offer("postProcess", "画面の効果の順番", "", "ブルーム・トーンマップ・空間のゆがみなどを掛ける順番と掛けるかどうかを場面ごとに決めます", showPostProcessEditor_)) {
        showPostProcessEditor_ = !showPostProcessEditor_;
    }
    if (showEngineDiagnostics_) {
        DrawEditorHubWindow();
    }
    JsonConfigEditor::GetInstance()->Draw();
    soundAssignEditor_.Draw(&showSoundAssignEditor_);
    postProcessEditor_.Draw(&showPostProcessEditor_);
    // このフレームの一覧を片付け、押された開閉の頼みを次のフレームへ渡す
    editorHub->EndFrame();
}
#endif

/** @brief ゲームを1回分進める */
void MyGame::UpdateOnce() {
    // 自動テストの間は1回の更新の重さを測り始める
    smokeTest_.BeginUpdate();

    // 基盤の更新
    Framework::Update();

#ifdef USE_IMGUI
    // F8の一覧で、ほかの場面にあるエディタの使い道を出すため、今の場面の名前を渡す
    {
        editor::EditorHub::GetInstance()->SetPlaceLabel(ScenePlaceLabel(SceneManager::GetInstance()->GetCurrentSceneName()));
    }
#endif

    // 入力バッファ更新（Input::Update()の直後）
    InputBuffer::GetInstance()->Update(GetInput());

    // 時間管理・オーディオフェードを毎フレーム更新
    engine::Services().time->Update();
    GetAudio()->Update(gameConstants::kFrameDeltaTime);

    // 遅延コールバック・スクリーンフラッシュを毎フレーム更新
    ScreenFlash::GetInstance()->Update(gameConstants::kFrameDeltaTime);

#ifdef _DEBUG
    // テクスチャのホットリロード（保存したら即座に反映、開発時のみ）
    engine::Services().textures->CheckHotReload();
#endif

    // シーンマネージャー更新
    SceneManager::GetInstance()->Update();

    // 自動テストプレイの手順を進める（押したキーは次のフレームの入力から効く）、終えたらゲームを閉じる
    if (smokeTest_.Update()) {
        RequestEnd();
    }

#ifdef USE_IMGUI
    UpdateEditors();
#endif

    ImGuiControlPanel::ShowControls();

    // ImGui終了処理
    GetImGuiManager()->End();
}

/** @brief ゲーム固有の描画処理 */
void MyGame::Draw() {
    if (engine::graphics::textDrawLog::IsEnabled()) {
        engine::graphics::textDrawLog::Clear();
    }
    // バックバッファとSRVヒープを描画できる状態にする
    GetDirectXCommon()->PreDraw();
    // 前のフレームに数えた、描いた数と画面外で省いた数を診断パネル用に取っておく
    const Object3d::CullingStats cullingStats = Object3d::TakeCullingStats();
    lastDrawnObjects_ = cullingStats.drawn;
    lastCulledObjects_ = cullingStats.culled;
    lastQueueStats_ = Object3dRenderQueue::TakeFrameStats();
    // 解放待ちの数え上げはここで1フレームに1回だけ進める（PreDrawは描画中に何度も呼ばれる）
    engine::Services().srvManager->BeginFrame();
    engine::Services().srvManager->PreDraw();

    // ポストエフェクトの候補（FindActivePostEffectに渡す優先順）
    auto* gs = GrayscaleEffect::GetInstance();
    auto* imgFilter = ImageFilter::GetInstance();
    auto* hsv = HsvFilter::GetInstance();

    // オフスクリーンRTVへの描画に対応していないシーンでは
    // BeginScene/EndScene/Applyを呼ばない、呼んでしまうと、シーン側が何も描き込まない
    // オフスクリーンテクスチャでバックバッファが上書きされ、画面から絵が消えてしまう
    const bool postEffectsSupported = SceneManager::GetInstance()->CurrentScenePostEffectsSupported();

    // 確認中は保存した絵を使いシーンの文字や演出を再び積まない
    const bool drawScene = !quitConfirmDialog_->PrepareBackground();
    RenderPassGraph graph(GetDirectXCommon());

    // 同じ優先順で選んだエフェクトに開始と合成を委譲する
    IPostEffectSource* activeEffect = postEffectsSupported ? FindActivePostEffect({ imgFilter, gs, hsv }) : nullptr;
    // シーンの描き込み先は、描き始めのパスで描画先、合成のパスで読む状態にする（バリアはグラフが宣言から入れる）
    ID3D12Resource* sceneTexture = activeEffect != nullptr ? activeEffect->GetSceneTexture() : nullptr;
    graph.AddPass("Scene Capture Begin", { .writes = { WriteRenderTarget(sceneTexture) } }, [activeEffect] {
        activeEffect->BeginScene();
    }, drawScene && activeEffect != nullptr);

    graph.AddPass("Scene", [] {
        SceneManager::GetInstance()->Draw();
    }, drawScene);

    graph.AddPass("Post Effects", { .reads = { ReadTexture(sceneTexture) } }, [activeEffect] {
        activeEffect->EndScene();
        activeEffect->Apply(engine::Services().srvManager);
    }, drawScene && activeEffect != nullptr);

    // ポストエフェクトの後に、画面全体へかける演出・遷移・エディタ用の取り込み・デバッグUIの順で重ねる
    graph.AddPass("Vignette", [] {
        VignetteEffect::GetInstance()->Apply();
    }, drawScene);
    graph.AddPass("Screen Flash", [] {
        ScreenFlash::GetInstance()->Draw();
    }, drawScene);
    graph.AddPass("Scene Transition", [] {
        SceneManager::GetInstance()->DrawTransition();
    }, drawScene);
    graph.AddPass("Quit Confirm", [this] {
        quitConfirmDialog_->Draw(*GetInput());
    }, quitConfirmDialog_->IsOpen() || !drawScene);
    // 取り込みは画面を塗りつぶすので確認画面を出している間は行わない
    graph.AddPass("Editor Preview", [] {
        SceneManager::GetInstance()->CaptureEditorPreview();
    }, !quitConfirmDialog_->IsOpen());
    graph.AddPass("Diagnostics UI", [this] {
        GetImGuiManager()->Draw(GetDirectXCommon());
    }, !quitConfirmDialog_->IsOpen());
    graph.Execute();
    smokeTest_.OnDrawn();

    GetDirectXCommon()->PostDraw();
    // このフレームに解放したデスクリプタは、今積んだフェンスの値までGPUが進んでから再利用する
    engine::Services().srvManager->EndFrame();
}

/** @brief ゲーム固有の終了処理 */
void MyGame::Finalize() {
    SceneManager::GetInstance()->Finalize();
    // シーン終了で最後の描画を待ってから確認画面の資源を解放する
    quitConfirmDialog_.reset();

    Framework::Finalize();
}

} // namespace engine
