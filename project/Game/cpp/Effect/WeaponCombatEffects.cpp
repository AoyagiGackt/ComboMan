/** @file WeaponCombatEffects.cpp
 * @brief 武器の命中と振りの演出
 */
#include "WeaponCombatEffects.h"
#include "Player.h"
#include "EnemyEntity.h"
#include "BladeFlashEffect.h"
#include "Camera.h"
#include "ComboFeelDirector.h"
#include "HitEscalation.h"
#include "HitEffectLibrary.h"
#include "EnemyEffectLibrary.h"
#include "WeaponFatigueTracker.h"
#include "CombatTuning.h"
#include "GameSounds.h"
#include "SceneShared.h"
#include "WeaponManager.h"
#include "MeleeCombo.h"
#include <algorithm>
#include <iterator>
using namespace engine::graphics;
namespace engine::game {
namespace {

/** @brief 固有技の発動ごとに出す見た目（どの出来事で、どのレシピを出すか） */
struct SkillCastEffect {
    bool (Player::*happened)() const;
    bool impact; ///< 胸の高さで大きな一撃を出すか
    const char* ring; ///< 足元に広げるリング（無ければnullptr）
    const char* slash; ///< 前後2方向へ重ねる斬線（無ければnullptr）
    const char* trail; ///< 手元に残す残像（無ければnullptr）
};
constexpr SkillCastEffect kSkillCastEffects[] = {
    { &Player::JustGreatswordSlam, true, "skill_slam_base", nullptr, nullptr }, // 大地砕き: 足元に衝撃波
    { &Player::JustSpinShot, false, "spin_shot", nullptr, nullptr }, // スピン連射: 全周へ広がる輪
    { &Player::JustScytheSpin, true, nullptr, "scythe_spin", nullptr }, // 回転斬り: 前後の斬線で円を描く
    { &Player::JustAxeCharge, true, nullptr, nullptr, "axe_charge" }, // バーサーク突進: 強めの残像
};


// 連続突きの穂先の残像
constexpr int kFlurryStreaksPerHit = 2; // 1回の突きで出す残像の数
constexpr float kFlurryStreakStartX = 0.3f; // 体の前のこの距離から伸ばす
constexpr float kFlurryStreakReachMin = 2.0f; // 残像が届く距離の最小
constexpr float kFlurryStreakReachMax = 2.8f; // 残像が届く距離の最大
constexpr float kFlurryStreakHeightMin = 0.25f; // 足元からの高さの最小
constexpr float kFlurryStreakHeightMax = 1.35f; // 足元からの高さの最大
constexpr float kFlurryStreakSlope = 0.12f; // 先へ行くほど上下へずらす最大量（真っすぐ並びすぎないように）
constexpr float kFlurryStreakThickness = 5.0f; // 残像の太さ（ピクセル）
constexpr float kFlurryStreakSeconds = 0.14f; // 残像が消えるまでの時間
constexpr float kFlurryStreakWhiten = 0.5f; // 武器の色を白へ寄せる割合

/** @brief 武器の命中時に付与する減速時間を定義表から取得する */
float WeaponHitSlowSeconds(WeaponType type) {
    using Duration = float CombatTuningData::*;
    static constexpr Duration kDurations[] = {
        nullptr, nullptr, nullptr, &CombatTuningData::daggerSlowSeconds,
        nullptr, nullptr, nullptr, nullptr,
    };
    static_assert(std::size(kDurations) == kWeaponTypeCount);
    const size_t index = static_cast<size_t>(type);
    const Duration duration = index < std::size(kDurations) ? kDurations[index] : nullptr;
    return duration ? CombatTune().*duration : 0.0f;
}

} // namespace
/** @brief 敵に攻撃が当たった位置へ星・リング・火花を出す（どの攻撃が敵に入ったかを敵側で見せる） */
void WeaponCombatEffects::EmitEnemyHitEffect(const Vector3& enemyPos, const Vector4& color, float strength,
    int extraBurstCount, float ringRadius) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    // 当て続けるほど盛る（途切れずに当てた手応えを命中演出の量で返す）
    const CombatTuningData& tune = CombatTune();
    hitEscalation_->RegisterHit();
    const float escalation = hitEscalation_->Ratio();
    strength *= 1.0f + tune.hitEscalationStrengthGain * escalation;
    extraBurstCount += static_cast<int>(static_cast<float>(extraBurstCount) * tune.hitEscalationExtraBurstGain * escalation);
    const int extraSparks = static_cast<int>(static_cast<float>(tune.hitEscalationExtraSparks) * escalation);

    const Vector3& ppos = player_->GetPosition();
    const Vector3 hitPos = {
        enemyPos.x + (ppos.x - enemyPos.x) * visuals.surfaceLerp,
        enemyPos.y + (ppos.y - enemyPos.y) * visuals.surfaceLerp,
        0.0f
    };

    // 白い芯→属性色の星→広がるリング→散る火花の順に重ねて、当たった一点をはっきり見せる
    const HitEffectPlayer fx(pm_, shaker_, &rng_);
    fx.Particle("enemy_hit_core", hitPos, { .scale = strength });
    fx.Star("enemy_hit", hitPos, { .color = color });
    if (escalation >= tune.hitEscalationMaxThreshold) {
        fx.Star("enemy_hit_core", hitPos);
    }
    fx.Ring("enemy_hit", hitPos, { .scale = strength, .color = color });
    if (escalation >= tune.hitEscalationOuterRingThreshold) {
        fx.Ring("enemy_hit_outer", hitPos, { .scale = strength, .color = color });
    }
    fx.Sparks("enemy_hit", hitPos, { .scale = strength, .color = color, .extraCount = extraSparks });

    // 武器ごとのweapons.json effect設定（burstCount/ringRadius）を追加の弾け・リングとして重ね、
    // 武器が変わると当たった瞬間の見た目量も変わるようにする
    fx.Sparks("enemy_hit_extra", hitPos, { .scale = strength, .color = color, .extraCount = extraBurstCount });
    if (ringRadius > 0.0f) {
        fx.Ring("enemy_hit_extra", hitPos,
            { .scale = strength, .speed = ringRadius, .color = color, .extraCount = extraBurstCount / visuals.extraRingCountDivisor });
    }
}

/** @brief 属性名ごとの追加命中演出を出す（近接・固有技で共通） */
void WeaponCombatEffects::EmitElementalHitEffect(const WeaponData& weapon, const Vector3& enemyPos, int comboStep) {
    EmitElementalHitEffect(weapon.element, ColorFromArray(weapon.effectColor), enemyPos,
        1.0f + CombatTune().elementScalePerComboStep * static_cast<float>((std::max)(comboStep - 1, 0)));
}

/** @brief 属性名ごとの追加命中演出を出す（近接・固有技で共通） */
void WeaponCombatEffects::EmitElementalHitEffect(const std::string& element, const Vector4& color, const Vector3& enemyPos, float scale) {
    const float stepScale = scale * (1.0f + CombatTune().elementEscalationScaleGain * hitEscalation_->Ratio());
    if (const IElementEffect* effect = IElementEffect::Find(element)) {
        effect->EmitHit(ElementContext(), enemyPos, color, stepScale);
    }
}

/** @brief UpdateStyleTechniqueParticles()の下請け 格闘コンボヒット時の斬撃・属性パーティクルを発生させる */
void WeaponCombatEffects::EmitComboHitParticles(const Vector3& ppos) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    if (!player_->JustComboHit()) {
        return;
    }
    const MeleeAttackDef* attack = player_->GetActiveMeleeAttack();
    if (attack && attack->landingRadius > 0.0f) {
        const HitEffectPlayer fx(pm_, shaker_, &rng_);
        fx.Ring("slam_technique", ppos, { .speed = attack->landingRadius });
        return;
    }
    // 連続突きは手数が多いので、ふつうの斬線と弾けは出さず、穂先の残像だけを重ねる
    if (player_->JustComboFlurryHit() && !(attack && attack->airControlled)) {
        EmitFlurryStreaks(ppos);
        return;
    }
    auto* wm = WeaponManager::GetInstance();
    const HitEffectPlayer fx(pm_, shaker_, &rng_);

    // 段が進むほど大きな斬線をスタイル色で出して締めの段では輪も出す
    const int step = player_->GetComboStep();
    const float dir = player_->GetLastDirX();
    const auto& styleColor = wm->GetList()[wm->GetIndex()].styleColor;
    const Vector3 styleRgb = { styleColor[0], styleColor[1], styleColor[2] };
    // 斬線の形は武器ごとのレシピ（combo_step_<hitStyle>）があればそれを使う
    const std::string hitStyle = wm->HasEquippedWeapon() ? wm->GetCurrent().hitStyle : std::string();
    const std::string styledSlash = "combo_step_" + hitStyle;
    const bool hasStyledSlash = !hitStyle.empty() && HitEffectLibrary::GetInstance()->Has("slashes", styledSlash);
    fx.Slash(hasStyledSlash ? styledSlash : "combo_step", ppos, dir,
        { .scale = 1.0f + static_cast<float>(step - 1) * visuals.comboSlashGrowthPerStep, .tint = styleRgb });
    if (step == visuals.comboFinisherStep) {
        fx.Ring("combo_step_finisher", ppos, { .tint = styleRgb });
    }

    // 属性演出はConfig/weapons.jsonの共通プリセットから生成する
    // 武器追加時にシーン側へtype分岐を増やさず色と密度を調整できるようにする
    const WeaponData& weapon = wm->GetCurrent();
    const Vector4 effectColor = ColorFromArray(weapon.effectColor);
    for (int i = 0; i < weapon.effectBurstCount; ++i) {
        const float spread = static_cast<float>((i % visuals.burstColumns) - visuals.burstCenterColumn) * visuals.burstSpreadZ;
        const Vector3 velocity = { dir * (visuals.burstSpeedBase + i * visuals.burstSpeedStep), visuals.burstRiseBase + (i % visuals.burstRiseSteps) * visuals.burstRiseStep, spread };
        fx.Particle("weapon_burst", ppos, { .color = effectColor, .velocity = velocity });
    }
    if (weapon.effectRingRadius > 0.0f) {
        fx.Ring("weapon_effect", ppos, { .speed = weapon.effectRingRadius, .color = effectColor, .extraCount = weapon.effectBurstCount });
    }

    // 持ち替え直後の一撃は輪と揺れで強調する
    if (player_->JustWeaponSwitchHit()) {
        fx.Ring("weapon_switch", ppos, { .tint = styleRgb });
        if (allowFeedback_) {
            fx.Impact("weapon_switch");
        }
    }
    // 段が進むほど揺れを大きくする
    if (allowFeedback_) {
        fx.Impact("combo_step", { .scale = static_cast<float>(step) });
    }
}

/** @brief 連続突きの1回ごとに、前へ伸びる穂先の残像を高さを変えて出す（重なって穂先の壁に見える） */
void WeaponCombatEffects::EmitFlurryStreaks(const Vector3& ppos) {
    const auto* wm = WeaponManager::GetInstance();
    const float dir = player_->GetLastDirX();
    // 武器の色を白へ寄せて、細く鋭い光にする
    const Vector4 base = wm->HasEquippedWeapon() ? ColorFromArray(wm->GetCurrent().effectColor) : Vector4 { 1.0f, 1.0f, 1.0f, 1.0f };
    const Vector4 color = { base.x + (1.0f - base.x) * kFlurryStreakWhiten, base.y + (1.0f - base.y) * kFlurryStreakWhiten,
        base.z + (1.0f - base.z) * kFlurryStreakWhiten, 1.0f };
    std::uniform_real_distribution<float> heightDist(kFlurryStreakHeightMin, kFlurryStreakHeightMax);
    std::uniform_real_distribution<float> reachDist(kFlurryStreakReachMin, kFlurryStreakReachMax);
    std::uniform_real_distribution<float> slopeDist(-kFlurryStreakSlope, kFlurryStreakSlope);
    const Vector3& cam = camera_->GetTranslate();
    for (int i = 0; i < kFlurryStreaksPerHit; ++i) {
        const float y = ppos.y + heightDist(rng_);
        const Vector2 start = { ppos.x + dir * kFlurryStreakStartX, y };
        const Vector2 end = { ppos.x + dir * reachDist(rng_), y + slopeDist(rng_) };
        sceneShared::SpawnSlashMarkWorld(start, end, cam.x, cam.y, color, kFlurryStreakThickness, kFlurryStreakSeconds);
    }
}

/** @brief 近接が当たった時の武器ごとの演出と音 */
void WeaponCombatEffects::EmitWeaponStyleHit(const Vector3& position, bool finisher) {
    const auto* wm = WeaponManager::GetInstance();
    const std::string hitStyle = wm->HasEquippedWeapon() ? wm->GetCurrent().hitStyle : std::string();
    if (allowFeedback_) {
        gameSounds::PlayStyled(finisher ? "meleeFinisher" : "meleeHit", hitStyle);
    }
    if (finisher) {
        EmitComboFinisherAccent(position);
    }
    if (hitStyle.empty()) {
        return;
    }
    // 書いてあるレシピだけを出す（武器ごとに、輪・火花・きらめき・揺れ・画面の閃光のどれを使うかが違う）
    const auto* library = HitEffectLibrary::GetInstance();
    const HitEffectPlayer fx(pm_, shaker_, &rng_);
    const std::string name = std::string(finisher ? "weapon_finisher_" : "weapon_hit_") + hitStyle;
    if (library->Has("rings", name)) {
        fx.Ring(name, position);
    }
    if (library->Has("sparks", name)) {
        fx.Sparks(name, position);
    }
    if (library->Has("stars", name)) {
        fx.Star(name, position);
    }
    if (allowFeedback_ && library->Has("impacts", name)) {
        fx.Impact(name);
    }
    if (allowFeedback_ && library->Has("flashes", name)) {
        fx.Flash(name);
    }
}

/** @brief コンボの締めが当たった瞬間に、足元から床を這って広がる衝撃と、武器の色の残り火を出す（画面を光らせずに重さを出す） */
void WeaponCombatEffects::EmitComboFinisherAccent(const Vector3& position) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    const HitEffectPlayer fx(pm_, shaker_, &rng_);
    // 地上で当てた時だけ、当てた敵の真下（プレイヤーの足元の高さ）から左右へ砂ぼこりの波を走らせる
    if (player_->IsOnGround()) {
        const Vector3 ground = { position.x, player_->GetPosition().y, position.z };
        fx.Sparks("finisher_ground_wave", ground);
        fx.Sparks("finisher_ground_puff", ground);
    }
    // 武器の色の小さな火の粉を、当てた所の周りからゆっくり立ちのぼらせる
    const auto* wm = WeaponManager::GetInstance();
    EffectStyle emberStyle;
    if (wm->HasEquippedWeapon()) {
        emberStyle.tint = ColorRgb(wm->GetCurrent().effectColor);
    }
    std::uniform_real_distribution<float> offset(-visuals.finisherEmberSpread, visuals.finisherEmberSpread);
    std::uniform_real_distribution<float> rise(visuals.finisherEmberRiseMin, visuals.finisherEmberRiseMax);
    std::uniform_real_distribution<float> drift(-visuals.finisherEmberDriftX, visuals.finisherEmberDriftX);
    for (int i = 0; i < visuals.finisherEmberCount; ++i) {
        emberStyle.velocity = Vector3 { drift(rng_), rise(rng_), 0.0f };
        fx.Particle("finisher_ember", { position.x + offset(rng_), position.y + offset(rng_), position.z }, emberStyle);
    }
}

/** @brief UpdateStyleTechniqueParticles()の下請け 武器固有技（ダガー以外）発動時に技ごとの見た目を出す */
void WeaponCombatEffects::EmitWeaponSkillCastParticles(const Vector3& ppos) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    // 固有技は発動モーションに合わせた見た目をここで技ごとに出す（命中時の共通バーストはApplyWeaponSkillStyleHit側）
    // 演出の色は今持っている武器の色に合わせる
    const auto* wm = WeaponManager::GetInstance();
    const WeaponData& weapon = wm->GetCurrent();
    const Vector4 color = ColorFromArray(weapon.effectColor);
    const HitEffectPlayer fx(pm_, shaker_, &rng_);
    // 衝撃は足元ではなく胸の高さから出す
    const Vector3 chest = { ppos.x, ppos.y + visuals.chestHeight, ppos.z };

    if (player_->IsSkillSequenceActive() && player_->JustComboHit()) {
        // 固有技の連撃: 段ごとに向きを変えた斬線を重ね、回転斬りの段は輪を広げる、締めは大きな一閃で打ち飛ばしを見せる
        const MeleeAttackDef* step = player_->GetActiveMeleeAttack();
        // 締めの段は大きな衝撃だけを出す
        if (step != nullptr && step->finisher) {
            EmitWeaponSkillImpact(chest, color, true);
        } else {
            // 段の番号ぶん斬線の角度をずらして同じ向きが重ならないようにする
            const float angle = static_cast<float>(player_->GetComboStep()) * visuals.sequenceSlashAngleStep;
            fx.Slash("skill_sequence", ppos, 0.0f, { .angle = angle, .color = color });
            // 体を回す段だけ輪を足す
            if (step != nullptr && step->bodyTurns != 0.0f) {
                fx.Ring("skill_sequence_turn", ppos, { .color = color });
            }
        }
    }

    // このフレームに出た固有技の、表に書かれた演出（衝撃・輪・左右の斬線・軌跡）を出す
    for (const SkillCastEffect& cast : kSkillCastEffects) {
        // このフレームに発動していない技は飛ばす
        if (!((*player_).*cast.happened)()) {
            continue;
        }
        // 表で指定された演出だけを出す（空欄の項目は出さない）
        if (cast.impact) {
            EmitWeaponSkillImpact(chest, color, false);
        }
        if (cast.ring) {
            fx.Ring(cast.ring, ppos, { .color = color });
        }
        // 斬線は左右対称に2本出す
        if (cast.slash) {
            fx.Slash(cast.slash, ppos, 1.0f, { .color = color });
            fx.Slash(cast.slash, ppos, -1.0f, { .color = color });
        }
        if (cast.trail) {
            fx.Trail(cast.trail, ppos, color);
        }
    }
}

/** @brief 固有技が決まった瞬間の共通演出（閃光・停止・揺れ・刃の明滅・大きな弾け）を当たり外れに関係なく出す */
void WeaponCombatEffects::EmitWeaponSkillImpact(const Vector3& center, const Vector4& color, bool slashLine) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    const HitEffectPlayer fx(pm_, shaker_, &rng_);
    if (allowFeedback_) {
        fx.Flash("skill_impact", { .tint = ColorRgb(color) });
        fx.Impact("skill_impact");
    }
    bladeFlash_.Emit(center, visuals.bladeCount, visuals.bladeRadius, visuals.bladeSpeedMin, visuals.bladeSpeedMax);

    fx.Particle("skill_impact_core", center);
    fx.Star("skill_impact_core", center);
    fx.Star("skill_impact", center, { .color = color });
    fx.Ring("skill_impact_white", center);
    fx.Ring("skill_impact_color", center, { .color = color });
    fx.Sparks("skill_impact", center, { .color = color });

    if (slashLine) {
        // 突進の跡を丸ごと一閃で覆う
        const Vector3& cam = camera_->GetTranslate();
        sceneShared::SpawnSlashMarkWorld({ center.x - visuals.slashLineHalfLength, center.y },
            { center.x + visuals.slashLineHalfLength, center.y },
            cam.x, cam.y, visuals.slashLineColor, visuals.slashLineThickness, visuals.slashLineSeconds);
    }
}

/** @brief 近接コンボのモーション中、装備武器の色で手元にトレイル残像を発生させ続ける */
void WeaponCombatEffects::UpdateWeaponTrail(int rank) {
    // 近接コンボのモーション中、装備武器の手元に色付きの残像を撒いて振りの軌跡を見せる
    const auto* wm = WeaponManager::GetInstance();
    if (!wm->HasEquippedWeapon()) {
        return;
    }
    const WeaponData& weapon = wm->GetCurrent();
    const Vector4 color = ColorFromArray(weapon.effectColor);
    const Vector3 weaponPos = player_->GetActiveWeaponWorldPosition();
    // 合体している間は、構えている時も振っている時も相棒の属性を武器にまとわせる
    if (const WeaponData* partner = wm->GetCurrentFusionPartner()) {
        const Vector4 partnerColor = ColorFromArray(partner->effectColor);
        if (const IElementEffect* partnerEffect = IElementEffect::Find(partner->element)) {
            partnerEffect->EmitIdle(ElementContext(), weaponPos, partnerColor);
        }
        if (player_->IsMeleeAttacking()) {
            EmitWeaponElementAura(partner->element, partnerColor, weaponPos);
        }
    }
    if (!player_->IsMeleeAttacking()) {
        // 攻撃していない間は、覚醒中かスタイルランクが高い時だけ刃に属性をまとわせる（炎の剣なら刃が燃え続ける）
        if (!ShouldEmitIdleAura(rank)) {
            return;
        }
        if (const IElementEffect* effect = IElementEffect::Find(weapon.element)) {
            effect->EmitIdle(ElementContext(), weaponPos, color);
        }
        return;
    }
    const HitEffectPlayer fx(pm_, shaker_, &rng_);
    fx.Trail("weapon_swing", weaponPos, color);
    EmitWeaponElementAura(weapon.element, color, weaponPos);
}

/** @brief 近接モーション中、武器の先から属性ごとの粒子を零す（火の粉・水滴・冷気など） */
void WeaponCombatEffects::EmitWeaponElementAura(const std::string& element, const Vector4& color, const Vector3& weaponPos) {
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    // 毎フレーム1〜2粒だけ零して振りの軌跡に属性の手触りを添える（命中演出の邪魔をしない量に抑える）
    std::uniform_real_distribution<float> jitterD(-visuals.auraJitter, visuals.auraJitter);
    const IElementEffect* effect = IElementEffect::Find(element);
    if (effect == nullptr) {
        return;
    }
    const Vector3 pos = { weaponPos.x + jitterD(rng_), weaponPos.y + jitterD(rng_), weaponPos.z };
    effect->EmitAura(ElementContext(), pos, color);
}

/** @brief 属性エフェクトに渡す粒子の発生先・乱数・プレイヤーの向き・刃の位置をまとめる */
ElementEffectContext WeaponCombatEffects::ElementContext() {
    ElementEffectContext ctx { *pm_, rng_, player_->GetLastDirX() };
    ctx.hasBlade = comboFeel_->GetBladeWorld(*player_, ctx.bladeBase, ctx.bladeTip);
    return ctx;
}

/** @brief 攻撃していない間に武器へ属性をまとわせるか（覚醒中か、スタイルランクが高い時に確率で） */
bool WeaponCombatEffects::ShouldEmitIdleAura(int rank) {
    if (player_->IsAwakened()) {
        return true;
    }
    // ランクが高い時は毎フレームではなく確率で出して覚醒中より控えめにまとわせる
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    if (rank < visuals.idleAuraMinRank) {
        return false;
    }
    std::uniform_real_distribution<float> chanceD(0.0f, 1.0f);
    return chanceD(rng_) < visuals.idleAuraRankChance;
}

/** @brief 道中の敵への命中位置に武器と属性の演出を重ねる */
void WeaponCombatEffects::EmitWeaponEnemyHitEffects(const Vector3& enemyPos, const WeaponEnemyHit& hit) {
    const auto* wm = WeaponManager::GetInstance();
    // 命中の火花は武器の色と大きさで出して疲労している武器では色と強さを落とす
    Vector4 hitColor = wm->HasEquippedWeapon()
        ? ColorFromArray(wm->GetCurrent().effectColor)
        : HitEffectLibrary::GetInstance()->Color("unarmed_hit");
    const int extraBurstCount = wm->HasEquippedWeapon() ? wm->GetCurrent().effectBurstCount : 0;
    const float ringRadius = wm->HasEquippedWeapon() ? wm->GetCurrent().effectRingRadius : 0.0f;
    float hitStrength = hit.skill ? CombatTune().weaponEnemySkillHitStrength : 1.0f;
    const Vector4 elementColor = hitColor;
    WeaponFatigueTracker::ApplyToHitEffect(hit.fatigueMult, hitColor, hitStrength);
    EmitEnemyHitEffect(enemyPos, hitColor, hitStrength, extraBurstCount, ringRadius);
    if (hit.melee || hit.skill) {
        EmitWeaponStyleHit(enemyPos, hit.comboFinisher || hit.skill);
    }
    if (hit.melee) {
        comboFeel_->OnMeleeHit(hit.attack, hit.comboFinisher, enemyPos, elementColor, player_->GetLastDirX(), camera_, allowFeedback_);
    }
    // 何で当てたかごとの属性演出（上の行から順に見て、当てはまった1つだけを出す）
    /** @brief 命中の種類ごとに適用する属性演出の規則 */
    struct ElementalHitRule {
        bool (*applies)(const WeaponEnemyHit&);
        void (*emit)(WeaponCombatEffects&, const Vector3& position, const Vector4& weaponColor);
    };
    static constexpr ElementalHitRule kElementalHitRules[] = {
        { [](const WeaponEnemyHit& h) {
            return h.skill;
        },
            [](WeaponCombatEffects& scene, const Vector3& position, const Vector4& weaponColor) {
                scene.EmitElementalHitEffect(WeaponManager::GetInstance()->GetCurrent().element, weaponColor, position, CombatTune().skillElementScale);
            } },
        { [](const WeaponEnemyHit& h) {
            return h.melee;
        },
            [](WeaponCombatEffects& scene, const Vector3& position, const Vector4&) {
                scene.EmitElementalHitEffect(WeaponManager::GetInstance()->GetCurrent(), position, scene.player_->GetComboStep());
            } },
    };
    // 効きが落ちた武器では属性演出を出さない
    if (hit.fatigueMult >= 1.0f) {
        for (const ElementalHitRule& rule : kElementalHitRules) {
            if (rule.applies(hit)) {
                rule.emit(*this, enemyPos, elementColor);
                break;
            }
        }
    }

}

/** @brief 撃破位置に共通の破片と敵種別の粒子を出す */
void WeaponCombatEffects::EmitDefeat(const Vector3& pos, const std::string& kind) {
    const HitEffectPlayer fx(pm_, shaker_, &rng_);
    fx.Sparks("defeat_shards", pos);
    fx.Star("defeat", pos);
    fx.Ring("defeat", pos);
    fx.Ring("defeat_orb", pos);
    fx.Sparks("defeat", pos);
    // 敵の種類ごとのGPUパーティクル（スライムは粘液が飛び散り、骸骨は魂が抜けて昇る など）
    EnemyEffectLibrary::EmitDefeat({ pm_, &rng_ }, kind, pos);
}
/** @brief 段の長さに合わせて被弾硬直を決める */
float WeaponCombatEffects::MeleeHitstunSeconds(const MeleeAttackDef* attack) {
    return attack != nullptr ? attack->duration + CombatTune().hitstunPadding : CombatTune().defaultHitstunSeconds;
}

/** @brief 武器の段に合わせて吹き飛びとのけぞりを与える */
void WeaponCombatEffects::ApplyReaction(EnemyEntity& enemy, const WeaponEnemyHit& hit, bool skillSequence) {
    const auto* wm = WeaponManager::GetInstance();
    const Vector3 playerPos = player_->GetPosition();
    const float knockbackMult = (wm->HasEquippedWeapon()
                                    ? wm->GetCurrent().knockbackMult
                                    : 1.0f)
        * player_->GetAwakenedKnockbackMult() * CombatTune().knockbackScale
        * (hit.extraHit ? MeleeExtraHitKnockScale(player_->JustComboFlurryHit(), CombatTune().awakenExtraHitKnockScale) : 1.0f);
    // 吹き飛び: 固有技の連続技の締めは倒して場外まで飛ばしてそれ以外は段ごとの高さで押し出す
    // （生きたまま壁の向こうへ落ちると部屋の残りの敵に数えられて扉が開かない）
    const float knockY = (hit.skill ? CombatTune().skillKnockY : (hit.attack != nullptr ? hit.attack->knockY : CombatTune().defaultKnockY)) * knockbackMult;
    if (skillSequence && hit.attack != nullptr && hit.attack->finisher) {
        enemy.TakeDamage(enemy.GetHp());
        enemy.ApplyHomeRun(player_->GetLastDirX());
    } else {
        // 手前へ引き寄せる段（鎌の刈り込みなど）は押し出す向きを反転する
        const float knockSign = hit.melee ? MeleeKnockDirSign(hit.attack) : 1.0f;
        const float knockXScale = hit.melee ? CombatTune().meleeKnockXScale : 1.0f;
        if (hit.melee && hit.attack && hit.attack->airControlled && knockY < float{} && !enemy.IsDefeated() && enemy.IsLaunched()) {
            enemy.Launch(knockY);
        }
        enemy.ApplyComboReaction(player_->GetLastDirX() * knockSign * knockbackMult * knockXScale, knockY,
            player_->JustWeaponSwitchHit() || (hit.melee && hit.attack && hit.attack->airSweepRadius > 0.0f), playerPos.x, hit.blowAway);
    }
    // のけぞり: 近接は段ごとの長さ、固有技は調整値の長さ
    if (hit.melee) {
        enemy.ApplyHitstun(MeleeHitstunSeconds(hit.attack), true);
    } else {
        enemy.ApplyHitstun(CombatTune().skillHitstunSeconds, true);
    }
    // 武器によっては当てた敵の動きを遅くする
    const float slowSeconds = wm->HasEquippedWeapon() ? WeaponHitSlowSeconds(wm->GetCurrent().type) : 0.0f;
    if (slowSeconds > 0.0f) {
        enemy.ApplySlow(slowSeconds);
    }
}
} // namespace engine::game
