/**
 * @file EnemyLookTuning.h
 * @brief 持っている武器による敵の体の色と、ステージのボスの見た目（大きさ・暗さ・縁の光）の調整値（Resources/Config/enemy_looks.json）
 */
#pragma once
#include "Vector3.h"
#include "Vector4.h"
#include "Weapon.h"
#include <optional>

namespace engine::game {
/** @brief 武器による体色とステージボスの見た目の調整値 */
struct EnemyLookTuning {
    float strength = 0.5f; ///< 武器色を体に混ぜる割合
    float visualScale = 1.3f; ///< 足元から体と装備を拡大する倍率
    float darken = 0.25f; ///< 体色を暗くする割合
    Vector3 rimColor = { 1.0f, 0.3f, 0.15f }; ///< 縁の光の基本色
    float rimPower = 3.0f; ///< 縁の光の鋭さ
    float rimIntensity = 1.0f; ///< 縁の光の基準の強さ
    bool useWeaponColorForRim = true; ///< 武器色で縁を光らせる
    float pulseSpeed = 2.0f; ///< 毎秒の脈動の位相変化、ゼロで一定
    float pulseAmount = 0.2f; ///< 縁の光が上下する割合、ゼロで一定
    /** @brief 現在の調整値を返す */
    static const EnemyLookTuning& Get();
    /** @brief 次に生成する敵のために設定を読み直す */
    static void Reload();
};

/** @brief 生成時に決めた敵一体分の見た目 */
struct EnemyLook {
    Vector3 weaponColor {}; ///< 武器の属性色
    float strength = 0.0f; ///< 武器色を混ぜる割合
    float brightness = 1.0f; ///< 体色に掛ける明るさ
    float scale = 1.0f; ///< 見た目だけの拡大率
    Vector3 rimColor {}; ///< 縁の光の色
    float rimPower = 1.0f; ///< 縁の光の鋭さ
    float rimIntensity = 0.0f; ///< 縁の光の基準の強さ
    float pulseSpeed = 0.0f; ///< 毎秒の位相の進み
    float pulseAmount = 0.0f; ///< 脈動の振幅の割合
    /** @brief 敵の種類の色に武器色と暗さを掛ける */
    Vector4 BodyColor(const Vector4& base) const;
    /** @brief 脈動が有効なら位相を進めて縁の強さを返す */
    std::optional<float> AdvancePulse(float& phase, float dt) const;
    /** @brief 装備とボス指定に応じた見た目を作る */
    static EnemyLook Create(WeaponType weapon, bool hasWeapon, bool stageBoss);
};
} // namespace engine::game
