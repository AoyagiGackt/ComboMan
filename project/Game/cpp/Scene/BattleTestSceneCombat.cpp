/**
 * @file BattleTestSceneCombat.cpp
 * @brief BattleTestSceneの戦闘判定（近接/固有技/乱舞/フィニッシャー/ダミー/ロックオン/配置ナイト）を実装するファイル
 * @note BattleTestSceneの戦闘判定だけをBattleTestScene.cppから分けて置いている（クラスはBattleTestSceneのまま）
 */
#include "BattleTestScene.h"
#include "FeelTier.h"
#include "EngineContext.h"
#include "SceneVisualTuning.h"
#include "HitEffectLibrary.h"
#include "CombatTuning.h"
#include "BattleTestTuning.h"
#include "AudioBridge.h"
#include "BattleTestSceneRenderer.h"
#include "Collision.h"
#include "CombatRanges.h"
#include "HitboxOverlay.h"
#include "MeleeBladeSweep.h"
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
#include "ParticleFieldLibrary.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
using namespace engine::graphics;

// 固有技（スペースキー）のダミー用ヒット定義、ApplyMeleeHitToDummyが参照するのは
// id/damageMult/knockX/knockY/launcher/hitFeelのみなので、コンボ制御用フィールドは0で埋める
namespace engine::game {
static constexpr MeleeAttackDef kGreatswordSlamSkill = { "gs_slam", 1.6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.40f, 0.30f, true, FeelTier::kHeavy, 0.0f, false, { }, { }, { }, { } };
static constexpr MeleeAttackDef kAxeChargeSkill = { "axe_charge", 1.1f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.35f, 0.08f, false, FeelTier::kStrong, 0.0f, false, { }, { }, { }, { } };

constexpr int kKnightHitDamage = 1;

// ダミーの物理
static constexpr float kDummyWallEpsilon = 0.01f; ///< 壁に接したとみなす距離
static constexpr float kDummyYawOffset = -gameConstants::kHalfPi; ///< スライムのモデルの正面を右向きに合わせる補正（enemy_params.jsonのSlimeと同じ）
static constexpr float kDummyTurnRate = 0.2f; ///< 1フレームで目標の向きへ寄せる割合

/** @brief ダミー1体のAABBを返す（当たり判定用） */
AABB BattleTestScene::DummyBounds(const Dummy& d) {
    return combatRanges::EnemyHitBoxAt(d.pos);
}

/** @brief ダミーに命中した時の演出を出す位置（胴の高さ）を返す */
Vector3 BattleTestScene::DummyHitEffectPosition(const Dummy& d) {
    return { d.pos.x, d.pos.y + SceneVisualTuning::BattleCombat().hitEffectHeight, 0.0f };
}

/** @brief 覚醒/アックス怒り状態を反映した現在の攻撃力倍率を返す */
float BattleTestScene::ComputeAttackMult() const {
    return (player_->IsAwakened() ? BattleTestTune().awakenedAttackMult : 1.0f) * player_->GetAxeRageMult();
}

/** @brief 命中判定の材料を今の状態からまとめて取る */
BattleTestScene::AttackFrame BattleTestScene::CaptureAttackFrame() const {
    return { weaponManager_->GetCurrent(), player_->GetPosition(), ComputeAttackMult() };
}

// ══════════════════════════════════════════════════════
// 戦闘判定
// ══════════════════════════════════════════════════════

/** @brief 格闘コンボのヒット判定を処理して命中があればtrueを返す */
bool BattleTestScene::UpdateMeleeComboHit() {
    // 格闘コンボ（Lキー）
    // ヒットはボタン押下の瞬間ではなく、モーション中のhitTimeで発生する（MeleeComboController管理）
    meleeHitRange_.reset();
    if (!weaponManager_->HasEquippedWeapon() || !player_->JustComboHit()) {
        return false;
    }

    const AttackFrame attack = CaptureAttackFrame();

    bool hitConfirmed = false;
    const MeleeAttackDef* atk = player_->GetActiveMeleeAttack();
    const AABB reach = combatRanges::MeleeRange(*player_, attack.playerPos, *weaponManager_);
    meleeHitRange_ = combatRanges::NarrowMeleeRangeToBlade(*player_, *bladeSweep_, reach);
    hitboxOverlay_->RememberMelee(reach, *bladeSweep_, meleeHitRange_);
    for (auto& d : dummies_) {
        const bool hit = d.hp > 0.0f && meleeHitRange_ && Collision::CheckCollision(*meleeHitRange_, DummyBounds(d));
        if (hit && atk != nullptr) {
            hitConfirmed = true;
            ApplyMeleeHitToDummy(d, atk, attack.attackMult);
        }
    }
    if (hitConfirmed) {
        player_->ChargeAwakenGauge(BattleTestTune().meleeAwakenGain);
    }
    return hitConfirmed;
}

/** @brief 武器固有技（Spaceキー）のヒット判定を処理して命中があればtrueを返す */
bool BattleTestScene::UpdateWeaponSkillHits() {
    skillHitRange_.reset();
    if (!player_->JustWeaponSkillHit()) {
        return false;
    }
    const bool slam = player_->JustGreatswordSlam();
    const float radius = combatRanges::SkillRadiusFor(*player_, slam ? CombatTune().skillSlamRadius : CombatTune().skillDefaultRadius, slam);
    skillHitRange_ = combatRanges::SkillRangeAround(player_->GetPosition(), radius);
    hitboxOverlay_->RememberAttack(HitboxOverlay::Attack::kSkill, *skillHitRange_);
    MeleeAttackDef reaction = slam ? kGreatswordSlamSkill : kAxeChargeSkill;
    if (player_->JustScytheSpin()) {
        reaction.id = "scythe_spin";
    } else if (player_->JustSpinShot()) {
        reaction.id = "spin_shot";
    }
    bool hitConfirmed = false;
    for (auto& dummy : dummies_) {
        if (dummy.hp > 0.0f && Collision::CheckCollision(*skillHitRange_, DummyBounds(dummy))) {
            hitConfirmed = true;
            ApplyMeleeHitToDummy(dummy, &reaction, ComputeAttackMult());
        }
    }
    if (slam) {
        engine::Services().time->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopLaunch));
        ScreenFlash::GetInstance()->Request(SceneVisualTuning::BattleCombat().slamFlashColor, SceneVisualTuning::BattleCombat().slamFlashDuration);
    }
    return hitConfirmed;
}

/** @brief 投げ回転の開始と持続中に本編と同じ渦の位置を示す */
void BattleTestScene::UpdateGreatswordSpin() {
    // 投げた瞬間（まだ飛行中でIsGreatswordSpinning()はfalse）に発射エフェクトを出す
    if (player_->JustGreatswordThrown()) {
        const WeaponData& weapon = weaponManager_->GetCurrent();
        const Vector4 effectColor = ColorFromArray(weapon.effectColor);
        const Vector3& pp = player_->GetPosition();
        const Vector3 launchPos = { pp.x, pp.y + SceneVisualTuning::BattleCombat().throwEffectHeight, 0.0f };
        pm_->EmitRing("bt_hit_ring", launchPos, SceneVisualTuning::BattleCombat().throwRingSpeed, effectColor, SceneVisualTuning::BattleCombat().throwRingCount, SceneVisualTuning::BattleCombat().throwRingLifetime, SceneVisualTuning::BattleCombat().throwRingSize);
        for (int i = 0; i < SceneVisualTuning::BattleCombat().throwSparkCount; ++i) {
            const float speed = SceneVisualTuning::BattleCombat().throwSparkSpeedBase + i * SceneVisualTuning::BattleCombat().throwSparkSpeedStep;
            pm_->EmitGravity("bt_hit_spark", launchPos,
                { player_->GetLastDirX() * speed, SceneVisualTuning::BattleCombat().throwSparkRiseBase + (i % SceneVisualTuning::BattleCombat().throwSparkRiseSteps) * SceneVisualTuning::BattleCombat().throwSparkRiseStep, 0.0f },
                effectColor, SceneVisualTuning::BattleCombat().throwSparkLifetime, SceneVisualTuning::BattleCombat().throwSparkSize);
        }
    }

    // 本編の渦は粒子演出なので、横距離だけで別のヒットを足さない
    if (player_->IsGreatswordSpinning()) {
        ParticleFieldLibrary::Emit(pm_, "greatsword_vortex", player_->GetGreatswordThrowPos());
    }
}

/** @brief 覚醒乱舞のヒット判定を処理して命中があればtrueを返す */
bool BattleTestScene::UpdateRampageHit() {
    // ── 覚醒乱舞ヒット ───────────────────────────────────────────────
    if (!player_->JustRampageHit()) {
        return false;
    }

    auto* tm = engine::Services().time;
    const AttackFrame attack = CaptureAttackFrame();

    bool hitConfirmed = false;
    const bool isFinisher = player_->JustRampageFinish();
    const AABB rushRange = combatRanges::RushRange(attack.playerPos);
    hitboxOverlay_->RememberAttack(HitboxOverlay::Attack::kRush, rushRange);
    for (auto& d : dummies_) {
        if (rampageTarget_ == &d && Collision::CheckCollision(rushRange, DummyBounds(d))) {
            hitConfirmed = true;
            d.hp = d.maxHp;
            d.hitFlash = isFinisher ? BattleTestTune().rampageFinisherHitFlash : BattleTestTune().rampageHitFlash;
            d.hpDisplay = 0.0f;
            d.returnTimer = BattleTestTune().dummyReturnDelay;
            float kb = (isFinisher ? BattleTestTune().rampageRushKnockXFinisher : BattleTestTune().rampageRushKnockXNormal) * attack.weapon.knockbackMult;
            d.knockVelX += player_->GetLastDirX() * kb * attack.attackMult;
            d.knockVelY += (isFinisher ? BattleTestTune().rampageRushKnockYFinisher : BattleTestTune().rampageRushKnockYNormal) * attack.attackMult * attack.weapon.knockbackMult;
            SpawnHitEffect(DummyHitEffectPosition(d));
            tm->RequestHitStop(isFinisher ? feelTier::HitStopFrames(BattleTestTune().rampageRushFeelFinisher) : feelTier::HitStopFrames(BattleTestTune().rampageRushFeelNormal));
            styleMeter_.RegisterHit("rampage", isFinisher ? BattleTestTune().rampageRushStyleFinisher : BattleTestTune().rampageRushStyleNormal);
        }
    }
    return hitConfirmed;
}

// ══════════════════════════════════════════════════════
// フィニッシャー演出
// ══════════════════════════════════════════════════════

/** @brief スピン連射の弾を発射する（処理はシーン共通の関数に任せる） */
void BattleTestScene::UpdateSpinShotFire() {
    sceneShared::UpdateSpinShotFire(player_.get(), bulletPool_);
}

/** @brief 格闘/乱舞/弾丸の当たり判定を処理する命中があればtrueを返す */
bool BattleTestScene::UpdateCombat() {
    bool hitConfirmed = false;
    hitConfirmed |= UpdateMeleeComboHit();
    hitConfirmed |= UpdateWeaponSkillHits();
    UpdateGreatswordSpin();
    hitConfirmed |= UpdateRampageHit();
    TriggerFinisherSlash();
    UpdateSpinShotFire();
    // スピン連射の当たりは固有技の発生時に調べるため、飛ぶ弾は演出だけにする
    bulletPool_.Update();
    return hitConfirmed;
}

/** @brief ダミー1体への近接ヒット処理（ノックバック・打ち上げ・演出・スタイル加点） */
void BattleTestScene::ApplyMeleeHitToDummy(Dummy& d, const MeleeAttackDef* atk, float atkMult) {
    auto* tm = engine::Services().time;
    const WeaponData& weapon = weaponManager_->GetCurrent();

    d.hp = d.maxHp;
    d.hitFlash = atk->launcher ? BattleTestTune().launcherHitFlash : BattleTestTune().meleeHitFlash;
    d.hpDisplay = 0.0f;
    d.returnTimer = BattleTestTune().dummyReturnDelay;

    // 覚醒中の多段ヒットの2発目以降は、押し出しと止めを小さくして刻みの速さを見せる
    const bool extraHit = player_->JustComboExtraHit();

    // ノックバックは段の定義 × 武器の重さ × 覚醒倍率
    const float kb = weapon.knockbackMult * atkMult * (extraHit ? MeleeExtraHitKnockScale(player_->JustComboFlurryHit(), CombatTune().awakenExtraHitKnockScale) : 1.0f);
    d.knockVelX += player_->GetLastDirX() * atk->knockX * kb;
    d.knockVelY += atk->knockY * kb;

    const Vector3 hitPosition = DummyHitEffectPosition(d);
    SpawnHitEffect(hitPosition);

    // 本編と同じ属性プリセットを使い、テストシーンで色と密度を調整できるようにする
    const Vector4 effectColor = ColorFromArray(weapon.effectColor);
    for (int i = 0; i < weapon.effectBurstCount; ++i) {
        const float side = static_cast<float>((i % SceneVisualTuning::BattleCombat().burstColumns) - SceneVisualTuning::BattleCombat().burstCenterColumn) * SceneVisualTuning::BattleCombat().burstSpreadZ;
        pm_->EmitGravity("bt_hit_spark", hitPosition,
            { player_->GetLastDirX() * (SceneVisualTuning::BattleCombat().burstSpeedBase + i * SceneVisualTuning::BattleCombat().burstSpeedStep), SceneVisualTuning::BattleCombat().burstRiseBase + (i % SceneVisualTuning::BattleCombat().burstRiseSteps) * SceneVisualTuning::BattleCombat().burstRiseStep, side },
            effectColor, SceneVisualTuning::BattleCombat().burstLifetime, SceneVisualTuning::BattleCombat().burstSize);
    }
    if (weapon.effectRingRadius > 0.0f) {
        pm_->EmitRing("bt_hit_ring", hitPosition, weapon.effectRingRadius,
            effectColor, SceneVisualTuning::BattleCombat().effectRingBaseCount + weapon.effectBurstCount, SceneVisualTuning::BattleCombat().effectRingLifetime, SceneVisualTuning::BattleCombat().effectRingSize);
    }
    comboFeel_.OnMeleeHit(atk, !extraHit && IsMeleeFinisher(weapon.type, atk, weaponManager_->IsCurrentFused(), weaponManager_->IsBossSlotSelected()), hitPosition, effectColor,
        player_->GetLastDirX(), camera_.get());

    if (extraHit) {
        tm->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopAwakenExtra));
    } else if (atk->launcher) {
        // 打ち上げ: 長めのヒットストップ + 画面フラッシュで浮かせた手応えを出す
        tm->RequestHitStop(feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopLaunch));
        ScreenFlash::GetInstance()->Request(SceneVisualTuning::BattleCombat().launcherFlashColor, SceneVisualTuning::BattleCombat().launcherFlashDuration);
    } else {
        tm->RequestHitStop(feelTier::HitStopFrames(atk->hitFeel));
    }

    // スタイル加点はおおよそ与ダメージに比例（同じ技の連発はStyleMeter側で減衰する）
    styleMeter_.RegisterHit(atk->id, weapon.damage * atk->damageMult * BattleTestTune().meleeStyleScoreScale * atkMult);
}

// ══════════════════════════════════════════════════════
// 敵とターゲットの更新
// ══════════════════════════════════════════════════════

/** @brief ダミー敵のノックバック物理とHPバー表示を更新する */
void BattleTestScene::UpdateDummies() {
    // コンボ練習中は横に飛ぶ距離だけを縮め、重い武器の吹き飛ばしでも次の段が届くようにする（打ち上げの高さは変えない）
    const float knockScaleX = comboTrial_.IsActive() ? BattleTestTune().comboTrialKnockScaleX : 1.0f;
    for (auto& d : dummies_) {
        // ノックバック物理
        d.knockVelY -= BattleTestTune().dummyGravity;
        d.pos.x += d.knockVelX * knockScaleX;
        d.pos.y += d.knockVelY;

        if (d.pos.y <= BattleTestTune().dummyGroundY) {
            d.pos.y = BattleTestTune().dummyGroundY;
            d.knockVelY = 0.0f;
        }
        // 訓練場の左右の端で止め、壁に当たったら横の勢いを消す
        d.pos.x = std::clamp(d.pos.x, BattleTestTune().dummyMinX, BattleTestTune().dummyMaxX);
        if (d.pos.x <= BattleTestTune().dummyMinX + kDummyWallEpsilon || d.pos.x >= BattleTestTune().dummyMaxX - kDummyWallEpsilon) {
            d.knockVelX = 0.0f;
        }
        d.knockVelX *= BattleTestTune().dummyKnockDragX;
        d.knockVelY *= BattleTestTune().dummyKnockDragY;

        // HPバー表示値を回復（被弾後BattleTestTune().dummyHpRecoverTime秒で満タンに戻る）
        d.hpDisplay = (std::min)(d.hpDisplay + gameConstants::kFrameDeltaTime / BattleTestTune().dummyHpRecoverTime, 1.0f);

        // 帰還タイマー（被弾からBattleTestTune().dummyReturnDelay秒後に中央へ戻る）
        d.returnTimer -= gameConstants::kFrameDeltaTime;
        if (d.returnTimer <= 0.0f) {
            d.returnTimer = 0.0f;
            d.pos.x += (d.homePos.x - d.pos.x) * BattleTestTune().dummyReturnLerpRate;
            d.pos.y += (d.homePos.y - d.pos.y) * BattleTestTune().dummyReturnLerpRate;
        }

        // モデルは足元が原点なので、当たり判定の中心から下げて置く
        d.object->SetPosition({ d.pos.x, d.pos.y + kDummyModelFootOffsetY, d.pos.z });

        // いつもプレイヤーの方を向く（敵と同じく左右は ±90度、モデルの正面の補正を足す）
        const float facingYaw = player_->GetPosition().x >= d.pos.x ? gameConstants::kHalfPi : -gameConstants::kHalfPi;
        d.yaw += (facingYaw + kDummyYawOffset - d.yaw) * kDummyTurnRate;
        d.object->SetRotation({ 0.0f, d.yaw, 0.0f });

        // 被弾直後だけ色を変える
        d.hitFlash -= gameConstants::kFrameDeltaTime;
        if (d.hitFlash > 0) {
            d.object->SetColor(SceneVisualTuning::BattleCombat().dummyFlashColor);
        } else {
            d.object->SetColor(SceneVisualTuning::BattleCombat().dummyNormalColor);
        }
        d.object->Update();
    }

    UpdateHpBars();
}

/** @brief StageEditorで新規配置したナイト（GetStageEditor().GetKnights()）への攻撃判定 */
void BattleTestScene::UpdatePlacedKnights() {
    // AI/重力自体はBaseScene::Tick()がUpdate()の後にGetStageEditor().UpdateObjects()で回す
    // （1フレーム遅れで前フレームの位置に対して判定する形になるが60fpsなら誤差程度）
    // ここでは当たり判定・ダメージ処理だけを行う
    std::vector<KnightEnemy*> knights = GetStageEditor().GetKnights();
    if (knights.empty()) {
        return;
    }

    auto* tm = engine::Services().time;
    const WeaponData& weapon = weaponManager_->GetCurrent();
    const Vector3& pp = player_->GetPosition();
    std::vector<AABB> solids = GetStageEditor().GetSolidColliders();
    // 命中の火花はナイトの胴の高さに出す
    auto spawnKnightHitEffect = [this](const KnightEnemy& knight) {
        SpawnHitEffect({ knight.GetPosition().x, knight.GetPosition().y + SceneVisualTuning::BattleCombat().knightHitEffectHeight, 0.0f });
    };

    // 地形との当たりを解いてから、近接・乱舞のそれぞれが当たったかを見る
    for (KnightEnemy* knight : knights) {
        knight->ResolveBlockCollision(solids);
        if (!knight->IsAlive()) {
            continue;
        }

        const AABB enemyBounds = combatRanges::EnemyHitBoxAt(knight->GetPosition());
        if (player_->JustComboHit()) {
            const MeleeAttackDef* atk = player_->GetActiveMeleeAttack();
            if (atk != nullptr) {
                const float dirX = player_->GetLastDirX();
                if (meleeHitRange_ && Collision::CheckCollision(*meleeHitRange_, enemyBounds)) {
                    knight->TakeDamage(kKnightHitDamage, dirX, atk->knockY);
                    spawnKnightHitEffect(*knight);
                    const int hitStop = player_->JustComboExtraHit() ? feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopAwakenExtra)
                        : (atk->launcher ? feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopLaunch) : feelTier::HitStopFrames(atk->hitFeel));
                    tm->RequestHitStop(hitStop);
                    styleMeter_.RegisterHit(atk->id, weapon.damage * atk->damageMult * BattleTestTune().meleeStyleScoreScale);
                    player_->ChargeAwakenGauge(BattleTestTune().meleeAwakenGain);
                }
            }
        }
        if (skillHitRange_ && Collision::CheckCollision(*skillHitRange_, enemyBounds)) {
            knight->TakeDamage(kKnightHitDamage, player_->GetLastDirX(), CombatTune().skillKnockY);
            spawnKnightHitEffect(*knight);
        }
        if (player_->JustRampageHit() && rampageTarget_ == knight) {
            const AABB rushRange = combatRanges::RushRange(pp);
            if (Collision::CheckCollision(rushRange, enemyBounds)) {
                bool isFinisher = player_->JustRampageFinish();
                float knockY = (isFinisher ? BattleTestTune().rampageRushKnockYFinisher : BattleTestTune().rampageRushKnockYNormal) * weapon.knockbackMult;
                knight->TakeDamage(kKnightHitDamage, player_->GetLastDirX(), knockY);
                spawnKnightHitEffect(*knight);
                tm->RequestHitStop(isFinisher ? feelTier::HitStopFrames(BattleTestTune().rampageRushFeelFinisher) : feelTier::HitStopFrames(BattleTestTune().rampageRushFeelNormal));
                styleMeter_.RegisterHit("rampage", isFinisher ? BattleTestTune().rampageRushStyleFinisher : BattleTestTune().rampageRushStyleNormal);
            }
        }
    }
}

} // namespace engine::game
