/**
 * @file GamePlaySceneEnemyAttacks.cpp
 * @brief 敵・ギミックの更新とプレイヤーへの被弾処理
 */
#include "GamePlayScene.h"
#include "CombatRanges.h"
#include "KickedBombPool.h"
#include "WeaponFatigueTracker.h"
#include "ComboFeelDirector.h"
#include "FeelTier.h"
#include "CombatDepth.h"
#include "StageEditorPlaytest.h"
#include "GameActions.h"
#include "TestCoverage.h"

#include "EnemyEffectLibrary.h"
#include "CrashBreadcrumbs.h"
#include "AudioBridge.h"
#include "CombatTuning.h"
#include "GraphicsTuning.h"
#include "EnemyTuning.h"
#include "GameConstants.h"
#include "GameFlags.h"
#include "GameRules.h"
#include "GamePlaySceneInitializer.h"
#include "GrayscaleEffect.h"
#include "HitEffectLibrary.h"
#include "HsvFilter.h"
#include "ImGuiControlPanel.h"
#include "ImageFilter.h"
#include "MonsterTraitTuning.h"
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
#include "WeaponManager.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <random>
using namespace engine::graphics;

// スタイルゲージ・覚醒ゲージ・ヒット判定範囲の調整値はResources/Config/combat_tuning.json（CombatTuning）で持つ
namespace engine::game {

namespace {
constexpr float kStageHalfDepth = 0.5f; // 2.5Dステージの奥行き半分

// 壊せる設置物は赤く脈動させて、攻撃で壊せると分かりやすくする
/** @brief 壊せる設置物の点滅に使う描画設定 */
struct BreakablePulseStyle {
    float speed = GraphicsTuning::Float("breakable.pulseSpeed", 4.0f);
    float amplitude = GraphicsTuning::Float("breakable.pulseAmplitude", 0.25f, 0.0f, 0.5f);
    float wallSpeed = GraphicsTuning::Float("breakable.wallPulseSpeed", 3.0f);
    float wallStrength = GraphicsTuning::Float("breakable.wallPulseStrength", 0.85f, 0.0f, 1.0f);
    Vector3 wallHintColor = { GraphicsTuning::Float("breakable.wallHintR", 1.0f, 0.0f, 1.0f),
        GraphicsTuning::Float("breakable.wallHintG", 0.55f, 0.0f, 1.0f),
        GraphicsTuning::Float("breakable.wallHintB", 0.1f, 0.0f, 1.0f) };
};

/** @brief 描画設定を初回だけ読み込みフレーム間で共有する */
const BreakablePulseStyle& BreakablePulse() {
    static const BreakablePulseStyle kStyle;
    return kStyle;
}

// 敵の近接攻撃は体の少し上を薙ぐ（演出とジャスト回避の判定位置）
constexpr float kMinAimLength = 0.001f; // これ未満の距離では狙いの方向を正規化しない
constexpr float kHalf = 0.5f; // 箱の真ん中を求める

constexpr float kWarningPulseSeconds = 0.15f; // 爆弾を持って身構えている間に予告の輪を出す間隔
constexpr float kZeroRadius = 0.0f; // 爆風の半径がこれ以下の物は爆弾として扱わない
constexpr float kReadySeconds = 0.0f; // 残り秒数がこれ以下になったら次の輪を出す・投げる
constexpr int kNoPlayerDamage = 0; // 殴って落とさせた爆弾のプレイヤーへのダメージ

/** @brief 敵の接触と近接攻撃で同じ樽を対象にする */
bool IsBombInRange(const BreakableSettings& desc, const AABB& bounds, const AABB& range) {
    return !desc.isWall && desc.radius > kZeroRadius && Collision::CheckCollision(range, bounds);
}

}


/** @brief 道中の武器敵を更新し攻撃と武器奪取を処理する */
void GamePlayScene::UpdateWeaponEnemies() {
    // entry.enemyの物理/アニメーション更新自体はStageEditor所有のためGetStageEditor().UpdateObjects()
    // （BaseScene::Tick()がUpdate()の直後に呼ぶ）が担う、ここではヒット判定・武器奪取だけを行う
    // 一振りで何体に当たってもスタイルは一回分だけ入れる（群れに当てるだけで上がりすぎないように）
    bool meleeStyleAwarded = false;
    bool skillStyleAwarded = false;
    for (auto& entry : weaponEnemies_) {
        // 生きている敵には、このフレームの攻撃が当たったかを調べて反映する
        if (!entry.enemy->IsDefeated()) {
            WeaponEnemyHit hit = DetectWeaponEnemyHit(EnemyHitBoxAt(entry.enemy->GetPosition()));
            if (hit.hit) {
                ApplyWeaponEnemyHit(entry, hit);
                AwardWeaponEnemyStyle(hit, meleeStyleAwarded, skillStyleAwarded);
            }
        }
        // 倒れた後は、モンスターなら消えて覚醒ゲージに、武器持ちなら武器の奪取を待つ
        if (!entry.weaponAcquired && entry.enemy->IsDefeated() && !entry.hasWeapon) {
            UpdateMonsterVanish(entry);
            continue;
        }
        if (!entry.weaponAcquired && entry.enemy->IsDefeated()) {
            UpdateWeaponSteal(entry);
        }
    }
}

/** @brief 命中した武器敵にダメージ・吹き飛び・のけぞりを与え、演出を出す */
void GamePlayScene::ApplyWeaponEnemyHit(WeaponEnemyEntry& entry, WeaponEnemyHit& hit) {
    const auto* wm = WeaponManager::GetInstance();
    hit.attack = player_->GetActiveMeleeAttack();
    const int damage = ComputeWeaponEnemyDamage(hit);
    // 覚醒中の多段ヒットの2発目以降は、押し出し・止め・締め演出を軽くして刻みの速さを見せる
    hit.extraHit = hit.melee && player_->JustComboExtraHit();
    hit.comboFinisher = hit.melee && !hit.extraHit && IsMeleeFinisher(wm->GetCurrent().type, hit.attack, wm->IsCurrentFused(), wm->IsBossSlotSelected());
    // 固有技は締めと同じく大きく吹き飛ばす
    hit.blowAway = hit.comboFinisher || hit.skill;
    const bool skillSequence = hit.melee && player_->IsSkillSequenceActive();
    const int fatigueIndex = hit.melee && !skillSequence ? WeaponFatigueTracker::HeldMeleeIndex() : -1;
    hit.fatigueMult = weaponFatigue_->DamageMult(fatigueIndex);
    // 自動テストの網羅のまとめに数える
    if ((hit.melee || hit.skill) && wm->HasEquippedWeapon()) {
        testCoverage::Cover("weapon", WeaponTypeName(wm->GetCurrent().type));
    }
    entry.enemy->TakeDamageScaled(static_cast<float>(damage) * hit.fatigueMult);
    weaponFatigue_->RegisterHit(fatigueIndex, CombatTune().weaponFatiguePerHit);

    WeaponEffects().ApplyReaction(*entry.enemy, hit, skillSequence);
    EmitWeaponEnemyHitEffects(entry.enemy->GetPosition(), hit);
    ApplyWeaponEnemyElementStatus(*entry.enemy, hit);
    // 合体している武器なら相棒の属性も乗せ耐久を減らす
    if (hit.melee || hit.skill) {
        ApplyFusionHit(entry.enemy, hit.skill ? CombatTune().skillElementScale : 1.0f);
    }
}

/** @brief 道中の敵へのこのフレームの命中を、種類ごとに一度だけスタイルへ加える */
void GamePlayScene::AwardWeaponEnemyStyle(const WeaponEnemyHit& hit, bool& meleeAwarded, bool& skillAwarded) {
    // 近接: 段の加点（フィニッシュ! の表示は倒した時に出す）
    if (hit.melee && !meleeAwarded) {
        meleeAwarded = true;
        AwardMeleeStyle();
    }
    if (hit.skill && !skillAwarded) {
        skillAwarded = true;
        AwardSkillStyle();
    }
}

/** @brief 命中時のパーティクル・属性演出・ヒットストップを出す */
void GamePlayScene::EmitWeaponEnemyHitEffects(const Vector3& enemyPos, const WeaponEnemyHit& hit) {
    WeaponEffects().EmitWeaponEnemyHitEffects(enemyPos, hit);
    // 段ごとのhitStop（MeleeCombo.cppで武器・段別に調整済み）をヒットストップとカメラ揺れへ反映する
    // 固有技は段定義を持たないため、締め扱いの大きな停止と揺れにする
    if (hit.extraHit) {
        RequestMeleeHitStopAndShake(nullptr, false, feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopAwakenExtra));
    } else {
        RequestMeleeHitStopAndShake(hit.skill ? nullptr : hit.attack, hit.blowAway, feelTier::HitStopFrames(CombatTune().defaultFeel));
    }
}

/** @brief 武器を持たないモンスターが倒れたら、少し待って弾けて消して覚醒ゲージにする */
void GamePlayScene::UpdateMonsterVanish(WeaponEnemyEntry& entry) {
    // モンスターは奪う武器が無いので、倒れた姿を少し見せてから弾けて消え、覚醒ゲージになる
    if (entry.vanishTimer <= 0.0f) {
        entry.vanishTimer = CombatTune().monsterVanishDelay;
    }
    entry.vanishTimer -= gameConstants::kFrameDeltaTime;
    if (entry.vanishTimer > 0.0f) {
        return;
    }
    // 消える瞬間に輪と星を出し以後は奪取済みとして扱う
    const Vector3 vanishPos = entry.enemy->GetPosition();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Ring("monster_vanish", vanishPos);
    fx.Star("monster_vanish", vanishPos);
    entry.enemy->SetVisible(false);
    player_->ChargeAwakenGauge(CombatTune().monsterVanishGauge);
    entry.weaponAcquired = true;
}

/** @brief 倒れた武器持ち敵の武器を、奪取ボタンで吸い寄せて手に入れる */
void GamePlayScene::UpdateWeaponSteal(WeaponEnemyEntry& entry) {
    const Vector3& playerPos = player_->GetPosition();
    // 打ち飛ばされて武器を落としていれば、本体ではなく落ちた武器の場所で奪う
    const Vector3 enemyPos = entry.enemy->GetWeaponPickupPosition();
    const float dx = playerPos.x - enemyPos.x;
    const float dy = playerPos.y - enemyPos.y;
    const float absorbRange = CombatTune().absorbRange;
    // 吸収範囲の中で奪取ボタンを押したら、突き刺し動作と演出を出して吸い寄せ始める
    if (!entry.absorbing && dx * dx + dy * dy <= absorbRange * absorbRange && IsSelectedStealTarget(entry.enemy)
        && input_->TriggerAction(GameAction::kSteal)) {
        entry.absorbing = true;
        entry.absorbTimer = CombatTune().absorbDuration;
        player_->PlayStealStab();
        const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
        fx.Ring("absorb", enemyPos);
        fx.Flash("absorb");
    }
    if (!entry.absorbing) {
        return;
    }
    // 吸い寄せ中: 落ちた武器か敵本体をプレイヤーの少し上へ引き寄せる
    entry.absorbTimer -= gameConstants::kFrameDeltaTime;
    const float pullRate = CombatTune().absorbPullRate;
    const Vector3 absorbTarget = { playerPos.x, playerPos.y + CombatTune().absorbTargetHeight, playerPos.z };
    if (entry.enemy->HasDroppedWeapon()) {
        entry.enemy->PullDroppedWeaponToward(absorbTarget, pullRate);
    } else {
        entry.enemy->BeginCorpsePull();
        entry.enemy->MoveTowardXY(absorbTarget, pullRate);
        entry.enemy->RefreshVisualTransforms();
    }
    // 吸い寄せ終わったら武器を手に入れる（満杯なら今持っている武器と入れ替わる）
    if (entry.absorbTimer <= 0.0f) {
        // 自動テストの網羅のまとめに数える
        testCoverage::Cover("player_action", "steal");
        entry.weaponAcquired = true;
        entry.enemy->SetVisible(false);
        const WeaponManager::AcquireResult acquired = WeaponManager::GetInstance()->Acquire(entry.weaponType);
        // 枠が満杯なら今持っている武器に合体させ、そうでなければふだんどおり枠へ入れる
        if (!TryFuseAcquiredWeapon(acquired, entry.weaponType)) {
            ApplyWeaponAcquireResult(acquired);
            PlayWeaponAcquireEffect(entry.weaponType);
        }
    }
}

/** @brief 武器を奪った結果に応じた後処理（新しく増えたら通知、満杯なら持っている武器と交換、持っている武器なら覚醒ゲージへ） */
void GamePlayScene::ApplyWeaponAcquireResult(WeaponManager::AcquireResult result) {
    CrashBreadcrumbs::Add("game", "武器を入手（結果 " + std::to_string(static_cast<int>(result)) + "）");
    // AcquireResultごとの後処理（満杯の時は聞かずに今持っている武器と入れ替える）
    struct AcquireOutcome {
        WeaponManager::AcquireResult result;
        void (*apply)(GamePlayScene&);
    };
    static constexpr AcquireOutcome kOutcomes[] = {
        {
            WeaponManager::AcquireResult::kAdded, [](GamePlayScene& scene) {
                scene.hud_.Notify(HudEvent::kWeaponAcquired);
            }
        },
        {
            WeaponManager::AcquireResult::kNeedsReplacement, [](GamePlayScene& scene) {
                // 選んでいる枠が無い時だけ交換待ちが残り、交換画面で選ばせる
                WeaponManager* wm = WeaponManager::GetInstance();
                wm->ReplacePendingWeapon(wm->GetSelectedSlot());
                if (!wm->HasPendingWeapon()) {
                    scene.hud_.Notify(HudEvent::kWeaponAcquired);
                }
            }
        },
        { WeaponManager::AcquireResult::kDuplicate, [](GamePlayScene& scene) {
             scene.player_->ChargeAwakenGauge(CombatTune().duplicateWeaponAwakenBonus);
         } },
    };
    for (const AcquireOutcome& outcome : kOutcomes) {
        if (outcome.result == result) {
            outcome.apply(*this);
        }
    }
}

/** @brief 再命中で爆発までの猶予が延びないよう初回だけ点火する */
bool GamePlayScene::LightBombFuse(const BreakableRef& barrel, float dirX) {
    const void* identity = barrel.TargetIdentity();
    if (std::ranges::find(litBombs_, identity, &LitBomb::identity) != litBombs_.end()) {
        return true;
    }
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    const BreakableSettings desc = barrel.Settings();
    if (!tuning.fuseEnabled || desc.isWall || desc.radius <= kZeroRadius) {
        return false;
    }
    const Vector3 position = barrel.GetPosition();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.SparksIfNamed(tuning.fuseLightSparks, position);
    const BombPayload payload = { desc.radius, desc.playerDamage, desc.enemyDamage };
    if (tuning.fuseRollOnHit && kickedBombs_->Launch(position, dirX, desc.scale, payload, KickedObjectKind::kLitBomb)) {
        barrel.Destroy();
        GameFlags::GetInstance()->SetFlag("broken_" + std::string(desc.name), true);
        testCoverage::Cover("bomb", "fuse_rolled");
        return true;
    }
    litBombs_.push_back({ identity, tuning.fuseSeconds, tuning.fuseBlinkStartInterval, true });
    barrel.SetColor(tuning.fuseColor);
    testCoverage::Cover("bomb", "fuse_lit");
    return true;
}

/** @brief 導火線と攻撃による破壊で同じ位置に爆風と演出を出す */
void GamePlayScene::DestroyBreakableInPlace(const BreakableRef& barrel) {
    const BreakableSettings desc = barrel.Settings();
    const AABB bounds = combatRanges::BreakableBounds(barrel);
    const Vector3 position = barrel.GetPosition();
    const Vector3 footPosition = { (bounds.min.x + bounds.max.x) * kHalf, bounds.min.y,
        (bounds.min.z + bounds.max.z) * kHalf };
    barrel.Destroy();
    GameFlags::GetInstance()->SetFlag("broken_" + std::string(desc.name), true);
    ApplyBombBlast(position, { desc.radius, desc.playerDamage, desc.enemyDamage });
    if (desc.isWall) {
        LaunchBrokenWall(barrel, desc);
    }
    EmitBreakableDestructionEffect(position, footPosition, desc.radius);
}

/** @brief 火の付いた爆弾の残り時間と点滅を進め、時間が来た物はその場で爆発させる */
void GamePlayScene::UpdateLitBombFuses() {
    if (!litBombs_.empty()) {
        const auto breakables = GetStageEditor().GetBreakables();
        for (auto fuse = litBombs_.begin(); fuse != litBombs_.end();) {
            const auto barrel = std::ranges::find(breakables, fuse->identity, &BreakableRef::TargetIdentity);
            fuse->remaining -= gameConstants::kFrameDeltaTime;
            if (barrel == breakables.end() || fuse->remaining <= kReadySeconds) {
                if (barrel != breakables.end()) {
                    DestroyBreakableInPlace(*barrel);
                }
                fuse = litBombs_.erase(fuse);
                continue;
            }
            fuse->blinkTimer -= gameConstants::kFrameDeltaTime;
            if (fuse->blinkTimer <= kReadySeconds) {
                fuse->lit = !fuse->lit;
                fuse->blinkTimer = KickedBombPool::FuseBlinkInterval(fuse->remaining);
            }
            ++fuse;
        }
    }
}

/** @brief 壊せる物だと分かるよう色を脈動させる（壁は目印の色との間を行き来させる） */
void GamePlayScene::PulseBreakableColor(BreakableRef& barrel, const BreakableSettings& desc) {
    // 赤く脈動させて攻撃で壊せる設置物だと分かりやすくする（表示行列の更新はStageEditor側が毎フレーム行う）
    const auto& pulseStyle = BreakablePulse();
    if (desc.isWall) {
        // 壁はただの地形と見分けにくいので、元の色と目印の色の間をはっきり行き来させる
        const float wave = (std::sin(explosiveBarrelPulse_ * pulseStyle.wallSpeed) + 1.0f) * 0.5f;
        const float t = wave * pulseStyle.wallStrength;
        const Vector3& hint = pulseStyle.wallHintColor;
        barrel.SetColor({ desc.color.x + (hint.x - desc.color.x) * t, desc.color.y + (hint.y - desc.color.y) * t,
            desc.color.z + (hint.z - desc.color.z) * t, desc.color.w });
    } else {
        const float pulse = 1.0f - pulseStyle.amplitude
            + std::sin(explosiveBarrelPulse_ * pulseStyle.speed) * pulseStyle.amplitude;
        barrel.SetColor({ desc.color.x, desc.color.y * pulse, desc.color.z, desc.color.w });
    }
}

/** @brief このフレームの近接・固有技のどれかが壊せる物に当たったか */
bool GamePlayScene::IsBreakableHit(const BreakableRef& barrel, const AABB& barrelBounds) {
    const Vector3& playerPos = player_->GetPosition();
    const auto* wm = WeaponManager::GetInstance();
    bool hit = false;
    if (wm->HasEquippedWeapon() && player_->JustComboHit()) {
        const AABB range = sceneShared::MakeDirectionalRange(
            playerPos, player_->GetLastDirX(), wm->GetCurrent().range,
            wm->GetCurrent().range * CombatTune().skillRearReachMult);
        const std::optional<AABB> bladeRange = NarrowMeleeRangeToBlade(range);
        hit = bladeRange && Collision::CheckCollision(*bladeRange, barrelBounds);
    }
    if (!hit && player_->JustWeaponSkillHit()) {
        AABB range = {
            { playerPos.x - CombatTune().weaponEnemySkillRadius, playerPos.y - CombatTune().skillRangeHalfHeight, -kStageHalfDepth },
            { playerPos.x + CombatTune().weaponEnemySkillRadius, playerPos.y + CombatTune().skillRangeHalfHeight, kStageHalfDepth }
        };
        CombatDepth::Apply(range, playerPos.z);
        hit = Collision::CheckCollision(range, barrelBounds);
    }
    return hit;
}

/** @brief レベルに配置された壊せる物（kind=="breakable"）のヒット判定・爆発ダメージ・演出を処理する */
void GamePlayScene::UpdateExplosiveBarrels() {
    // 収集物（pickup）の回収はStageEditor側が行う、ここでは壊せる物（breakable）のヒット判定と爆風ダメージだけを担当する
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    explosiveBarrelPulse_ += gameConstants::kFrameDeltaTime;
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    UpdateLitBombFuses();

    for (BreakableRef barrel : GetStageEditor().GetBreakables()) {
        const BreakableSettings desc = barrel.Settings();

        const auto fuse = std::ranges::find(litBombs_, barrel.TargetIdentity(), &LitBomb::identity);
        if (fuse != litBombs_.end()) {
            barrel.SetColor(fuse->lit ? tuning.fuseColor : desc.color);
            continue;
        }

        PulseBreakableColor(barrel, desc);

        const AABB barrelBounds = combatRanges::BreakableBounds(barrel);

        const bool hit = IsBreakableHit(barrel, barrelBounds);

        if (!hit) {
            continue;
        }

        // 爆弾は攻撃を当てると吹き飛び、ぶつかった所で爆発する（UpdateKickedBombsで進める）
        const BombPayload payload = { desc.radius, desc.playerDamage, desc.enemyDamage };
        if (LightBombFuse(barrel, AwayFromPlayerDirX(barrel.GetPosition())) || TryKickBomb(barrel, desc, payload)) {
            continue;
        }

        const bool destroyed = barrel.TakeHit();
        fx.Star("breakable_damage", barrel.GetPosition());
        if (!destroyed) {
            continue;
        }

        DestroyBreakableInPlace(barrel);
    }
    UpdateKickedBombs();
}

/** @brief 敵の攻撃や体が掛かった爆弾を敵から離れる向きへ転がす（壁と爆風の無い物は対象外、転がす枠が無ければその場で爆発） */
void GamePlayScene::RollBombsHitByEnemy(const AABB& range, float attackerX) {
    for (BreakableRef barrel : GetStageEditor().GetBreakables()) {
        const BreakableSettings desc = barrel.Settings();
        const AABB barrelBounds = combatRanges::BreakableBounds(barrel);
        if (!IsBombInRange(desc, barrelBounds, range)) {
            continue;
        }
        const float dirX = barrel.GetPosition().x >= attackerX ? 1.0f : -1.0f;
        if (LightBombFuse(barrel, dirX)) {
            continue;
        }
        // 敵から離れる向きへ床の上を転がす（真上で振った時は敵の向きの反対ではなく右へ）
        const BombPayload payload = { desc.radius, desc.playerDamage, desc.enemyDamage };
        if (BombKickTuningStore::Get().enabled && kickedBombs_->Launch(barrel.GetPosition(), dirX, desc.scale, payload, KickedObjectKind::kRolledBomb)) {
            barrel.Destroy();
            GameFlags::GetInstance()->SetFlag("broken_" + std::string(desc.name), true);
            // 自動テストの網羅のまとめに数える
            testCoverage::Cover("bomb", "rolled_by_enemy");
            continue;
        }
        // 転がす枠が無い時は、今までどおりその場で爆発させる
        DestroyBreakableInPlace(barrel);
    }
}

/** @brief 前のフレームのUpdateObjectsでStageEditorが押し戻しの時に積んだ記録を使う（記録はボスと倒れた敵を含まない） */
void GamePlayScene::RollBombsBumpedByEnemies() {
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    for (const StageEditor::EnemyBombBump& bump : GetStageEditor().GetEnemyBombBumps()) {
        if (tuning.fuseEnabled) {
            RollBombsHitByEnemy(bump.body, bump.enemyX);
            continue;
        }
        auto entry = std::find_if(weaponEnemies_.begin(), weaponEnemies_.end(), [&](const WeaponEnemyEntry& candidate) {
            return candidate.enemy == bump.enemy;
        });
        if (tuning.carryEnabled && entry != weaponEnemies_.end() && entry->carryingBomb) {
            continue;
        }
        EnemyEntity* enemy = entry != weaponEnemies_.end() ? entry->enemy : nullptr;
        if (tuning.enabled && tuning.carryEnabled && enemy && !enemy->IsDefeated() && !enemy->IsInHitstun()
            && !enemy->IsLaunched() && !enemy->IsScripted()) {
            Vector3 position = enemy->GetPosition();
            position.y += tuning.carryHeight;
            for (BreakableRef barrel : GetStageEditor().GetBreakables()) {
                const BreakableSettings desc = barrel.Settings();
                if (!IsBombInRange(desc, combatRanges::BreakableBounds(barrel), bump.body)) {
                    continue;
                }
                const BombPayload payload = { desc.radius, desc.playerDamage, desc.enemyDamage };
                if (kickedBombs_->Hold(enemy, position, desc.scale, payload)) {
                    barrel.Destroy();
                    GameFlags::GetInstance()->SetFlag("broken_" + std::string(desc.name), true);
                    entry->carryingBomb = true;
                    entry->carryTimer = tuning.carryHoldSeconds;
                    entry->carryPulse = kReadySeconds;
                    enemy->FaceTowardX(player_->GetPosition().x);
                    testCoverage::Cover("bomb", "carried_by_enemy");
                }
                break;
            }
            if (entry->carryingBomb) {
                continue;
            }
        }
        RollBombsHitByEnemy(bump.body, bump.enemyX);
    }
}

/** @brief 身構えを中断された爆弾はその場で爆発させ残りはプレイヤーへ投げる */
void GamePlayScene::UpdateEnemyBombCarry(float dt) {
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    // 持っている敵を殴って落とさせた爆弾はプレイヤーへのご褒美なので、近くで殴ったプレイヤーは巻き込まない
    const auto detonate = [&](const BombDetonation& blast) {
        BombPayload payload = blast.payload;
        payload.playerDamage = kNoPlayerDamage;
        ApplyBombBlast(blast.position, payload);
        EmitBreakableDestructionEffect(blast.position, blast.position, payload.radius);
    };
    BombDetonation blast;
    const auto hasCarrier = [&](const void* holder) {
        return std::any_of(weaponEnemies_.begin(), weaponEnemies_.end(), [&](const WeaponEnemyEntry& entry) {
            return entry.carryingBomb && entry.enemy == holder;
        });
    };
    // 持ち主の登録が途中で外れた（配置から消えた）爆弾は、頭の上に浮いたまま残さずその場で落とす
    while (kickedBombs_->ReleaseMissingHeld(hasCarrier, blast)) {
        detonate(blast);
    }
    for (auto& entry : weaponEnemies_) {
        if (!entry.carryingBomb) {
            continue;
        }
        EnemyEntity* enemy = entry.enemy;
        if (!kickedBombs_->IsHolding(enemy)) {
            entry.carryingBomb = false;
            continue;
        }
        if (!enemy || enemy->IsDefeated() || enemy->IsInHitstun() || enemy->IsLaunched() || !enemy->IsVisible()) {
            if (kickedBombs_->ReleaseHeld(enemy, blast)) {
                detonate(blast);
            }
            entry.carryingBomb = false;
            continue;
        }
        Vector3 position = enemy->GetPosition();
        position.y += tuning.carryHeight;
        kickedBombs_->MoveHeld(enemy, position);
        Vector3 target = player_->GetPosition();
        enemy->FaceTowardX(target.x);
        entry.carryPulse -= dt;
        if (entry.carryPulse <= kReadySeconds) {
            fx.RingIfNamed(tuning.carryWarningRing, position);
            entry.carryPulse = kWarningPulseSeconds;
        }
        entry.carryTimer -= dt;
        if (entry.carryTimer <= kReadySeconds) {
            const AABB body = player_->GetCollider().aabb;
            target.y = (body.min.y + body.max.y) * kHalf;
            if (kickedBombs_->ThrowHeld(enemy, target) && !tuning.throwImpact.empty()) {
                fx.Impact(tuning.throwImpact);
            }
            entry.carryingBomb = false;
        }
    }
}

/** @brief UpdateParticles()の下請け プレイヤーと敵の接触ヒット判定・ダメージ・演出を処理する */
void GamePlayScene::UpdatePlayerEnemyContactHit(float dt) {
    const Vector3& ppos = player_->GetPosition();

    // 敵との当たり判定（倒れた敵・消えた敵の体には当たらない、倒した後も判定が残って止めと揺れが出続けないように）
    hitCooldown_ -= dt;
    if (!enemy_ || enemy_->IsDefeated() || !enemy_->IsVisible()) {
        return;
    }
    {
        Collider playerCol = player_->GetCollider();
        const Vector3& epos = enemy_->GetPosition();
        const AABB enemyAABB = GetEnemyHitBox();
        if (Collision::CheckCollision(playerCol.aabb, enemyAABB) && hitCooldown_ <= 0.0f) {
            hitCooldown_ = CombatTune().contactHitCooldown;
            enemy_->TakeDamage(CombatTune().contactDamage);

            // 演出はプレイヤーと敵の中間に出す
            const Vector3 hitPos = { (ppos.x + epos.x) * 0.5f, (ppos.y + epos.y) * 0.5f, 0.0f };
            const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
            fx.Impact("contact");
            fx.Ring("contact", hitPos);
            fx.Sparks("contact", hitPos);
        }
    }
}

/** @brief 予備動作が明けた敵の攻撃を1回出す（間合いの中の近接は薙ぎ払い、ほかは狙った向きの弾） */
void GamePlayScene::FireEnemyAttack(EnemyEntity* shooter) {
    const Vector3& ppos = player_->GetPosition();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    // ボスがいないステージではenemy_がnullptrになり得るため先に抜ける
    if (shooter == nullptr || !shooter->JustFiredAttack()) {
        return;
    }
    if (shooter->IsMeleeAttacker()) {
        const bool isBoss = shooter == enemy_;
        const float reach = shooter->GetMeleeReach();
        const bool inReach = std::abs(ppos.x - shooter->GetPosition().x) <= reach;
        if (!isBoss || inReach) {
            ApplyEnemyMeleeSwing(shooter);
            return;
        }
    }
    const Vector3& epos = shooter->GetPosition();
    // pos_はAABB中心（当たり判定の基準点）そのものなので、狙い・発射位置ともにオフセットを足さずここから直接計算する
    Vector3 dir = { ppos.x - epos.x, ppos.y - epos.y, 0.0f };
    float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
    if (len > EnemyTuning::GetInstance()->Bullet().fireRange) {
        return;
    }
    if (len > kMinAimLength) {
        dir.x /= len;
        dir.y /= len;
    }
    // 狙った向きに弾を作り銃口の輪を出す
    EnemyBullet bullet;
    bullet.pos = epos;
    bullet.vel = { dir.x * EnemyTuning::GetInstance()->Bullet().speed, dir.y * EnemyTuning::GetInstance()->Bullet().speed, 0.0f };
    bullet.timer = EnemyTuning::GetInstance()->Bullet().lifetime;
    bullet.damage = shooter->GetAttackDamage();
    enemyBullets_.push_back(bullet);
    fx.Ring("enemy_muzzle", epos);
}

/** @brief 敵の弾1発をプレイヤーに当てる（回避や無敵で素通りした時はfalseで弾を残す） */
bool GamePlayScene::HitPlayerByEnemyBullet(const EnemyBullet& bullet) {
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    // プレイヤーに重なったら、回避中ならジャスト回避、無敵中なら素通り、それ以外は被弾
    const float bulletHalf = CombatTune().enemyBulletHalfExtent;
    AABB bulletAABB = { { bullet.pos.x - bulletHalf, bullet.pos.y - bulletHalf, -kStageHalfDepth },
        { bullet.pos.x + bulletHalf, bullet.pos.y + bulletHalf, kStageHalfDepth } };
    CombatDepth::Apply(bulletAABB, bullet.pos.z);
    Collider playerCol = player_->GetCollider();
    if (!Collision::CheckCollision(playerCol.aabb, bulletAABB)) {
        return false;
    }

    // 回避中に弾が体を通過したらジャスト回避、弾はそのまま飛び続ける（避けた感を残す）
    if (TryJustDodge(bullet.pos)) {
        return false;
    }
    if (player_->IsInvincible()) {
        return false;
    }

    // 被弾: HPを減らしてプレイヤーをのけぞらせて弾を消す
    RunData::GetInstance()->TakeDamage(bullet.damage);
    player_->OnHit();
#ifdef USE_IMGUI
    stagePlaytest::Hit(GetStageEditor(), player_->GetPosition());
#endif

    fx.Impact("bullet_hit");
    fx.Ring("bullet_hit", bullet.pos);
    fx.Sparks("player_hit", bullet.pos);
    return true;
}

/** @brief UpdateParticles()の下請け 敵の弾の発射・飛翔・プレイヤーへの命中時のダメージ・無敵開始・演出を処理する */
void GamePlayScene::UpdateEnemyAttackOnPlayer(float dt) {
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);

    // 歩いて爆弾に触れた敵が身構える時間も敵の時間停止に合わせる
    RollBombsBumpedByEnemies();

    // 予備動作に入った敵には警告リングを出す（攻撃が来る前に知らせ、回避を狙えるようにする）
    EmitEnemyTelegraphCue(enemy_);
    for (const auto& entry : weaponEnemies_) {
        EmitEnemyTelegraphCue(entry.enemy);
    }

    // 予備動作明けの瞬間 近接の敵は前方を薙ぎ払い、遠隔の敵（槍・ボール）は狙いを一度だけ計算して実弾を撃つ
    // ボスは間合いなら薙ぎ払い、遠ければ弾（近づいても離れても攻撃が来る）
    // （発射の瞬間にプレイヤーが射程外にいる敵は撃たない遠くの敵に一方的に狙撃されないように）
    FireEnemyAttack(enemy_);
    for (auto& entry : weaponEnemies_) {
        FireEnemyAttack(entry.enemy);
    }

    // 飛んでいる弾を進め寿命が尽きたら消す
    for (auto it = enemyBullets_.begin(); it != enemyBullets_.end();) {
        EnemyBullet& bullet = *it;
        bullet.vel.y -= bullet.gravity * dt;
        bullet.pos.x += bullet.vel.x * dt;
        bullet.pos.y += bullet.vel.y * dt;
        bullet.timer -= dt;
        // 曳光弾の見た目実体（Object3d）は持たず、毎フレーム現在位置に粒を撒いて弾の軌跡に見せる
        fx.Particle("enemy_tracer", bullet.pos);

        if (bullet.timer <= 0.0f) {
            it = enemyBullets_.erase(it);
            continue;
        }

        if (HitPlayerByEnemyBullet(bullet)) {
            it = enemyBullets_.erase(it);
        } else {
            ++it;
        }
    }
}

/** @brief 近接敵の攻撃発生フレームに前方判定を出して命中ならプレイヤーへダメージを与える */
void GamePlayScene::ApplyEnemyMeleeSwing(EnemyEntity* attacker) {
    const BasicEnemyTuning& tuning = EnemyTuning::GetInstance()->Basic();
    const Vector3& epos = attacker->GetPosition();
    const Vector3& ppos = player_->GetPosition();
    const float dirX = ppos.x >= epos.x ? 1.0f : -1.0f;
    const float reach = attacker->GetMeleeReach();

    // 振った軌跡を見せる（当たらなくても振ったことが分かるように）
    const Vector3 swingCenter = { epos.x + dirX * reach * 0.5f, epos.y + HitEffectLibrary::GetInstance()->SceneParticles().swingCenterHeight, 0.0f };
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Slash("enemy_swing", swingCenter, dirX);
    // 敵の種類ごとのGPUパーティクル（騎士は刃の火花、スライムは粘液、ドラゴンは炎 など）
    EnemyEffectLibrary::EmitAttack({ pm_, &rng_ }, EnemyEffectLibrary::KindOf(*attacker), swingCenter, dirX);
    // モンスターは種類ごとの粒と輪も出す（スライムの体当たりは飛び散る粘液）
    if (attacker->IsMonster()) {
        const MonsterTraitData& trait = MonsterTraitTuning::Get(attacker->GetMonsterKind());
        fx.SparksIfNamed(trait.attackSparks, swingCenter);
        fx.RingIfNamed(trait.attackRing, swingCenter);
        fx.SparksIfNamed(trait.attackDrops, swingCenter);
    }

    // 前方だけに判定を出す（背後にいるプレイヤーには当たらない＝回り込みが有効）
    AABB swingRange = {
        { (std::min)(epos.x, epos.x + dirX * reach), epos.y - tuning.meleeHitHalfHeight, -kStageHalfDepth },
        { (std::max)(epos.x, epos.x + dirX * reach), epos.y + tuning.meleeHitHalfHeight, kStageHalfDepth }
    };
    // 奥行きにも動く型では、敵の奥行きの前後にいる時だけ当たる
    CombatDepth::Apply(swingRange, epos.z);
    // プレイヤーに当たったかどうかに関係なく、振りが掛かった爆弾は転がってくる（敵の近くの爆弾を見ておく駆け引きになる）
    RollBombsHitByEnemy(swingRange, epos.x);
    if (!Collision::CheckCollision(player_->GetCollider().aabb, swingRange)) {
        return;
    }
    if (TryJustDodge(swingCenter) || player_->IsInvincible()) {
        return;
    }

    RunData::GetInstance()->TakeDamage(attacker->GetAttackDamage());
    player_->OnHit();
#ifdef USE_IMGUI
    stagePlaytest::Hit(GetStageEditor(), player_->GetPosition());
#endif
    fx.Impact(attacker->GetMeleeImpactName());
    fx.Sparks("player_hit", ppos);
}

} // namespace engine::game
