/**
 * @file BattleTestSceneFinisher.cpp
 * @brief バトルテストのフィニッシャー演出と判定
 */
#include "BattleTestScene.h"
#include "FeelTier.h"
#include "EngineContext.h"
// 乱数の種を共通の窓口から取得する
#include "RandomSeed.h"
#include "GameSounds.h"
#include "SceneVisualTuning.h"
#include "HitEffectLibrary.h"
#include "CombatTuning.h"
#include "BattleTestTuning.h"
#include "AudioBridge.h"
#include "BattleTestSceneRenderer.h"
#include "Collision.h"
#include "DiagnosticsDraw.h"
#include "FinisherEffects.h"
#include "GameConstants.h"
#include "GrayscaleEffect.h"
#include "HsvFilter.h"
#include "ImGuiControlPanel.h"
#include "PipelineStateGuard.h"
#include "PlayerBridge.h"
#include "PostEffectRenderTarget.h"
#include "SceneManager.h"
#include "ScreenFlash.h"
#include "SlashMark.h"
#include "StageEditor.h"
#include "TimeManager.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
using namespace engine::graphics;

namespace engine::game {

namespace {
/** @brief 締めの斬撃は本編と同じ余白を含む画面内の相手に届く */
bool InFinisherView(const Vector3& pos, const Vector3& cameraPos) {
    constexpr float kFinisherScreenMargin = 1.0f;
    return std::abs(pos.x - cameraPos.x) <= gameConstants::kCameraHalfW + kFinisherScreenMargin
        && std::abs(pos.y - cameraPos.y) <= gameConstants::kCameraHalfH + kFinisherScreenMargin;
}
}

/** @brief フィニッシャースラッシュの発動演出をトリガーする */
void BattleTestScene::TriggerFinisherSlash() {
    // ── フィニッシャースラッシュ 発動の合図（斬撃線の表示はUpdateFinisherSlashに委譲）──
    if (!player_->JustFinisherSlash()) {
        return;
    }

    auto* tm = engine::Services().time;
    const Vector3& pp = player_->GetPosition();

    finisherActive_ = true;
    finisherLineIdx_ = 0;
    finisherSlashes_.clear();
    finisherBeatTimer_ = CombatTune().finisherChargeDelay;
    tm->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopJuggle));
    ScreenFlash::GetInstance()->Request(SceneVisualTuning::BattleFinisher().chargeFlashColor, SceneVisualTuning::BattleFinisher().chargeFlashSeconds);
    SpawnHitEffect({ pp.x, pp.y + SceneVisualTuning::BattleFinisher().effectHeight, 0.0f });
    sceneShared::EmitFinisherCharge(pm_, "bt_hit_ring", "bt_hit_spark",
        { pp.x, pp.y + SceneVisualTuning::BattleFinisher().effectHeight, 0.0f });
    spaceWarp_.AddImpulse(BattleTestTune().chargeWarpImpulse);
}

/** @brief フィニッシャースラッシュ演出（斬撃線を1本ずつ表示→本命ヒット）を更新する本命ヒットの瞬間ならtrueを返す */
bool BattleTestScene::UpdateFinisherSlash() {
    if (!finisherActive_) {
        return false;
    }

    finisherBeatTimer_ -= gameConstants::kFrameDeltaTime;
    if (finisherBeatTimer_ > 0.0f) {
        return false;
    }

    if (finisherLineIdx_ < CombatTune().finisherSlashLines) {
        UpdateFinisherSlashLine();
        return true;
    }

    // 解放 溜めた斬撃が一斉に炸裂して画面内の練習相手に命中
    finisherActive_ = false;
    ApplyFinisherReleaseHits();
    PlayFinisherReleaseEffects();
    StartFinisherShatterImpact();
    return true;
}

/** @brief UpdateFinisherSlash()の下請け 斬撃線を1本表示して画面内の練習相手に拘束ヒットを与える */
void BattleTestScene::UpdateFinisherSlashLine() {
    auto* tm = engine::Services().time;
    // 持っている武器ごとの刻み方で、画面を高速で斬り刻む
    static std::mt19937 sRng { engine::RandomSeed::Next() };
    const auto* wm = WeaponManager::GetInstance();
    const finisherEffects::BeatSlash slash = finisherEffects::SpawnBeatSlash(sRng, {
        .cameraPos = camera_->GetTranslate(),
        .focus = player_->GetPosition(),
        .lineIndex = finisherLineIdx_,
        .weapon = wm->GetCurrent().type,
        .weaponColor = ColorFromArray(wm->GetCurrent().effectColor),
    });
    finisherSlashes_.push_back(slash);
    const Vector3 slashCenter = { slash.center.x, slash.center.y, 0.0f };
    sceneShared::EmitFinisherSlashLine(pm_, "bt_sword_slash", "bt_hit_spark", slashCenter, slash.angle, slash.length);
    gameSounds::Play(SoundCue::kFinisherBeat);

    // 空間にガラス質の刃を明滅させ歪みを脈動させる
    finisherEffects::EmitBeatBlades(bladeFlash_, slashCenter);
    spaceWarp_.AddImpulse(BattleTestTune().beatWarpImpulse);

    tm->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopFinisherBeat));

    // 斬撃線が出るたびに実際にヒットさせ、マネキンを浮かせ続ける
    ApplyFinisherHits(BattleTestTune().beatHitFlash, BattleTestTune().beatKnockX, BattleTestTune().beatKnockY);

    styleMeter_.RegisterHit("finisher_line", BattleTestTune().beatStyleScore);

    finisherLineIdx_++;
    finisherBeatTimer_ = CombatTune().FinisherBeatDelayAfter(finisherLineIdx_);
}

/** @brief UpdateFinisherSlash()の下請け 解放の瞬間に画面内の練習相手へヒットを適用する */
void BattleTestScene::ApplyFinisherReleaseHits() {
    ApplyFinisherHits(BattleTestTune().releaseHitFlash, BattleTestTune().releaseKnockX, BattleTestTune().releaseKnockY);
}

/** @brief ダミーを回復可能な状態に保ちながら、段階ごとの強さでヒットと吹き飛びを加える */
void BattleTestScene::ApplyFinisherHits(float hitFlash, float knockX, float knockY) {
    const Vector3& pp = player_->GetPosition();
    for (auto& d : dummies_) {
        if (d.hp <= 0.0f || !InFinisherView(d.pos, camera_->GetTranslate())) {
            continue;
        }
        d.hp = d.maxHp;
        d.hitFlash = hitFlash;
        d.hpDisplay = 0.0f;
        d.returnTimer = BattleTestTune().dummyReturnDelay;
        d.knockVelX += ((d.pos.x >= pp.x) ? 1.0f : -1.0f) * knockX;
        d.knockVelY += knockY;
        SpawnHitEffect({ d.pos.x, d.pos.y + SceneVisualTuning::BattleFinisher().effectHeight, 0.0f });
    }
    for (auto* knight : GetStageEditor().GetKnights()) {
        if (knight->IsAlive() && InFinisherView(knight->GetPosition(), camera_->GetTranslate())) {
            constexpr int kKnightHitDamage = 1;
            knight->TakeDamage(kKnightHitDamage, player_->GetLastDirX(), knockY);
        }
    }
}

/** @brief UpdateFinisherSlash()の下請け 解放演出（斬撃線・画面フラッシュ・刃の放出・ダミー切断）を再生する */
void BattleTestScene::PlayFinisherReleaseEffects() {
    auto* tm = engine::Services().time;
    const Vector3& pp = player_->GetPosition();

    // 溜めた斬撃線を一斉に白く光らせてから消して太く短い閃光の斬撃線を重ねる
    static std::mt19937 sRngRelease { engine::RandomSeed::Next() };
    finisherEffects::SpawnReleaseSlashes(sRngRelease, pp, camera_->GetTranslate(), &finisherSlashes_);
    gameSounds::Play(SoundCue::kFinisherRelease);

    tm->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopFinisherSlash));
    ScreenFlash::GetInstance()->Request(SceneVisualTuning::BattleFinisher().releaseFlashColor, HitEffectLibrary::GetInstance()->SceneParticles().shakeFinisherSlashDur);
    sceneShared::EmitFinisherRelease(pm_, "bt_hit_ring", "bt_hit_spark",
        { pp.x, pp.y + SceneVisualTuning::BattleFinisher().effectHeight, 0.0f });
    styleMeter_.RegisterHit("finisher_release", BattleTestTune().releaseStyleScore);

    // 解放の瞬間 刃の一斉放出と空間歪みの最大化、最も近いダミーを切断破片に差し替える
    finisherEffects::EmitReleaseBlades(bladeFlash_, spaceWarp_, { pp.x, pp.y + SceneVisualTuning::BattleFinisher().effectHeight, 0.0f });

    Dummy* nearest = nullptr;
    float minDist = FLT_MAX;
    for (auto& d : dummies_) {
        if (!InFinisherView(d.pos, camera_->GetTranslate())) {
            continue;
        }
        float dist = std::abs(d.pos.x - pp.x);
        if (dist < minDist) {
            minDist = dist;
            nearest = &d;
        }
    }
    if (nearest != nullptr) {
        static std::mt19937 sRngSlice { engine::RandomSeed::Next() };
        const Vector3 slicePos = { nearest->pos.x, nearest->pos.y + kDummyModelFootOffsetY, nearest->pos.z };
        dummySlice_.Start(modelDummy_, slicePos, { kDummyModelScale, kDummyModelScale, kDummyModelScale }, sRngSlice());
        nearest->sliced = true;
    }
}

/** @brief UpdateFinisherSlash()の下請け プレイヤー位置を画面UVへ投影し世界割れ演出を開始する */
void BattleTestScene::StartFinisherShatterImpact() {
    // 暗転+斬撃線ごと凍った画面を、刻んだ斬撃線に沿って割り落として素の世界を見せる
    finisherEffects::StartSlashShatterAt(finisherShatter_, *camera_, player_->GetPosition(), finisherSlashes_);
    gameSounds::Play(SoundCue::kGlassShatter);
}

} // namespace engine::game
