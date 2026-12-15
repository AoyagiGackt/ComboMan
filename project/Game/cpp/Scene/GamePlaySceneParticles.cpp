/**
 * @file GamePlaySceneParticles.cpp
 * @brief 戦闘と武器のパーティクル演出
 * @note 数・色・寿命などの見た目はResources/Config/hit_effects.jsonのレシピ、
 *       連続ヒットで盛る度合いなどの手触りはcombat_tuning.jsonが持つ
 */
#include "GamePlayScene.h"
#include "CombatRanges.h"
#include "HitEscalation.h"
#include "MeleeBladeSweep.h"
#include "ComboFeelDirector.h"
#include "StyleMeter.h"
#include "StageEditorPlaytest.h"
#include "GameSounds.h"
#include "AudioBridge.h"
#include "CombatTuning.h"
#include "ElementEffect.h"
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
#include "ParticleFieldLibrary.h"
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
#include <span>
using namespace engine::graphics;

// スタイルゲージ・覚醒ゲージ・ヒット判定範囲の調整値はResources/Config/combat_tuning.json（CombatTuning）で持つ
namespace engine::game {
/** @brief 本編の描画先と連続命中の状態を渡す */
WeaponCombatEffects GamePlayScene::WeaponEffects() {
    return {player_.get(), pm_, &cameraShaker_, rng_, hitEscalation_.get(), comboFeel_.get(), bladeFlash_, camera_.get()};
}



/** @brief UpdateParticles()の下請け 格闘/瞬歩/覚醒ゲージ・覚醒発動・ランク上昇のスタイル演出パーティクルを更新する */
void GamePlayScene::UpdateStyleTechniqueParticles(float dt) {
    const Vector3& ppos = player_->GetPosition();

    EmitComboHitParticles(ppos);
    EmitWeaponSkillCastParticles(ppos);
    EmitAwakenParticles(ppos, dt);
    EmitStyleRankUpParticles(ppos);
    // 乱舞で相手へ突進している間は、足元に覚醒色の土煙を残して走っていることを見せる
    if (player_->IsRampageDashing()) {
        const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
        fx.Sparks("rampage_dash", ppos);
    }
}

/** @brief 敵に攻撃が当たった位置へ星・リング・火花を出す（どの攻撃が敵に入ったかを敵側で見せる） */
void GamePlayScene::EmitEnemyHitEffect(const Vector3& enemyPos, const Vector4& color, float strength,
    int extraBurstCount, float ringRadius) {
    WeaponEffects().EmitEnemyHitEffect(enemyPos, color, strength, extraBurstCount, ringRadius);
}

/** @brief 属性名ごとの追加命中演出を出す（近接・固有技で共通） */
void GamePlayScene::EmitElementalHitEffect(const WeaponData& weapon, const Vector3& enemyPos, int comboStep) {
    WeaponEffects().EmitElementalHitEffect(weapon, enemyPos, comboStep);
}

/** @brief 属性名ごとの追加命中演出を出す（近接・固有技で共通） */
void GamePlayScene::EmitElementalHitEffect(const std::string& element, const Vector4& color, const Vector3& enemyPos, float scale) {
    WeaponEffects().EmitElementalHitEffect(element, color, enemyPos, scale);
}

/** @brief 敵が予備動作に入った瞬間に警告リングを出す（攻撃が来ることを事前に伝え、回避を狙えるようにする） */
void GamePlayScene::EmitEnemyTelegraphCue(const EnemyEntity* enemy) {
    if (enemy == nullptr || !enemy->JustStartedTelegraph()) {
        return;
    }
    // 予備動作に入った瞬間、足元に輪と頭上に明滅する印を出して攻撃が来ることを知らせる
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Ring("enemy_telegraph", enemy->GetPosition());
    fx.Particle("enemy_telegraph_mark", enemy->GetPosition());
}

/** @brief UpdateStyleTechniqueParticles()の下請け 格闘コンボヒット時の斬撃・属性パーティクルを発生させる */
void GamePlayScene::EmitComboHitParticles(const Vector3& ppos) {
    WeaponEffects().EmitComboHitParticles(ppos);
}



/** @brief 近接が当たった時の武器ごとの演出と音 */
void GamePlayScene::EmitWeaponStyleHit(const Vector3& position, bool finisher) {
    WeaponEffects().EmitWeaponStyleHit(position, finisher);
}




/** @brief UpdateStyleTechniqueParticles()の下請け 武器固有技（ダガー以外）発動時に技ごとの見た目を出す */
void GamePlayScene::EmitWeaponSkillCastParticles(const Vector3& ppos) {
    WeaponEffects().EmitWeaponSkillCastParticles(ppos);
}



/** @brief UpdateStyleTechniqueParticles()の下請け 覚醒中の継続オーラと発動瞬間の衝撃波を発生させる */
void GamePlayScene::EmitAwakenParticles(const Vector3& ppos, float dt) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);

    // 覚醒中オーラ（連続）
    if (player_->IsAwakened()) {
        auraTimer_ += dt;
        if (auraTimer_ >= visuals.auraInterval) {
            auraTimer_ = 0.0f;
            fx.Particle("awaken_aura", ppos);
        }
    } else {
        auraTimer_ = 0.0f;
    }

    // 覚醒発動の瞬間（衝撃波バースト）
    if (player_->JustAwakened()) {
        fx.Ring("awaken_outer", ppos);
        fx.Ring("awaken_inner", ppos);
        fx.Star("awaken", ppos);
        fx.Impact("awaken");
    }
}

/** @brief UpdateStyleTechniqueParticles()の下請けstyleRankHud_のランクが上がった瞬間にリング・火花・カメラシェイク・画面フラッシュを出す */
void GamePlayScene::EmitStyleRankUpParticles(const Vector3& ppos) {
    // ランク閾値をここで別管理すると表示側(styleRankHud_)とズレるため、判定はHUD自身に問い合わせる
    if (!styleRankHud_->JustRankedUp()) {
        return;
    }
    const Vector4 rankColor = styleRankHud_->GetRankColor();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Ring("rank_up", ppos, { .color = rankColor });
    fx.Star("rank_up", ppos, { .color = rankColor });
    fx.Impact("rank_up");
    fx.Flash("rank_up", { .tint = ColorRgb(rankColor) });
}

/** @brief 近接コンボのモーション中、装備武器の色で手元にトレイル残像を発生させ続ける */
void GamePlayScene::UpdateWeaponTrail() {
    WeaponEffects().UpdateWeaponTrail(styleRankHud_->GetRankIndex());
}

/** @brief 刃の軌跡・締め演出・F6調整パネルを更新する */
void GamePlayScene::UpdateComboFeel(bool gameAdvanced) {
    const auto* wm = WeaponManager::GetInstance();
    const Vector4 weaponColor = wm->HasEquippedWeapon()
        ? ColorFromArray(wm->GetCurrent().effectColor)
        : HitEffectLibrary::GetInstance()->Color("unarmed_trail");
    comboFeel_->SetAwakened(player_->IsAwakened());
    comboFeel_->Update(*player_, weaponColor, camera_.get(), gameAdvanced);
    comboFeel_->UpdateDebugPanel(input_);
    RecordBladeSweep(gameAdvanced);
}

/** @brief 段を振っている間だけ、刃の根元と先端を覚える */
void GamePlayScene::RecordBladeSweep(bool gameAdvanced) {
    combatRanges::RecordBladeSweep(*player_, *comboFeel_, *bladeSweep_, gameAdvanced);
}

/** @brief 近接の届く範囲の箱を、刃が実際に通った所に絞る（重ならなければ無し） */
std::optional<AABB> GamePlayScene::NarrowMeleeRangeToBlade(const AABB& range) const {
    return combatRanges::NarrowMeleeRangeToBlade(*player_, *bladeSweep_, range);
}



/** @brief 属性エフェクトに渡す粒子の発生先・乱数・プレイヤーの向き・刃の位置をまとめる */
ElementEffectContext GamePlayScene::ElementContext() {
    return WeaponEffects().ElementContext();
}

/** @brief UpdateParticles()の下請け ボスの予告円→着弾ダメージのAoEスラム攻撃を処理する */
void GamePlayScene::UpdateBossSlamAttack(float dt) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    // ボスがいない・倒れた・見えない時は、予告の途中でも取り消す（予告の円が残らないように）
    if (!enemy_ || enemy_->IsDefeated() || !enemy_->IsVisible()) {
        bossSlamWarningActive_ = false;
        bossSlamRequested_ = false;
        return;
    }

    if (!bossSlamWarningActive_) {
        // 叩きつけを出す時機はボス戦の進行役が決める（名乗る前や他の技の最中には頼まれない）
        if (bossSlamRequested_) {
            bossSlamRequested_ = false;
            bossSlamWarningActive_ = true;
            bossSlamWarningTimer_ = EnemyTuning::GetInstance()->BossSlam().warningDuration;
            bossSlamTargetPos_ = player_->GetPosition(); // 着弾地点は予告開始時点のプレイヤー位置に固定する（避けられるように）
        }
        return;
    }

    // 予告円の警告演出（円形グロー画像を着弾範囲の見かけ半径まで拡大して点滅させながら見せる）
    bossSlamWarningTimer_ -= dt;
    const float progress = std::clamp(1.0f - bossSlamWarningTimer_ / EnemyTuning::GetInstance()->BossSlam().warningDuration, 0.0f, 1.0f);

    const Vector3& cam = camera_->GetTranslate();
    float sx, sy;
    sceneShared::WorldToScreen(bossSlamTargetPos_.x, bossSlamTargetPos_.y, cam.x, cam.y, sx, sy);
    const float pxPerWorldUnit = gameConstants::kScreenCenterX / gameConstants::kCameraHalfW;
    const float diameterPx = BossSlamRadius() * 2.0f * pxPerWorldUnit
        * (visuals.warningMinScale + (1.0f - visuals.warningMinScale) * progress);
    const float blink = 0.5f + 0.5f * std::sin(bossSlamWarningTimer_ * visuals.warningBlinkSpeed);
    bossSlamWarningSprite_->SetColor({ 1.0f, visuals.warningGreenBase + progress * visuals.warningGreenGrowth, visuals.warningBlue,
        visuals.warningAlphaBase + blink * visuals.warningAlphaBlink });
    bossSlamWarningSprite_->SetPosition({ sx - diameterPx * 0.5f, sy - diameterPx * 0.5f });
    bossSlamWarningSprite_->SetSize({ diameterPx, diameterPx });
    bossSlamWarningSprite_->Update();

    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Ring("slam_warning", bossSlamTargetPos_,
        { .speed = BossSlamRadius(),
            .tint = Vector3 { 1.0f, visuals.warningRingGreenBase - progress * visuals.warningRingGreenFade, visuals.warningRingBlueBase - progress * visuals.warningRingBlueFade } });

    if (bossSlamWarningTimer_ > 0.0f) {
        return;
    }

    // 着弾判定
    bossSlamWarningActive_ = false;

    const Vector3& ppos = player_->GetPosition();
    const float dx = ppos.x - bossSlamTargetPos_.x;
    const float dy = ppos.y - bossSlamTargetPos_.y;
    const float slamRadius = BossSlamRadius();
    if (dx * dx + dy * dy <= slamRadius * slamRadius && !TryJustDodge(bossSlamTargetPos_) && !player_->IsInvincible()) {
        RunData::GetInstance()->TakeDamage(EnemyTuning::GetInstance()->BossSlam().damage);
        player_->OnHit();
#ifdef USE_IMGUI
        stagePlaytest::Hit(GetStageEditor(), player_->GetPosition());
#endif
        fx.Impact("boss_slam");
    }

    // 内側と外側（半径の倍率はレシピのspeed）の2重のリングと火花、叩きつけの衝撃でまわりの粒を押し広げる
    ParticleFieldLibrary::Emit(pm_, "boss_slam", bossSlamTargetPos_);
    fx.Ring("boss_slam_inner", bossSlamTargetPos_, { .speed = slamRadius });
    fx.Ring("boss_slam_outer", bossSlamTargetPos_, { .speed = slamRadius });
    fx.Sparks("boss_slam", bossSlamTargetPos_);
}

/** @brief 爆風の有無で演出表を選び、破壊時の粒子と手応えを出す */
void GamePlayScene::EmitBreakableDestructionEffect(const Vector3& position, const Vector3& footPosition, float radius) {
    /** @brief レシピの出力方法 */
    enum class EffectKind { kImpact, kFlash, kParticle, kRing, kSparks, kDust };
    /** @brief レシピ名と出力方法の組 */
    struct DestructionEffect {
        const char* recipe;
        EffectKind kind;
    };
    // 爆発は中心光、炎、煙、破片を重ね、崩落は破片と足元の煙を出す
    constexpr DestructionEffect kExplosionEffects[] = {
        { "explosion", EffectKind::kImpact },
        { "explosion", EffectKind::kFlash },
        { "explosion_core", EffectKind::kParticle },
        { "explosion_fire", EffectKind::kRing },
        { "explosion_smoke", EffectKind::kRing },
        { "explosion_fire", EffectKind::kSparks },
        { "explosion_debris", EffectKind::kSparks },
    };
    constexpr DestructionEffect kRubbleEffects[] = {
        { "rubble", EffectKind::kImpact },
        { "rubble_debris", EffectKind::kSparks },
        { "rubble_dust", EffectKind::kDust },
    };
    const bool explosive = radius > 0.0f;
    const std::span<const DestructionEffect> effects = explosive
        ? std::span<const DestructionEffect>(kExplosionEffects)
        : std::span<const DestructionEffect>(kRubbleEffects);
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    // 輪の速度倍率はレシピ側で調整する
    for (const DestructionEffect& effect : effects) {
        switch (effect.kind) {
        case EffectKind::kImpact: fx.Impact(effect.recipe); break;
        case EffectKind::kFlash: fx.Flash(effect.recipe); break;
        case EffectKind::kParticle: fx.Particle(effect.recipe, position); break;
        case EffectKind::kRing: fx.Ring(effect.recipe, position, { .speed = radius }); break;
        case EffectKind::kSparks: fx.Sparks(effect.recipe, position); break;
        case EffectKind::kDust: fx.Sparks(effect.recipe, footPosition); break;
        }
    }
    gameSounds::Play(explosive ? SoundCue::kExplosion : SoundCue::kRubble);
}

/** @brief 戦闘の更新を止めている間に、残像・刃の軌跡・切り分け・刃の光・空間のゆがみ・世界割れ・斬り跡を消えるまで進める */
void GamePlayScene::FadeOutLingeringEffects(float dt) {
    AgeGhostTrail(dt);
    comboFeel_->FadeOut(camera_.get());
    enemySlice_.Update(dt, camera_.get());
    bladeFlash_.Update(dt, camera_.get());
    spaceWarp_.Update(dt);
    finisherShatter_.Update(dt);
    if (finisherShatter_.IsFinished()) {
        finisherShatter_.Reset();
    }
    // 切り分けが終わったら、ふだんの更新と同じく隠していた敵の体を戻す
    RestoreEnemyAfterSlice();
    SlashMark::GetInstance()->Update(dt);
}

} // namespace engine::game
