/**
 * @file EnemyLookTuning.cpp
 * @brief 敵の見た目の調整値の読み込みと、敵一体分の色と大きさの決め方
 */
#include "EnemyLookTuning.h"
#include "GameConstants.h"
#include "JsonFieldTable.h"
#include "WeaponManager.h"
#include <algorithm>
#include <cmath>

namespace engine::game {
namespace {
constexpr const char* kPath = "Resources/Config/enemy_looks.json";
constexpr JsonField<EnemyLookTuning> kFields[] = {
    { "weaponTint", "strength", &EnemyLookTuning::strength, { 0.0f, 1.0f } },
    { "boss", "visualScale", &EnemyLookTuning::visualScale },
    { "boss", "darken", &EnemyLookTuning::darken, { 0.0f, 1.0f } },
    { "boss", "rimColor", &EnemyLookTuning::rimColor },
    { "boss", "rimPower", &EnemyLookTuning::rimPower },
    { "boss", "rimIntensity", &EnemyLookTuning::rimIntensity },
    { "boss", "useWeaponColorForRim", &EnemyLookTuning::useWeaponColorForRim },
    { "boss", "pulseSpeed", &EnemyLookTuning::pulseSpeed },
    { "boss", "pulseAmount", &EnemyLookTuning::pulseAmount },
};

/** @brief ファイルから調整値を読み込む */
EnemyLookTuning LoadTuning() {
    return LoadJsonFields(kPath, kFields);
}

/** @brief 初回に読み込んだ調整値の保管先を返す */
EnemyLookTuning& StoredTuning() {
    static EnemyLookTuning sTuning = LoadTuning();
    return sTuning;
}
} // namespace

/** @brief 現在の調整値を返す */
const EnemyLookTuning& EnemyLookTuning::Get() {
    return StoredTuning();
}

/** @brief 保存された調整値を読み直す */
void EnemyLookTuning::Reload() {
    StoredTuning() = LoadTuning();
}

/** @brief 武器色と明るさを体の各色成分に反映する */
Vector4 EnemyLook::BodyColor(const Vector4& base) const {
    /** @brief 色成分を武器の色に近づけて明るさを掛ける */
    const auto mix = [this](float from, float to) { return (from + (to - from) * strength) * brightness; };
    return { mix(base.x, weaponColor.x), mix(base.y, weaponColor.y), mix(base.z, weaponColor.z), base.w };
}

/** @brief 敵ごとの位相で縁の光を脈打たせる */
std::optional<float> EnemyLook::AdvancePulse(float& phase, float dt) const {
    if (pulseSpeed <= 0.0f || pulseAmount <= 0.0f || rimIntensity <= 0.0f) {
        return std::nullopt;
    }
    phase = std::fmod(phase + dt * pulseSpeed, gameConstants::kTwoPi);
    return rimIntensity * (1.0f + std::sin(phase) * pulseAmount);
}

/** @brief 装備している武器の定義から生成時の見た目を決める */
EnemyLook EnemyLook::Create(WeaponType weapon, bool hasWeapon, bool stageBoss) {
    const auto& tuning = EnemyLookTuning::Get();
    EnemyLook look;
    look.rimColor = tuning.rimColor;
    if (hasWeapon) {
        for (const auto& data : WeaponManager::GetInstance()->GetList()) {
            if (data.type == weapon) {
                look.weaponColor = ColorRgb(data.effectColor);
                look.strength = std::clamp(tuning.strength, 0.0f, 1.0f);
                if (tuning.useWeaponColorForRim) {
                    look.rimColor = look.weaponColor;
                }
                break;
            }
        }
    }
    if (stageBoss) {
        look.scale = tuning.visualScale > 0.0f ? tuning.visualScale : 1.0f;
        look.brightness = 1.0f - std::clamp(tuning.darken, 0.0f, 1.0f);
        look.rimPower = (std::max)(0.0f, tuning.rimPower);
        look.rimIntensity = (std::max)(0.0f, tuning.rimIntensity);
        look.pulseSpeed = (std::max)(0.0f, tuning.pulseSpeed);
        look.pulseAmount = std::clamp(tuning.pulseAmount, 0.0f, 1.0f);
    }
    return look;
}
} // namespace engine::game
