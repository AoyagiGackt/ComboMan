/**
 * @file CombatRanges.h
 * @brief 本編と練習で攻撃の届く範囲と刃の履歴を共有する
 */
#pragma once
#include "CollisionConfig.h"
#include <optional>

namespace engine::game {
namespace stageEditor { class BreakableRef; }
class Player;
class WeaponManager;
class ComboFeelDirector;
class MeleeBladeSweep;

namespace combatRanges {
/** @brief 壊せる物の当たり判定を求める */
AABB BreakableBounds(const stageEditor::BreakableRef& barrel);
/** @brief 空中では上下移動と振り抜きの余裕を含める */
void WidenAirMeleeRange(AABB& range, const Vector3& center, float halfHeight, float widthPadding);
/** @brief 固有技の中心と横の半径を戦闘中の奥行きに合わせる */
AABB SkillRangeAround(const Vector3& center, float radius);
/** @brief 現在の向きと接地状態から刃を絞る前の射程を求める */
AABB MeleeRange(const Player& player, const Vector3& ppos, const WeaponManager& weapons);
/** @brief 振りの途中だけ刃を覚え、停止中は古い軌跡を保つ */
void RecordBladeSweep(const Player& player, const ComboFeelDirector& feel, MeleeBladeSweep& sweep, bool gameAdvanced);
/** @brief 着地や空中の段の特性を反映して刃と重なる範囲を返す */
std::optional<AABB> NarrowMeleeRangeToBlade(const Player& player, const MeleeBladeSweep& sweep, const AABB& range);
/** @brief 覚醒と習得済みの叩きつけ強化を半径に反映する */
float SkillRadiusFor(const Player& player, float baseRadius, bool slam);
/** @brief 乱舞が当たる範囲をプレイヤーの奥行きに合わせる */
AABB RushRange(const Vector3& ppos);
/** @brief 練習の的にも本編の敵と同じ体の寸法を使う */
AABB EnemyHitBoxAt(const Vector3& position);
}
}
