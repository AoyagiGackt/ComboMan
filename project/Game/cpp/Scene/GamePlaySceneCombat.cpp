/**
 * @file GamePlaySceneCombat.cpp
 * @brief GamePlaySceneの戦闘関連更新処理（近接コンボ・武器付き敵・ギミック・被弾・スタイル演出）を実装するファイル
 * @note GamePlaySceneの戦闘の更新だけをGamePlayScene.cppから分けて置いている（クラスはGamePlaySceneのまま）
 */
#include "GamePlayScene.h"
#include "CombatRanges.h"
#include "WeaponFatigueTracker.h"
#include "ScreenBanner.h"
#include "FinalBossBattle.h"
#include "HitEscalation.h"
#include "ComboFeelDirector.h"
#include "StyleMeter.h"
#include "FeelTier.h"
#include "EngineContext.h"
#include "CombatDepth.h"
#include "GameActions.h"
#include "TestCoverage.h"

#include "EnemyEffectLibrary.h"
#include "AudioBridge.h"
#include "CombatTuning.h"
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
#include "ParticleFieldLibrary.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <random>
using namespace engine::graphics;

// スタイルゲージ・覚醒ゲージ・ヒット判定範囲の調整値はResources/Config/combat_tuning.json（CombatTuning）で持つ
namespace engine::game {

namespace {
constexpr const char* kBossEffectKind = "Boss"; // ステージボスのやられの演出の種類（enemy_effects.jsonの名前）
constexpr int kTechniqueIdStride = 16; // 近接の技IDは 武器種 * これ + 段（段数がこれを超えない前提）
constexpr int kSkillTechniqueIdBase = 1000; // 近接段のIDと重ならないよう固有技に割り当てる番号の起点




/** @brief 近接ヒット時の武器固有効果に渡す対象 */
struct WeaponHitBonusContext {
    EnemyEntity& target; ///< 今回殴った敵
    int comboStep; ///< 現在のコンボ段
    const std::vector<EnemyEntity*>& weaponEnemies; ///< 連鎖の対象になりうる武器持ちの敵
    float chainRange; ///< 連鎖が届く横距離
};

/** @brief 近接ヒット時に武器ごとに乗る追加効果 */
class WeaponHitBonus {
public:
    /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
    virtual ~WeaponHitBonus() = default;
    /** @brief 追加効果の無い武器では何もしない */
    virtual void Apply(const WeaponHitBonusContext&) const { }
    /** @brief 武器種に対応する追加効果を取得する */
    static const WeaponHitBonus& For(WeaponType type);
};

/** @brief 剣: コンボ後半で追加ダメージ */
class SwordHitBonus final : public WeaponHitBonus {
public:
    /** @brief 剣: コンボ後半の段なら追加ダメージを与える */
    void Apply(const WeaponHitBonusContext& ctx) const override {
        if (ctx.comboStep >= CombatTune().swordBonusStartStep) {
            ctx.target.TakeDamage(CombatTune().swordBonusDamage);
        }
    }
};

/** @brief 短剣: 行動速度を落とす */
class DaggerHitBonus final : public WeaponHitBonus {
public:
    /** @brief 短剣: 当てた敵の行動速度を落とす */
    void Apply(const WeaponHitBonusContext& ctx) const override {
        ctx.target.ApplySlow(CombatTune().daggerSlowSeconds);
    }
};

/** @brief 槍: 周囲の武器持ちの敵へ連鎖する */
class SpearHitBonus final : public WeaponHitBonus {
public:
    /** @brief 槍: 周りの武器を持った敵へダメージを連鎖させる */
    void Apply(const WeaponHitBonusContext& ctx) const override {
        const float targetX = ctx.target.GetPosition().x;
        for (EnemyEntity* enemy : ctx.weaponEnemies) {
            if (!enemy->IsDefeated() && std::abs(enemy->GetPosition().x - targetX) < ctx.chainRange) {
                enemy->TakeDamage(CombatTune().spearChainDamage);
            }
        }
    }
};

/** @brief 武器種に対応する追加効果を取得する */
const WeaponHitBonus& WeaponHitBonus::For(WeaponType type) {
    static const SwordHitBonus kSword {};
    static const DaggerHitBonus kDagger {};
    static const SpearHitBonus kSpear {};
    static const WeaponHitBonus kNone {};
    // WeaponTypeの並び順、ヒット時の追加効果が無い武器はkNone
    static const std::array<const WeaponHitBonus*, kWeaponTypeCount> kBonuses = {
        &kSword, // Sword
        &kSpear, // Spear
        &kNone, // Hammer
        &kDagger, // Dagger
        &kNone, // Ball
        &kNone, // Greatsword
        &kNone, // Scythe
        &kNone, // Axe
    };
    const size_t index = static_cast<size_t>(type);
    return index < kBonuses.size() ? *kBonuses[index] : kNone;
}
} // namespace

/** @brief UpdateStyleAndUI()の下請け 敵の当たり判定AABBを現在位置から算出する */
AABB GamePlayScene::GetEnemyHitBox() const {
    return enemy_ ? EnemyHitBoxAt(enemy_->GetPosition()) : AABB {};
}

/** @brief 空中の近接判定を上下と左右に広げる（高さが合わずに空振りするのを減らす） */
void GamePlayScene::WidenAirMeleeRange(AABB& range, const Vector3& center, float halfHeight, float widthPadding) {
    combatRanges::WidenAirMeleeRange(range, center, halfHeight, widthPadding);
}

/** @brief 固有技の判定範囲（プレイヤーを中心にした横長の箱）を返す */
AABB GamePlayScene::SkillRangeAround(const Vector3& center, float radius) {
    return combatRanges::SkillRangeAround(center, radius);
}

/** @brief 敵の当たり判定AABBを指定位置から算出する（ボス・道中の敵で共通の大きさ） */
AABB GamePlayScene::EnemyHitBoxAt(const Vector3& position) {
    return combatRanges::EnemyHitBoxAt(position);
}

/** @brief ひるんでいるボスだけを吹き飛ばして硬直させる（ひるんでいなければ何もしない） */
void GamePlayScene::ApplyBossMeleeReaction(const MeleeAttackDef* attack, float knockbackMult, bool skillSequence, bool comboFinisher) {
    // ボスはふだん吹き飛ばずのけぞらない（ダメージだけ入れ、たまるとひるむ）、ひるんでいる間だけ普通の敵と同じ反応にする
    if (BossReactsToHits()) {
        if (skillSequence && attack != nullptr && attack->finisher) {
            enemy_->ApplyHomeRun(player_->GetLastDirX());
        } else {
            const float knockY = (attack ? attack->knockY : CombatTune().defaultKnockY) * knockbackMult;
            if (attack && attack->airControlled && knockY < float{} && !enemy_->IsDefeated() && enemy_->IsLaunched()) {
                enemy_->Launch(knockY);
            }
            enemy_->ApplyComboReaction(player_->GetLastDirX() * MeleeKnockDirSign(attack) * knockbackMult * CombatTune().meleeKnockXScale,
                knockY,
                player_->JustWeaponSwitchHit() || (attack && attack->airSweepRadius > 0.0f), player_->GetPosition().x, comboFinisher);
        }
        // ボスは長く拘束しすぎると一方的になるため、雑魚より硬直を短くする
        enemy_->ApplyHitstun(MeleeHitstunSeconds(attack) * CombatTune().bossHitstunScale, true);
    }
}

/** @brief ボスに近接が当たった時の演出と属性・合体の効果を出す（武器が疲れている間は弱め属性は出さない） */
void GamePlayScene::EmitBossMeleeHitEffects(const MeleeAttackDef* attack, const WeaponData& weapon, bool comboFinisher, float fatigueMult) {
    // 段が進むほど敵側の弾け方も大きくする（コンボの伸びを敵の見た目でも返す）
    float hitStrength = player_->JustWeaponSwitchHit()
        ? CombatTune().weaponSwitchHitStrength
        : 1.0f + static_cast<float>((std::max)(player_->GetComboStep() - 1, 0)) * CombatTune().comboStepHitStrengthGain;
    Vector4 hitColor = ColorFromArray(weapon.effectColor);
    WeaponFatigueTracker::ApplyToHitEffect(fatigueMult, hitColor, hitStrength);
    EmitEnemyHitEffect(enemy_->GetPosition(), hitColor, hitStrength,
        weapon.effectBurstCount, weapon.effectRingRadius);
    EmitWeaponStyleHit(enemy_->GetPosition(), comboFinisher);
    comboFeel_->OnMeleeHit(attack, comboFinisher, enemy_->GetPosition(), ColorFromArray(weapon.effectColor),
        player_->GetLastDirX(), camera_.get());
    // 属性の弾けは効きが落ちていない武器でだけ出す（持ち替えた瞬間に派手さが戻るのを見せる）
    if (fatigueMult >= 1.0f) {
        EmitElementalHitEffect(weapon, enemy_->GetPosition(), player_->GetComboStep());
        ApplyElementStatus(enemy_, weapon.element, ColorFromArray(weapon.effectColor));
    }
    ApplyFusionHit(enemy_, 1.0f);
}

/** @brief 段の締めか一定の連続数に届いた時だけ山の演出を重ねる */
void GamePlayScene::EmitComboPeakEffects(const WeaponData& weapon, bool comboFinisher, int chainHits) {
    // 段の締めと一定ヒット刻みを明確な山にして、連続攻撃の途中と成功時の手応えを分ける
    const bool chainMilestone = chainHits > 0 && (chainHits % CombatTune().comboMilestoneInterval) == 0;
    if (comboFinisher || chainMilestone) {
        const std::string recipe = comboFinisher ? "combo_finisher" : "combo_milestone";
        const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
        const Vector3 weaponRgb = ColorRgb(weapon.effectColor);
        fx.Flash(recipe, { .tint = weaponRgb });
        fx.Impact(recipe);
        fx.Ring(recipe, enemy_->GetPosition(), { .tint = weaponRgb });
        if (comboFinisher) {
            fx.Slash(recipe, enemy_->GetPosition(), player_->GetLastDirX(), { .tint = weaponRgb });
        }
    }
}

/** @brief 装備中の武器の追加効果をボスに当てる（連鎖は道中の武器持ちの敵へ届く） */
void GamePlayScene::ApplyBossWeaponHitBonus() {
    const auto* wm = WeaponManager::GetInstance();
    // 武器ごとの追加効果（周りの敵へ連鎖する等）を、道中の敵も候補にして当てる
    std::vector<EnemyEntity*> chainCandidates;
    chainCandidates.reserve(weaponEnemies_.size());
    for (const auto& entry : weaponEnemies_) {
        chainCandidates.push_back(entry.enemy);
    }
    WeaponHitBonus::For(wm->GetCurrent().type)
        .Apply({ *enemy_, player_->GetComboStep(), chainCandidates, CombatTune().chainSkillRange });
}

/** @brief UpdateStyleAndUI()の下請け 近接コンボのヒット判定とスタイル加点・属性追撃を処理する */
void GamePlayScene::ApplyMeleeComboStyleHit(const AABB& enemyAABB) {
    // 近接攻撃を受けるボスがいなければ、ダメージ処理を省く
    if (!enemy_) {
        return;
    }
    const auto* wm = WeaponManager::GetInstance();
    if (!(wm->HasEquippedWeapon() && player_->JustComboHit())) {
        return;
    }
    const Vector3& ppos = player_->GetPosition();
    const AABB meleeRange = combatRanges::MeleeRange(*player_, ppos, *wm);
    // 武器の届く範囲のうち、刃が実際に通った所だけを当たりにする
    const std::optional<AABB> bladeRange = NarrowMeleeRangeToBlade(meleeRange);
    if (!bladeRange || !Collision::CheckCollision(*bladeRange, enemyAABB)) {
        return;
    }
    // 自動テストの網羅のまとめに数える
    testCoverage::Cover("weapon", WeaponTypeName(wm->GetCurrent().type));
    AwardMeleeStyle();
    // ダメージ: 武器の威力 × 段の倍率 × 全体倍率（最低1）
    const MeleeAttackDef* attack = player_->GetActiveMeleeAttack();
    const WeaponData& weapon = wm->GetCurrent();
    const float damageMult = MeleeHitDamageMult(attack, player_->JustComboFlurryHit());
    const int damage = (std::max)(1,
        static_cast<int>(std::round(weapon.damage * damageMult / CombatTune().meleeDamageDivisor * CurrentDamageMult() * FusionDamageMult())));
    // 覚醒中の多段ヒットの2発目以降は、押し出し・止め・締め演出を軽くして刻みの速さを見せる
    const bool extraHit = player_->JustComboExtraHit();
    const float knockbackMult = weapon.knockbackMult * player_->GetAwakenedKnockbackMult() * CombatTune().knockbackScale
        * (extraHit ? MeleeExtraHitKnockScale(player_->JustComboFlurryHit(), CombatTune().awakenExtraHitKnockScale) : 1.0f);
    const bool comboFinisher = !extraHit && IsMeleeFinisher(weapon.type, attack, WeaponManager::GetInstance()->IsCurrentFused(), WeaponManager::GetInstance()->IsBossSlotSelected());
    // 固有技の連撃（剣舞など）は武器の疲労の対象外
    const bool skillSequence = player_->IsSkillSequenceActive();
    const int fatigueIndex = skillSequence ? -1 : WeaponFatigueTracker::HeldMeleeIndex();
    const float fatigueMult = weaponFatigue_->DamageMult(fatigueIndex);
    // 疲労ぶん弱めたダメージを与え、使った武器の疲労を溜める
    RecordBossMeleeHit(weapon.type);
    enemy_->TakeDamageScaled(static_cast<float>(damage) * fatigueMult);
    weaponFatigue_->RegisterHit(fatigueIndex, CombatTune().weaponFatiguePerHit);
    ApplyBossMeleeReaction(attack, knockbackMult, skillSequence, comboFinisher);
    const int chainHits = styleRankHud_->GetHitCount();

    EmitBossMeleeHitEffects(attack, weapon, comboFinisher, fatigueMult);

    // 段ごとのヒットストップとカメラ揺れ（多段ヒットの2発目以降は軽く）
    if (extraHit) {
        RequestMeleeHitStopAndShake(nullptr, false, feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopAwakenExtra));
    } else {
        RequestMeleeHitStopAndShake(attack, comboFinisher, feelTier::HitStopFrames(CombatTune().defaultFeel));
    }

    EmitComboPeakEffects(weapon, comboFinisher, chainHits);

    ApplyBossWeaponHitBonus();
}

/** @brief UpdateStyleAndUI()の下請け 武器固有技（SPACE）のヒット判定とスタイル加点を処理する */
void GamePlayScene::ApplyWeaponSkillStyleHit(const AABB& enemyAABB) {
    // 固有技の対象となるボスがいなければ、命中を成立させない
    if (!enemy_) {
        return;
    }
    if (!player_->JustWeaponSkillHit()) {
        return;
    }
    const auto* wm = WeaponManager::GetInstance();
    const Vector3& ppos = player_->GetPosition();
    const bool slam = player_->JustGreatswordSlam();
    const float radius = SkillRadiusFor(slam ? CombatTune().skillSlamRadius : CombatTune().skillDefaultRadius, slam);
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    if (slam && HasBossSlamTechnique()) {
        // 習得したボス技: 叩きつけの衝撃波を広げて見せる（判定半径の拡大と対応）
        fx.Ring("slam_technique", ppos, { .speed = radius });
    }
    if (!Collision::CheckCollision(SkillRangeAround(ppos, radius), enemyAABB)) {
        return;
    }
    // 自動テストの網羅のまとめに数える
    testCoverage::Cover("weapon", WeaponTypeName(wm->GetCurrent().type));
    AwardSkillStyle();
    // ダメージ: 叩きつけか通常の固有技かの固定値（ボス技を奪っていれば上乗せ）
    const int slamBonus = (slam && HasBossSlamTechnique()) ? GameRules::GetInstance()->Get().bossTechniqueBonusDamage : 0;
    const float rawDamage = static_cast<float>((slam ? CombatTune().bossSlamBaseDamage : CombatTune().bossSkillBaseDamage) + slamBonus);
    RecordBossMeleeHit(wm->GetCurrent().type);
    enemy_->TakeDamage((std::max)(1, static_cast<int>(std::round(rawDamage * CurrentDamageMult() * FusionDamageMult()))));
    if (BossReactsToHits()) {
        enemy_->ApplyHitstun(CombatTune().skillHitstunSeconds, true);
        enemy_->ApplyComboReaction(player_->GetLastDirX() * wm->GetCurrent().knockbackMult, CombatTune().skillKnockY,
            false, ppos.x, true);
    }

    // 固有技は通常段より大きく弾けさせる（叩きつけはさらに大きく）
    const WeaponData& weapon = wm->GetCurrent();
    EmitEnemyHitEffect(enemy_->GetPosition(), ColorFromArray(weapon.effectColor),
        slam ? CombatTune().slamHitStrength : CombatTune().skillHitStrength,
        weapon.effectBurstCount, weapon.effectRingRadius);
    EmitWeaponStyleHit(enemy_->GetPosition(), true);
    EmitElementalHitEffect(weapon.element, ColorFromArray(weapon.effectColor), enemy_->GetPosition(), CombatTune().skillElementScale);
    ApplyElementStatus(enemy_, weapon.element, ColorFromArray(weapon.effectColor));
    ApplyFusionHit(enemy_, CombatTune().skillElementScale);

    // 固有技は通常コンボより一段大きいヒットストップ・カメラ揺れにする（叩きつけはさらに大きく）
    fx.Impact(slam ? "skill_slam" : "skill");
}

/** @brief 覚醒中の武器倍率とジャスト回避直後の強化窓を合わせた、現在の攻撃ダメージ倍率 */
float GamePlayScene::CurrentDamageMult() const {
    const float dodgeBonus = player_->IsJustDodgeWindowActive() ? CombatTune().justDodgeDamageMult : 1.0f;
    return player_->GetAwakenedDamageMult() * dodgeBonus;
}

/** @brief 固有技の判定半径を返す（覚醒中の武器倍率と、習得済みボス技による叩きつけ強化を含む） */
float GamePlayScene::SkillRadiusFor(float baseRadius, bool slam) const {
    return combatRanges::SkillRadiusFor(*player_, baseRadius, slam);
}

/** @brief 近接ヒットで敵に与える被弾硬直の秒数（次の段が出るまで拘束できる長さ） */
float GamePlayScene::MeleeHitstunSeconds(const MeleeAttackDef* attack) const {
    return WeaponCombatEffects::MeleeHitstunSeconds(attack);
}

/** @brief 近接ヒットのヒットストップとカメラ揺れを要求する（止めは段の手応え、揺れは締めだけ大きく） */
void GamePlayScene::RequestMeleeHitStopAndShake(const MeleeAttackDef* attack, bool finisher, int defaultFrames) {
    // 止めは段に書いた手応えの段のまま（締めの重さも武器ごとの段で決まる）、揺れは途中の段を控えめにして締めで山を作る
    const int hitStopFrames = attack != nullptr
        ? (attack->launcher ? feelTier::HitStopFrames(HitEffectLibrary::GetInstance()->SceneParticles().hitStopLaunch)
                            : feelTier::HitStopFrames(attack->hitFeel))
        : defaultFrames;
    engine::Services().time->RequestHitStop(hitStopFrames);
    const float frames = static_cast<float>(hitStopFrames);
    cameraShaker_.Request((finisher ? CombatTune().finisherShakePerFrame : CombatTune().midStepShakePerFrame) * frames,
        CombatTune().hitShakeDurationBase + CombatTune().hitShakeDurationPerFrame * frames);
}

/** @brief 叩きつけ系固有技が習得済みボス技で強化されているか */
bool GamePlayScene::HasBossSlamTechnique() const {
    return RunData::GetInstance()->HasBossTechnique(GameRules::GetInstance()->Get().bossTechnique);
}


/** @brief UpdateStyleAndUI()の下請け 覚醒乱舞ラッシュのヒット判定とスタイル加点を処理する */
void GamePlayScene::ApplyRampageStyleHit() {
    // 乱舞は相手に選んだ敵（いなければボス）に当てる
    EnemyEntity* const target = RampageTargetEnemy();
    if (target == nullptr || target->IsDefeated() || !player_->JustRampageHit()) {
        return;
    }
    const Vector3& ppos = player_->GetPosition();
    const AABB rushRange = combatRanges::RushRange(ppos);
    if (!Collision::CheckCollision(rushRange, EnemyHitBoxAt(target->GetPosition()))) {
        return;
    }
    // 乱舞スラッシュ 回数が増えるほど多くゲージが溜まる
    styleMeter_ = std::clamp(
        styleMeter_ + CombatTune().rampageBaseStyleGain + player_->GetJuggleCount() * CombatTune().rampageJuggleStyleGain, 0.0f, 1.0f);
    if (target == enemy_) {
        RecordBossMeleeHit(WeaponManager::GetInstance()->GetCurrent().type);
    }
    target->TakeDamage(CombatTune().rampageDamage);
    // 道中の敵は斬られている間は攻撃させない（ボスはひるんでいる間だけ）
    if (target != enemy_ || BossReactsToHits()) {
        target->ApplyHitstun(CombatTune().defaultHitstunSeconds, true);
    }
    styleRankHud_->RegisterHit("rampage", 1.0f);

    // 乱舞は手数が多いので控えめな弾けで1発ごとの命中を示す
    EmitEnemyHitEffect(target->GetPosition(), HitEffectLibrary::GetInstance()->Color("rampage_hit"), CombatTune().rampageHitStrength);
}

/** @brief 近接の一撃ぶんのスタイルを加える（ボスにも道中の敵にも共通） */
void GamePlayScene::AwardMeleeStyle() {
    const auto* wm = WeaponManager::GetInstance();
    // 同じ武器の同じ段を続けて当てた回数を数える（連打を減点するため）
    const int techniqueId = static_cast<int>(wm->GetCurrent().type) * kTechniqueIdStride
        + player_->GetComboStep();
    if (techniqueId == lastTechniqueId_) {
        repeatedTechniqueCount_++;
    } else {
        lastTechniqueId_ = techniqueId;
        repeatedTechniqueCount_ = 0;
    }
    // スタイル: 段が進むほど・持ち替え直後・空中ほど高く、同じ技の連打ほど低くする
    const float repeatPenalty = (std::min)(repeatedTechniqueCount_ * CombatTune().meleeRepeatPenaltyPerHit, CombatTune().meleeRepeatPenaltyCap);
    const float switchBonus = player_->JustWeaponSwitchHit() ? CombatTune().meleeWeaponSwitchBonus : 0.0f;
    // 足場に乗って空中から仕掛けたコンボは地上より評価を上げる（高い位置のブロックに戦闘上の意味を持たせる）
    const float airborneBonus = player_->IsOnGround() ? 0.0f : CombatTune().airborneHitStyleBonus;
    styleMeter_ = std::clamp(styleMeter_ + CombatTune().meleeBaseStyleGain
            + player_->GetComboStep() * CombatTune().meleeComboStepStyleGain + switchBonus + airborneBonus - repeatPenalty,
        0.0f, 1.0f);
    ChargeAwakenGaugeByStyle(CombatTune().meleeAwakenGaugeGain);
    // 右上のランク表示にも技の名前つきで登録する
    const MeleeAttackDef* attack = player_->GetActiveMeleeAttack();
    styleRankHud_->RegisterHit(attack != nullptr ? attack->id : "melee", 1.0f);
}

/** @brief 武器固有技の一撃ぶんのスタイルを加える（ボスにも道中の敵にも共通） */
void GamePlayScene::AwardSkillStyle() {
    const auto* wm = WeaponManager::GetInstance();
    // 前回と違う技なら多く、同じ技の繰り返しなら少なく加える
    const int techniqueId = kSkillTechniqueIdBase + static_cast<int>(wm->GetCurrent().type);
    const float varietyBonus = techniqueId == lastTechniqueId_ ? CombatTune().skillVarietyBonusRepeat : CombatTune().skillVarietyBonusFresh;
    lastTechniqueId_ = techniqueId;
    styleMeter_ = std::clamp(styleMeter_ + varietyBonus, 0.0f, 1.0f);
    ChargeAwakenGaugeByStyle(CombatTune().skillAwakenGaugeGain);
    styleRankHud_->RegisterHit("skill_" + std::to_string(static_cast<int>(wm->GetCurrent().type)), 1.0f);
}


/** @brief UpdateStyleAndUI()の下請け スタイルメーターの時間経過による減衰を処理する */
void GamePlayScene::DecayStyleMeter(float dt) {
    const float decayMult = RunData::GetInstance()->HasSkill(RunData::Skill::kStylePersist) ? CombatTune().stylePersistDecayMult : 1.0f;
    styleMeter_ = std::clamp(styleMeter_ - CombatTune().styleDecayRate * dt * decayMult, 0.0f, 1.0f);
    peakStyle_ = (std::max)(peakStyle_, styleMeter_);
}

/** @brief 現在のスタイルランクが高いほど多く覚醒ゲージを溜める（攻撃ヒット・ジャスト回避用） */
void GamePlayScene::ChargeAwakenGaugeByStyle(float amount) {
    const float rankMult = 1.0f + static_cast<float>(styleRankHud_->GetRankIndex()) * CombatTune().styleRankAwakenGaugeBonus;
    player_->ChargeAwakenGauge(amount * rankMult);
}

/** @brief UpdateStyleAndUI()の下請け 回避の連打ペナルティを処理する（ジャスト回避の加点はTryJustDodge側） */
void GamePlayScene::UpdateDodgeStyle() {
    // 回避そのものは加点しない、危険の無い場面での連打だけスタイルを削る（引きこもり回避の抑止）
    if (!player_->JustDodged()) {
        return;
    }
    const int spam = player_->GetDodgeSpamCount();
    const int startCount = CombatTune().dodgeSpamPenaltyStartCount;
    if (spam >= startCount) {
        styleMeter_ = std::clamp(styleMeter_ - CombatTune().dodgeSpamPenalty * static_cast<float>(spam - startCount + 1), 0.0f, 1.0f);
    }
}

/** @brief 敵の攻撃がプレイヤーに届いた瞬間、回避中ならジャスト回避として成立させる */
bool GamePlayScene::TryJustDodge(const Vector3& hitPos) {
    if (!player_->IsDodging()) {
        return false;
    }
    if (!player_->ConsumeJustDodge()) {
        return true; // 同じ回避の2発目以降は無効化だけ
    }
    // 自動テストの網羅のまとめに数える
    testCoverage::Cover("player_action", "just_dodge");
    styleMeter_ = std::clamp(styleMeter_ + CombatTune().justDodgeStyleGain, 0.0f, 1.0f);
    ChargeAwakenGaugeByStyle(CombatTune().justDodgeGaugeGain);
    player_->BeginJustDodgeWindow(CombatTune().justDodgeBonusSeconds); // 直後の攻撃を強化し回避を攻めの起点にする
    engine::Services().time->RequestHitStop(feelTier::HitStopFrames(CombatTune().justDodgeFeel));
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Impact("just_dodge");
    fx.Ring("just_dodge", hitPos);
    fx.Flash("just_dodge");
    SlowEnemiesAfterJustDodge();
    return true;
}

/** @brief 攻撃の命中判定・スタイル加点・UIを1フレーム進める */
void GamePlayScene::UpdateStyleAndUI(float dt) {
    if (dt <= 0.0f) {
        UpdateWeaponSlotHud();
        DrawStyleUI();
        return;
    }

    UpdateWeaponSlotHud();

    const AABB enemyAABB = GetEnemyHitBox();
    ApplyMeleeComboStyleHit(enemyAABB);
    ApplyWeaponSkillStyleHit(enemyAABB);
    ApplyRampageStyleHit();
    UpdateDodgeStyle();
    // フィニッシャースラッシュのダメージはUpdateFinisherSlashの本命ヒットで適用する
    DecayStyleMeter(dt);

    // 採点はstyleMeter_(0〜1)のまま、右上ランクの表示だけStyleMeterへ渡す
    styleRankHud_->SetNormalizedPoints(styleMeter_);
    styleRankHud_->Update(dt);

    DrawStyleUI();
}

// ══════════════════════════════════════════════════════
// パーティクルとヒット演出
// ══════════════════════════════════════════════════════

/** @brief 命中演出の段階を時間で戻して土煙・接触や敵攻撃の当たり・技の粒子などを更新する（時間が止まっているフレームは何もしない） */
void GamePlayScene::UpdateParticles(float dt) {
    if (dt <= 0.0f) {
        return;
    }

    hitEscalation_->Update(dt);

    UpdateLandingAndJumpDustParticles();
    UpdateGhostTrail(dt);
    // 大剣の投げ回転斬りの渦: 敵と同じように、まわりの粒も渦を巻いて吸い込まれる
    if (player_->IsGreatswordSpinning()) {
        ParticleFieldLibrary::Emit(pm_, "greatsword_vortex", player_->GetGreatswordThrowPos());
    }
    // 敵の時間の通り道が止まっている間（斬った後の間）は、敵の攻撃とボスの技も進めない（体だけ止まって技が進むと食い違う）
    const bool enemiesStopped = engine::Services().time->IsChannelStopped(timeChannel::kEnemies);
    if (!enemiesStopped) {
        UpdateEnemyAttackOnPlayer(dt);
    }
    // ラスボスは体当たりと叩きつけの代わりに自分の技で攻める
    if (!finalBoss_->IsActive() && !enemiesStopped) {
        UpdatePlayerEnemyContactHit(dt);
        UpdateStageBoss(dt);
        UpdateBossSlamAttack(dt);
        // ドラゴンが火を吐く・コウモリが急降下するなど、モンスターごとの動き
        UpdateMonsterTraits(dt);
        UpdateEnemyBombCarry(dt);
    }
    UpdateStyleTechniqueParticles(dt);
    // 属性で敵に残った状態（燃焼・凍結など）と、手に入れた武器の名前の表示を進める
    UpdateElementStatuses(dt);
    banner_->Update(dt);

    // 倒した瞬間の演出と、HUDのフィニッシュ!（コンボの締めではなく、倒した時だけ出す）
    auto emitDefeat = [this](const Vector3& pos, const std::string& kind) {
        styleRankHud_->RegisterFinisher();
        // 倒した瞬間だけ時間を少しゆっくりにして、とどめの手応えを残す（ラスボスは専用の撃破演出に任せる）
        if (!finalBoss_->IsActive()) {
            const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
            engine::Services().time->RequestSlowMotion(visuals.defeatSlowSeconds, visuals.defeatSlowScale);
        }
        testCoverage::Cover("enemy_defeat", kind);
        WeaponEffects().EmitDefeat(pos, kind);
    };
    if (enemy_ && enemy_->IsDefeated() && !mainEnemyDefeatEffectEmitted_) {
        mainEnemyDefeatEffectEmitted_ = true;
        emitDefeat(enemy_->GetPosition(), kBossEffectKind);
    }
    for (auto& entry : weaponEnemies_) {
        if (entry.enemy && entry.enemy->IsDefeated() && !entry.defeatEffectEmitted) {
            entry.defeatEffectEmitted = true;
            emitDefeat(entry.enemy->GetPosition(), EnemyEffectLibrary::KindOf(*entry.enemy));
        }
    }
}

/** @brief UpdateParticles()の下請け 着地ほこりとジャンプ煙のパーティクルを更新する */
void GamePlayScene::UpdateLandingAndJumpDustParticles() {
    const Vector3& ppos = player_->GetPosition();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);

    // 着地ほこり
    if (player_->JustLanded()) {
        fx.Sparks("land_dust", ppos);
    }

    // ジャンプ煙
    if (player_->JustJumped()) {
        fx.Ring("jump_smoke", ppos);
    }
}

/** @brief UpdateParticles()の下請け 横移動・空中時の残像トレイルをスポーン・経年・削除する */
void GamePlayScene::UpdateGhostTrail(float dt) {
    const Vector3& ppos = player_->GetPosition();

    // 残像: 覚醒中/乱舞中の横移動or空中 → プレイヤーモデルのゴーストを一定間隔でスポーン
    // （Player::afterImageRenderer_と同じ、残像=覚醒時だけの演出という前提に揃える）
    bool movingX = input_->PushAction(GameAction::kMoveLeft) || input_->PushAction(GameAction::kMoveRight);
    bool awakenActive = player_->IsRampaging();
    if (player_->IsWarping() || (awakenActive && (movingX || !player_->IsOnGround()))) {
        ghostSpawnTimer_ -= dt;
        if (ghostSpawnTimer_ <= 0.0f) {
            ghostSpawnTimer_ = HitEffectLibrary::GetInstance()->SceneParticles().ghostSpawnInterval;
            // 本体の見た目と同じ所・大きさ・向きで残す（体の中心に素の大きさで置くと、頭上に大きな像が出る）
            GhostEntry ghost { };
            player_->GetStaticModelPlacement(ghost.pos, ghost.scale);
            ghost.yaw = player_->GetLastDirX() >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi;
            ghost.age = 0.0f;
            ghostTrail_.push_back(ghost);
        }
    } else {
        ghostSpawnTimer_ = 0.0f;
    }
    AgeGhostTrail(dt);
}

/** @brief 残像を出さずに、今ある残像の経過時間だけを進めて寿命の尽きた物を消す */
void GamePlayScene::AgeGhostTrail(float dt) {
    for (auto& g : ghostTrail_) {
        g.age += dt;
    }
    while (!ghostTrail_.empty() && ghostTrail_.front().age >= HitEffectLibrary::GetInstance()->SceneParticles().ghostLifetime) {
        ghostTrail_.pop_front();
    }
}

// ══════════════════════════════════════════════════════
// フィニッシャーとクリア判定

} // namespace engine::game
