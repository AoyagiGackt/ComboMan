/**
 * @file GamePlaySceneDraw.cpp
 * @brief GamePlaySceneのフィニッシャー演出・クリア判定・メイン描画パスを実装するファイル
 * @note GamePlaySceneの演出と描画だけをGamePlayScene.cppから分けて置いている（クラスはGamePlaySceneのまま）
 */
#include "GamePlayScene.h"
#include "FinalBossBattle.h"
#include "ClearFinish.h"
#include "ResultBackdrop.h"
#include "KickedBombPool.h"
#include "ThrownWeaponPool.h"
#include "ComboFeelDirector.h"
#include "FeelTier.h"
#include "EngineContext.h"
#include "GameActions.h"
#include "GameSounds.h"
#include "HitEffectLibrary.h"
#include "TextBufferCapacity.h"
#include "AudioBridge.h"
#include "CombatTuning.h"
#include "GameConstants.h"
#include "GameFlags.h"
#include "GameRules.h"
#include "GamePlaySceneInitializer.h"
#include "GpuProfiler.h"
#include "GrayscaleEffect.h"
#include "HsvFilter.h"
#include "ImGuiControlPanel.h"
#include "ImageFilter.h"
#include "ParticleManager.h"
#include "PipelineStateGuard.h"
#include "PlayerBridge.h"
#include "PostEffectRenderTarget.h"
#include "RunData.h"
#include "SaveData.h"
#include "SceneManager.h"
#include "ScreenFlash.h"
#include "SlashMark.h"
#include "StageEditor.h"
#include "StringUtility.h"
#include "TextureManager.h"
#include "UILayout.h"
#include "FinisherEffects.h"
#include "FinisherPatternTuning.h"
#include "WeaponManager.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <utility>
using namespace engine::graphics;

namespace engine::game {
namespace {
// ボスの武器吸収
constexpr float kMinAbsorbDirectionLength = 0.001f;

// クリア結果画面
constexpr Vector2 kClearTitlePosition = { 490.0f, 200.0f };
constexpr float kClearTitleScale = 4.0f;
constexpr Vector4 kClearTitleColor = { 1.0f, 1.0f, 0.3f, 1.0f };
constexpr Vector2 kStyleLabelPosition = { 420.0f, 310.0f };
constexpr float kStyleLabelScale = 3.0f;
constexpr Vector4 kStyleLabelColor = { 0.8f, 0.8f, 0.8f, 1.0f };
constexpr Vector2 kRankPosition = { 580.0f, 305.0f };
constexpr float kRankScale = 4.0f;
constexpr Vector4 kRankColor = { 1.0f, 0.5f, 0.1f, 1.0f };
constexpr Vector2 kScorePosition = { 500.0f, 410.0f };
constexpr float kScoreScale = 2.5f;
constexpr Vector4 kScoreColor = { 0.85f, 0.95f, 1.0f, 1.0f };
// エネルギーコアの回収数の行（スコアの下、全部集めていない時は控えめな色）
constexpr Vector2 kPickupCountPosition = { 500.0f, 480.0f };
constexpr Vector4 kPickupCountColor = { 0.75f, 0.8f, 0.85f, 1.0f };
// エネルギーコア全回収のボーナス行（回収数の下）
constexpr Vector2 kPickupBonusPosition = { 500.0f, 515.0f };
constexpr float kPickupBonusScale = 1.6f;
constexpr Vector4 kPickupBonusColor = { 1.0f, 0.9f, 0.35f, 1.0f };
constexpr int kNoPickupBonus = 0; // 全回収していない時のボーナス
constexpr int kNoPickups = 0; // エネルギーコアが置かれていないステージの個数

// フィニッシャーが当たる範囲（画面の端に体がかかった敵も入るよう、映る範囲より少し広げる）
constexpr float kFinisherScreenMargin = 1.0f;

}

/** @brief カメラに映っている、まだ倒れていない敵（ステージの主の敵と道中の敵）を集める */
std::vector<EnemyEntity*> GamePlayScene::CollectOnScreenEnemies() const {
    const Vector3& cameraPos = camera_->GetTranslate();
    const float halfWidth = gameConstants::kCameraHalfW + kFinisherScreenMargin;
    const float halfHeight = gameConstants::kCameraHalfH + kFinisherScreenMargin;
    auto isTarget = [&](const EnemyEntity* enemy) {
        if (enemy == nullptr || enemy->IsDefeated()) {
            return false;
        }
        const Vector3 pos = enemy->GetPosition();
        return std::abs(pos.x - cameraPos.x) <= halfWidth && std::abs(pos.y - cameraPos.y) <= halfHeight;
    };
    std::vector<EnemyEntity*> targets;
    if (isTarget(enemy_)) {
        targets.push_back(enemy_);
    }
    for (const WeaponEnemyEntry& entry : weaponEnemies_) {
        if (isTarget(entry.enemy)) {
            targets.push_back(entry.enemy);
        }
    }
    return targets;
}

/** @brief フィニッシャーで狙う敵を、画面内でプレイヤーに一番近い敵に決める（いなければnullptr） */
EnemyEntity* GamePlayScene::ChooseFinisherFocusEnemy() const {
    const Vector3& ppos = player_->GetPosition();
    EnemyEntity* focus = nullptr;
    float nearest = (std::numeric_limits<float>::max)();
    for (EnemyEntity* target : CollectOnScreenEnemies()) {
        const Vector3& pos = target->GetPosition();
        const float dx = pos.x - ppos.x;
        const float dy = pos.y - ppos.y;
        const float distanceSq = dx * dx + dy * dy;
        if (distanceSq < nearest) {
            nearest = distanceSq;
            focus = target;
        }
    }
    return focus;
}

/** @brief 敵のまわりに刻む型の時だけ、演出の中心を狙った敵の今の位置へ合わせ直す（打ち上がって動いても斬撃線が敵に重なるように） */
void GamePlayScene::FollowFinisherFocusEnemy() {
    const FinisherPatternData& pattern = FinisherPatternTuning::Get(WeaponManager::GetInstance()->GetCurrent().type);
    if (finisherFocusEnemy_ == nullptr || !IsEnemyCenteredPattern(pattern.pattern)) {
        return;
    }
    // 画面の外へ出た敵や消えた敵は追わず、最後に合わせた位置のまま斬る
    for (const EnemyEntity* target : CollectOnScreenEnemies()) {
        if (target == finisherFocusEnemy_) {
            finisherFocus_ = target->GetPosition();
            return;
        }
    }
}

/** @brief フィニッシャーの斬撃を1本出して画面内の敵に当て次の1本までの間を決める */
void GamePlayScene::StrikeFinisherBeat(const Vector3& epos) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    auto* tm = engine::Services().time;
    // 持っている武器ごとの刻み方で、画面を高速で斬り刻む
    const auto* wm = WeaponManager::GetInstance();
    const finisherEffects::BeatSlash slash = finisherEffects::SpawnBeatSlash(rng_, {
        .cameraPos = camera_->GetTranslate(),
        .focus = epos,
        .lineIndex = finisherLineIdx_,
        .weapon = wm->GetCurrent().type,
        .weaponColor = ColorFromArray(wm->GetCurrent().effectColor),
    });
    finisherSlashes_.push_back(slash);

    // 1本ごとに画面内の敵すべてへ実際にヒットさせ、空中に拘束し続ける
    for (EnemyEntity* target : CollectOnScreenEnemies()) {
        if (target == enemy_) {
            RecordBossMeleeHit(wm->GetCurrent().type);
        }
        target->TakeDamage(CombatTune().finisherLineDamage);
        target->Launch(CombatTune().finisherBeatLaunchSpeed);
    }
    styleMeter_ = std::clamp(styleMeter_ + CombatTune().finisherBeatStyleGain, 0.0f, 1.0f);

    tm->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopFinisherBeat));
    cameraShaker_.Request(visuals.beatShakeAmount, visuals.beatShakeSeconds);
    sceneShared::EmitFinisherSlashLine(pm_, "sword_slash", "hit_spark",
        { slash.center.x, slash.center.y, 0.0f }, slash.angle, slash.length);
    gameSounds::Play(SoundCue::kFinisherBeat);

    // 空間にガラス質の刃を明滅させ歪みを脈動させる
    finisherEffects::EmitBeatBlades(bladeFlash_, { slash.center.x, slash.center.y, epos.z });
    spaceWarp_.AddImpulse(visuals.beatWarpImpulse);

    finisherLineIdx_++;
    finisherBeatTimer_ = CombatTune().FinisherBeatDelayAfter(finisherLineIdx_);
}

/** @brief 溜めた斬撃を炸裂させてフィニッシャーを終える（ステージの主の敵に当たれば体を破片に差し替える） */
void GamePlayScene::ReleaseFinisherSlash(const Vector3& epos) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    auto* tm = engine::Services().time;
    // 解放 溜めた斬撃が一斉に炸裂する
    finisherActive_ = false;
    finisherFocusEnemy_ = nullptr;
    gameSounds::Play(SoundCue::kFinisherRelease);
    tm->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopFinisherSlash));
    cameraShaker_.Request(HitEffectLibrary::GetInstance()->SceneParticles().shakeFinisherSlashAmt, HitEffectLibrary::GetInstance()->SceneParticles().shakeFinisherSlashDur);
    styleMeter_ = std::clamp(styleMeter_ + CombatTune().finisherReleaseStyleGain, 0.0f, 1.0f);
    // 解放の一撃も画面内の敵すべてに当てる
    const std::vector<EnemyEntity*> targets = CollectOnScreenEnemies();
    const bool mainEnemyHit = std::find(targets.begin(), targets.end(), enemy_) != targets.end();
    if (mainEnemyHit) {
        RecordBossMeleeHit(WeaponManager::GetInstance()->GetCurrent().type);
    }
    for (EnemyEntity* target : targets) {
        target->TakeDamage(CombatTune().finisherSlashDamage);
        target->Launch(CombatTune().launchSpeed);
    }

    // ステージの主の敵に当たった時だけ、本体を切断破片に差し替える（演出が飛散に移るまで本体は非表示）
    if (mainEnemyHit) {
        // ラスボスは隠している騎士ではなく、見えている黒い分身のモデルで切る
        FinalBossBattle::SliceSource shadow;
        if (finalBoss_->GetSliceSource(shadow)) {
            enemySlice_.Start(shadow.model, shadow.position, shadow.scale, rng_());
        } else {
            enemy_->StartSlice(enemySlice_, rng_());
        }
        enemy_->SetVisible(false);
    }

    // 解放の瞬間 刃の一斉放出と空間歪みの最大化
    finisherEffects::EmitReleaseBlades(bladeFlash_, spaceWarp_, epos);

    // 溜めた斬撃線を一斉に白く光らせてから消して太く短い閃光の斬撃線を重ねる
    finisherEffects::SpawnReleaseSlashes(rng_, epos, camera_->GetTranslate(), &finisherSlashes_);

    // 白閃光とともに、刻んだ斬撃線ごと凍った画面をその線に沿って割り落として素の世界を見せる
    ScreenFlash::GetInstance()->Request(visuals.releaseFlashColor, visuals.releaseFlashSeconds);
    finisherEffects::StartSlashShatterAt(finisherShatter_, *camera_, epos, finisherSlashes_);
    gameSounds::Play(SoundCue::kGlassShatter);

    sceneShared::EmitFinisherRelease(pm_, "hit_ring", "hit_spark", epos);
}

/** @brief 斬撃を一定間隔で重ね、最終段で敵の破片と画面効果を解放する */
void GamePlayScene::UpdateFinisherSlash(float dt) {
    if (!finisherActive_) {
        return;
    }
    // 演出の中心は発動した時の位置で止めるので、斬っている間は前のコンボやほかの敵とぶつかった横の勢いを消して敵をその場で打ち上げ続ける
    for (EnemyEntity* target : CollectOnScreenEnemies()) {
        target->SetKnockVelX(0.0f);
    }

    finisherBeatTimer_ -= dt;
    if (finisherBeatTimer_ > 0.0f) {
        return;
    }

    FollowFinisherFocusEnemy();
    const Vector3 epos = finisherFocus_;

    if (finisherLineIdx_ < CombatTune().finisherSlashLines) {
        StrikeFinisherBeat(epos);
        return;
    }

    ReleaseFinisherSlash(epos);
}

/** @brief フィニッシャーのどれかの段階の最中か（溜め・斬撃線・解放の画面の割れ・敵の破片）、とどめやクリアはこれが終わってから始める */
bool GamePlayScene::IsFinisherBusy() const {
    return finisherActive_ || enemySlice_.IsActive() || finisherShatter_.IsActive() || player_->IsFinisherCharging();
}

/** @brief ステージのクリア条件を満たしたかを調べる */
void GamePlayScene::CheckClearCondition() {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    const GameRulesData& rules = GameRules::GetInstance()->Get();

    // 最終敵の撃破後にgame_rules.jsonで指定した武器を奪い、スロットを完成させる
    if (enemy_ && !weaponStealTriggered_ && enemy_->IsDefeated()
        && !IsFinisherBusy()) {
        // 打ち飛ばされて武器を落としていれば、本体ではなく落ちた武器の場所で奪う
        const Vector3 epos = enemy_->GetWeaponPickupPosition();
        const Vector3& ppos = player_->GetPosition();
        const float dx = ppos.x - epos.x;
        const float dy = ppos.y - epos.y;
        // 主軸を選び終えた直後は、奪うボタンが押されたものとして続ける
        const bool stealPressed = input_->TriggerAction(GameAction::kSteal) || std::exchange(queuedSteal_, false);
        if (!mainWeaponAbsorbing_ && dx * dx + dy * dy <= CombatTune().weaponAbsorbRange * CombatTune().weaponAbsorbRange
            && IsSelectedStealTarget(enemy_) && stealPressed) {
            // 合体の主軸を選ぶ必要があれば、とどめの演出より先に選ばせる
            if (OpenPreExecutionChoice()) {
                return;
            }
            // 膝をついたボスには、歩み寄って武器を抜き取り、その武器でとどめを刺す
            if (TryStartBossExecution()) {
                return;
            }
            mainWeaponAbsorbing_ = true;
            mainWeaponAbsorbTimer_ = CombatTune().weaponAbsorbDuration;
            player_->PlayStealStab();
            Vector3 toPlayer = { ppos.x - epos.x, ppos.y + visuals.absorbTargetHeight - epos.y, 0.0f };
            float len = std::sqrt(toPlayer.x * toPlayer.x + toPlayer.y * toPlayer.y);
            if (len > kMinAbsorbDirectionLength) {
                toPlayer.x /= len;
                toPlayer.y /= len;
            }
            for (int i = 0; i < visuals.absorbOrbCount; ++i) {
                float speed = visuals.absorbOrbSpeedBase + static_cast<float>(i) * visuals.absorbOrbSpeedStep;
                pm_->EmitGravity("weapon_orb",
                    { epos.x, epos.y + visuals.absorbTargetHeight, 0.0f },
                    { toPlayer.x * speed, toPlayer.y * speed, 0.0f },
                    visuals.absorbGlowColor, visuals.absorbOrbLifetime, visuals.absorbOrbSize);
            }
        }
        if (mainWeaponAbsorbing_) {
            mainWeaponAbsorbTimer_ -= gameConstants::kFrameDeltaTime;
            const Vector3 absorbTarget = { ppos.x, ppos.y + visuals.absorbTargetHeight, ppos.z };
            if (enemy_->HasDroppedWeapon()) {
                enemy_->PullDroppedWeaponToward(absorbTarget, visuals.absorbPullRate);
            } else {
                enemy_->BeginCorpsePull();
                enemy_->MoveTowardXY(absorbTarget, visuals.absorbPullRate);
                enemy_->RefreshVisualTransforms();
            }
            if (mainWeaponAbsorbTimer_ <= 0.0f) {
                CompleteBossWeaponSteal();
            }
        }
    }

    // ローグライト: 敵撃破でクリア（大技・切断演出は見せ切ってから遷移する）
    if (enemy_ && rules.requireBossWeaponSteal && !clearTriggered_ && enemy_->IsDefeated() && weaponStealTriggered_
        && !IsFinisherBusy()
        /** @brief RunDataの唯一のインスタンスを取得する */
        && RunData::GetInstance()->IsRunActive()) {
        requestClear_ = true;
    }

    // ノードグラフ（RequestStageClear/SetFlag）やステージのトリガーがクリアフラグを立てた場合もクリアへ進む
    if (!clearTriggered_ && !rules.clearFlag.empty() && GameFlags::GetInstance()->GetFlag(rules.clearFlag)
        && !IsFinisherBusy()) {
        GameFlags::GetInstance()->SetFlag(rules.clearFlag, false); // 次のステージへ持ち越さない
        requestClear_ = true;
    }

    if (requestClear_) {
        requestClear_ = false;
        clearTriggered_ = true;
        StartClearFinish();
    }
}

// ══════════════════════════════════════════════════════
// レンダリング
// ══════════════════════════════════════════════════════

/** @brief 有効なポストエフェクトに応じて、いまの描画先RTVのハンドルを返す */
D3D12_CPU_DESCRIPTOR_HANDLE GamePlayScene::GetActiveRTVHandle() const {
    return sceneShared::GetActiveRTVHandle(dxCommon_, { imageFilter_, grayscaleEffect_, hsvFilter_ });
}

/** @brief いまの描画先がバックバッファか（ポストエフェクトを使わずに直接画面へ描いているか） */
bool GamePlayScene::IsDrawingToBackBuffer() const {
    return GetActiveRTVHandle().ptr == dxCommon_->GetCurrentBackBufferHandle().ptr;
}

/** @brief シーンの描画先・深度バッファ・ビューポート・シザーを設定し直す */
void GamePlayScene::SetupMainRenderTarget() {
    sceneShared::SetupMainRenderTarget(dxCommon_, { imageFilter_, grayscaleEffect_, hsvFilter_ });
}

/** @brief モデル用のパイプラインとライトの設定を戻す */
void GamePlayScene::SetupModelRenderState() {
    modelCommon_->CommonDrawSettings();
    objectCommon_->SetDefaultLight(dxCommon_->GetCommandList());
    shadowManager_->SetShadowMap(dxCommon_->GetCommandList(), srvManager_);
}

/** @brief 影用の深度を描く */
void GamePlayScene::DrawShadowPass() {
    // ステージの配置物（地形・足場・仕掛け・背景）を影を落とす物として描く（骨のあるモデルは影用の描き方が無いので入れない）
    shadowManager_->RunShadowPass(dxCommon_->GetCommandList(), modelCommon_.get(), [this] {
        GetStageEditor().DrawObjectShadows();
    });
}

/** @brief 3Dワールドと画面UIを描画する */
void GamePlayScene::Draw() {
    if (DrawClearOverlayIfNeeded()) {
        return;
    }

    DrawWorldAndActors();
    const ScopedGpuSection gpuSection("文字と UI");
    DrawOverlaysAndUI();
}

/** @brief Draw()の下請け 画面が割れ始めた後は、ゲーム画面の代わりに結果画面を描いて割れた破片を重ねる、描画してDraw()を打ち切るべきならtrueを返す */
bool GamePlayScene::DrawClearOverlayIfNeeded() {
    // 決め（斬線・爆発）の間と、割る前の画面を撮るフレームは、ふだんどおりゲーム画面を描く
    if (!clearTriggered_ || !clearFinish_->IsActive() || clearFinish_->ShowsGameFrame()) {
        return false;
    }
    DrawClearResultScreen(!IsSandboxClear());
    sceneShared::BindCaptureTarget(glassShatter_, { imageFilter_, grayscaleEffect_, hsvFilter_ });
    glassShatter_.Apply();
    return true;
}

/** @brief クリアの結果画面（ランクの色の背景にCLEAR!、withRunResultならランク・スコアも）を描く */
void GamePlayScene::DrawClearResultScreen(bool withRunResult) {
    // 配置物を描いた上に画面全体を結果画面の背景で覆う
    GetStageEditor().DrawObjects();
    spriteCommon_->CommonDrawSettings();
    resultBackdrop_->Draw();

    // 本編HUDと同じレイアウト（Resources/Config/UI/gameplay.json）のresultグループで調整する
    fontRenderer_.Reset();
    UILayout& layout = UILayout::Get("gameplay");
    // 日本語の結果表示を共通の配置設定で描画予約する
    auto drawResultText = [&](const std::wstring& text, const char* key, const Vector2& position, float scale, const Vector4& color) {
        const std::string group = std::string("result.") + key;
        const Vector2 p = layout.Pos(group + "_pos", position);
        fontRenderer_.DrawStringW(text, p.x, p.y, layout.Float(group + "_scale", scale), layout.Color(group + "_color", color));
    };
    // ランクの大きな透かしは、結果の文字より奥に見えるよう先に積む
    if (withRunResult) {
        resultBackdrop_->QueueWatermark(fontRenderer_, RunData::CalcRank(peakStyle_));
    }
    drawResultText(L"クリア!", "title", kClearTitlePosition, kClearTitleScale, kClearTitleColor);
    if (withRunResult) {
        drawResultText(L"評価", "style_label", kStyleLabelPosition, kStyleLabelScale, kStyleLabelColor);
        const std::string rank = RunData::CalcRank(peakStyle_);
        drawResultText(std::wstring(rank.begin(), rank.end()), "rank", kRankPosition, kRankScale, kRankColor);
        drawResultText(L"+" + std::to_wstring(lastScore_) + L" 点", "score", kScorePosition, kScoreScale, kScoreColor);
        // エネルギーコアがあるステージでは集めた数を出して全部集めていればボーナスも出す
        if (lastPickupTotal_ > kNoPickups) {
            drawResultText(L"コア " + std::to_wstring(lastPickupCollected_) + L" / " + std::to_wstring(lastPickupTotal_), "pickup_count", kPickupCountPosition, kPickupBonusScale,
                lastPickupBonus_ > kNoPickupBonus ? kPickupBonusColor : kPickupCountColor);
        }
        if (lastPickupBonus_ > kNoPickupBonus) {
            drawResultText(L"全コア獲得ボーナス +" + std::to_wstring(lastPickupBonus_), "pickup_bonus", kPickupBonusPosition, kPickupBonusScale, kPickupBonusColor);
        }
    }
    fontRenderer_.Draw();
}

/** @brief Draw()の下請け3Dワールド（地形・残像・プレイヤー/敵・パーティクル・空間歪み）を描画する */
void GamePlayScene::DrawWorldAndActors() {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    renderTexture_->BeginRendering();
    renderTexture_->EndRendering();

    {
        const ScopedGpuSection gpuSection("影");
        DrawShadowPass();
    }
    SetupMainRenderTarget();

    spriteCommon_->CommonDrawSettings();
    renderTextureSprite_->Update();
    renderTextureSprite_->Draw();

    SetupModelRenderState();
    skydome_->Draw();

    SetupModelRenderState();

    // HUDより前にエディタ管理の配置物（収集物・壊せる物を含む）を描画してBaseScene側の二重描画を抑止する
    {
        const ScopedGpuSection gpuSection("配置物と敵");
        GetStageEditor().DrawObjects();
    }
    // 味方のボスは配置物の敵と同じ描画の設定で描く
    DrawAlly();

    // 攻撃で吹き飛ばした爆弾
    SetupModelRenderState();
    kickedBombs_->Draw();
    thrownWeapons_->Draw();

    {
        const ScopedGpuSection gpuSection("プレイヤー");
        player_->Draw();
    }
    // 覚醒中の残像は半透明なので、本体の後に重ねる（先に描くと重なった所の本体が隠れて透明に見える）
    if (!ghostTrail_.empty()) {
        SetupModelRenderState();
        ghostObject_->SetModel(player_->GetModel()); // 覚醒フォーム切り替えに残像の見た目を追従させる
        for (const auto& g : ghostTrail_) {
            float alpha = (1.0f - g.age / visuals.ghostLifetime) * visuals.ghostMaxAlpha;
            ghostObject_->SetPosition(g.pos);
            ghostObject_->SetScale({ g.scale, g.scale, g.scale });
            ghostObject_->SetRotation({ 0.0f, g.yaw, 0.0f });
            ghostObject_->SetColor({ visuals.ghostColor.x, visuals.ghostColor.y, visuals.ghostColor.z, alpha });
            ghostObject_->Update();
            ghostObject_->Draw();
        }
    }
    // ラスボス戦の闘技場・黒い分身・撃ち出す剣
    finalBoss_->Draw3D();
    // weaponEnemies_/enemy_の描画自体はStageEditor所有のためGetStageEditor().DrawObjects()
    // （このすぐ上で呼び済み）が担う、ここで二重に呼ぶとブロックが二重描画されてしまう
    enemySlice_.Draw();

    {
        const ScopedGpuSection gpuSection("パーティクル");
        pm_->Update(camera_.get());
        pm_->Draw(camera_.get());
    }

    bladeFlash_.Draw();
    comboFeel_->DrawTrail();

    // ブルーム・トーンマップ・空間のゆがみ・締めの放射ブラーを、post_process.jsonの順にUIより先に掛ける
    // （画面を写し取って掛けるので、バックバッファへ直接描いている時だけ、1つ掛けるごとに描画先を戻す）
    if (IsDrawingToBackBuffer()) {
        const ScopedGpuSection gpuSection("画面の効果");
        postProcess_.Execute([this] {
            SetupMainRenderTarget();
        });
    }
}


} // namespace engine::game
