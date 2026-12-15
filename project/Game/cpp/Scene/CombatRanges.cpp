/**
 * @file CombatRanges.cpp
 * @brief 本編と練習で攻撃の届く範囲と刃の履歴を共有する
 */
#include "CombatRanges.h"
#include "CombatDepth.h"
#include "CombatTuning.h"
#include "ComboFeelDirector.h"
#include "GameRules.h"
#include "MeleeBladeSweep.h"
#include "Player.h"
#include "RunData.h"
#include "SceneShared.h"
#include "StageEditorTypes.h"
#include <algorithm>
#include <cmath>
#include "WeaponManager.h"

namespace engine::game::combatRanges {
namespace {
constexpr float kStageHalfDepth = 0.5f; // 2.5Dのステージの奥行きの半分、奥行きに動かない型では手前から奥まで全部を当たりにする
constexpr float kBladeHitPadding = 0.45f; // 刃が通った所から、さらにこの距離までは当たりにする（太さと前後のフレームのずれのぶん）
constexpr float kUnitHalfExtent = 0.5f; // 拡縮1の箱の半分の大きさ
constexpr float kZero = 0.0f; // 段の値が0なら、その仕組みを使わない
}

/** @brief 壊せる物の当たり判定を求める */
AABB BreakableBounds(const BreakableRef& barrel) {
    // 見た目の箱よりわずかに広く当たりを取り、かすった攻撃も拾う
    const BreakableSettings desc = barrel.Settings();
    const float halfExtentX = kUnitHalfExtent * std::abs(desc.scale.x) + CombatTune().breakableHitPadding;
    const float halfExtentY = kUnitHalfExtent * std::abs(desc.scale.y) + CombatTune().breakableHitPadding;
    return {
        { barrel.GetPosition().x - halfExtentX, barrel.GetPosition().y - halfExtentY, -kStageHalfDepth },
        { barrel.GetPosition().x + halfExtentX, barrel.GetPosition().y + halfExtentY, kStageHalfDepth }
    };
}


/** @brief 空中では上下移動と振り抜きの余裕を含める */
void WidenAirMeleeRange(AABB& range, const Vector3& center, float halfHeight, float widthPadding) {
    range.min.y = center.y - halfHeight;
    range.max.y = center.y + halfHeight;
    range.min.x -= widthPadding;
    range.max.x += widthPadding;
}

/** @brief 固有技の中心と横の半径を戦闘中の奥行きに合わせる */
AABB SkillRangeAround(const Vector3& center, float radius) {
    // 高さは調整値の固定値、奥行きは2.5Dステージの厚みいっぱいに取る（奥行きにも動く型では中心の前後）
    AABB range = {
        { center.x - radius, center.y - CombatTune().skillRangeHalfHeight, -kStageHalfDepth },
        { center.x + radius, center.y + CombatTune().skillRangeHalfHeight, kStageHalfDepth }
    };
    CombatDepth::Apply(range, center.z);
    return range;
}

/** @brief 現在の向きと接地状態から刃を絞る前の射程を求める */
AABB MeleeRange(const Player& player, const Vector3& ppos, const WeaponManager& weapons) {
    // 前方に厚く、背後は振り抜きぶんだけ（左右対称だと背後の遠い敵にまで当たってしまう）
    AABB meleeRange = sceneShared::MakeDirectionalRange(
        ppos, player.GetLastDirX(), weapons.GetCurrent().range,
        weapons.GetCurrent().range * CombatTune().skillRearReachMult);
    if (!player.IsOnGround()) {
        // 空中では上下移動が同時に起きるため、見た目の武器軌跡に合わせて縦判定と先端を少し広げる
        WidenAirMeleeRange(meleeRange, ppos, CombatTune().airMeleeRangeHalfHeight, CombatTune().airMeleeRangeWidthPadding);
    }
    return meleeRange;
}

/** @brief 振りの途中だけ刃を覚え、停止中は古い軌跡を保つ */
void RecordBladeSweep(const Player& player, const ComboFeelDirector& feel, MeleeBladeSweep& sweep, bool gameAdvanced) {
    Vector3 base {};
    Vector3 tip {};
    if (player.GetActiveMeleeAttack() == nullptr || !feel.GetBladeWorld(player, base, tip)) {
        sweep.Clear();
        return;
    }
    // ヒットストップで止まったフレームは刃も止まっているので、同じ所を重ねて古い弧を押し出さない
    if (gameAdvanced) {
        sweep.Record(base, tip);
    }
}

/** @brief 着地や空中の段の特性を反映して刃と重なる範囲を返す */
std::optional<AABB> NarrowMeleeRangeToBlade(const Player& player, const MeleeBladeSweep& sweep, const AABB& range) {
    const MeleeAttackDef* attack = player.GetActiveMeleeAttack();
    const Vector3& center = player.GetPosition();
    if (attack && attack->landingRadius > kZero) {
        AABB wave = SkillRangeAround(center, attack->landingRadius);
        wave.min.y = center.y - attack->landingHalfHeight;
        wave.max.y = center.y + attack->landingHalfHeight;
        // 着地の高さだけだと、急降下の途中で刃が通り抜けた浮いている敵に当たらない、刃が通った高さまで上へ伸ばして着地の一撃で叩き落とす
        if (const std::optional<AABB> swept = sweep.Bounds()) {
            wave.max.y = (std::max)(wave.max.y, swept->max.y + kBladeHitPadding);
        }
        return wave;
    }
    AABB reach = range;
    if (attack && attack->airSweepRadius > kZero) {
        reach.min.x = center.x - attack->airSweepRadius;
        reach.max.x = center.x + attack->airSweepRadius;
    }
    return sweep.Clamp(reach, kBladeHitPadding);
}

/** @brief 覚醒と習得済みの叩きつけ強化を半径に反映する */
float SkillRadiusFor(const Player& player, float baseRadius, bool slam) {
    float radius = baseRadius * player.GetAwakenedSkillRadiusMult();
    if (slam && RunData::GetInstance()->HasBossTechnique(GameRules::GetInstance()->Get().bossTechnique)) {
        radius *= GameRules::GetInstance()->Get().bossTechniqueRadiusMult;
    }
    return radius;
}

/** @brief 乱舞が当たる範囲をプレイヤーの奥行きに合わせる */
AABB RushRange(const Vector3& ppos) {
    AABB rushRange = { { ppos.x - CombatTune().rampageRushRadiusX, ppos.y - CombatTune().rampageRushRadiusY, -kStageHalfDepth },
        { ppos.x + CombatTune().rampageRushRadiusX, ppos.y + CombatTune().rampageRushRadiusY, kStageHalfDepth } };
    CombatDepth::Apply(rushRange, ppos.z);
    return rushRange;
}

/** @brief 練習の的にも本編の敵と同じ体の寸法を使う */
AABB EnemyHitBoxAt(const Vector3& position) {
    // 横と縦は調整値の半径、奥行きは2.5Dステージの厚みいっぱいに取る
    const float halfExtent = CombatTune().enemyHitBoxHalfExtent;
    AABB box = { { position.x - halfExtent, position.y - halfExtent, -kStageHalfDepth },
        { position.x + halfExtent, position.y + halfExtent, kStageHalfDepth } };
    // 奥行きにも動く型では、敵の奥行きの前後だけを当たりにする
    CombatDepth::Apply(box, position.z);
    return box;
}
}
