/**
 * @file EnemyFightStyle.h
 * @brief 持っている武器で変わる雑魚の動き方の調整値（Resources/Config/enemy_fight_styles.json）
 */
#pragma once
#include "Weapon.h"
#include <string>
#include <vector>

namespace engine::game {

/**
 * @brief 武器ごとの雑魚の動き方
 * @note 武器を奪う前に相手の動きで武器の特徴が分かるようにするための値で、ステージのボスには使わない
 *       距離の値が負ならenemy_params.jsonの共通の値を使い、倍率は1、動く量は0で何も変えない
 */
struct EnemyFightStyle {
    std::vector<std::string> patterns; ///< 出現位置に応じて選ぶ攻撃の型の候補
    std::string attack; ///< meleeで近接、rangedで投げる、空なら武器の既定のまま
    float approachSpeedScale = 1.0f; ///< 近づく速さに掛ける倍率
    float stopDistance = -1.0f; ///< プレイヤーとの距離がこれ以下になったら近づくのをやめる
    float attackRange = -1.0f; ///< 近接で振りかぶりを始める距離
    float reach = -1.0f; ///< 近接の攻撃が届く前方の距離
    float keepAwayDistance = 0.0f; ///< 次の攻撃を待つ間、プレイヤーがこれより近ければ下がる
    float keepAwaySpeedScale = 0.8f; ///< 下がる速さの近づく速さに対する倍率
    float lungeDistance = 0.0f; ///< 攻撃を出す時に前へ踏み込む距離
    float lungeSeconds = 0.12f; ///< 踏み込みにかける秒数
    float retreatDistance = 0.0f; ///< 攻撃の後に後ろへ飛び退く距離
    float retreatSeconds = 0.2f; ///< 飛び退きにかける秒数
    float telegraphScale = 1.0f; ///< 予備動作の長さに掛ける倍率
    float recoveryScale = 1.0f; ///< 攻撃の後の隙に掛ける倍率
    std::string impact; ///< 近接が当たった時の手応え（hit_effects.jsonのimpactsの名前、空ならenemy_swing）

    /**
     * @brief 武器の既定の近接か投げるかを、この戦い方で上書きした結果を返す
     * @param weaponMelee 武器の既定が近接か
     */
    bool ResolveMelee(bool weaponMelee) const;

    /**
     * @brief 武器に割り当てた動き方を返す
     * @return 割り当てが無い武器は何も変えない既定の値
     */
    static const EnemyFightStyle& For(WeaponType weapon);

    /** @brief 何も変えない既定の動き方を返す（ステージのボスなど、武器で動きを変えない敵に使う） */
    static const EnemyFightStyle& Neutral();

    /** @brief 保存された設定を読み直す（一覧をその場で書き換えるので、出ている敵にもすぐ効く） */
    static void Reload();
};

} // namespace engine::game
