/**
 * @file EnemyBehaviorPattern.h
 * @brief 武器の移動設定から独立した攻撃の型の調整値
 */
#pragma once

namespace engine::game {

/** @brief 設定の欠落時も各型が成立するよう初期値を持つ */
struct EnemyBehaviorPattern {
    static constexpr int kDefaultComboHits = 3;
    static constexpr float kDefaultComboGapTelegraphSeconds = 0.18f;
    static constexpr float kDefaultChargeStartRange = 6.0f;
    static constexpr float kDefaultChargeTelegraphScale = 1.6f;
    static constexpr float kDefaultChargeDashDistance = 4.0f;
    static constexpr float kDefaultChargeDashSeconds = 0.2f;
    static constexpr int kDefaultFeintEveryNth = 3;
    static constexpr float kDefaultFeintCancelRatio = 0.6f;
    static constexpr float kDefaultFeintBackstepDistance = 1.5f;
    static constexpr float kDefaultFeintBackstepSeconds = 0.2f;
    static constexpr float kDefaultFeintCooldownSeconds = 0.5f;
    static constexpr int kDefaultCrossUpEveryNth = 3;
    static constexpr float kDefaultCrossUpOvershootDistance = 1.5f;
    static constexpr float kDefaultCrossUpDashSeconds = 0.3f;
    static constexpr float kDefaultCrossUpTelegraphSeconds = 0.2f;
    static constexpr float kDefaultStrafeHoldDistance = 4.0f;
    static constexpr float kDefaultStrafeSwayAmplitude = 0.6f;
    static constexpr float kDefaultStrafeSwayPeriodSeconds = 1.2f;
    static constexpr float kDefaultStrafeHoldSeconds = 1.5f;
    static constexpr float kDefaultStrafeDashSeconds = 0.25f;

    int comboHits = kDefaultComboHits;
    float comboGapTelegraphSeconds = kDefaultComboGapTelegraphSeconds;
    float chargeStartRange = kDefaultChargeStartRange;
    float chargeTelegraphScale = kDefaultChargeTelegraphScale;
    float chargeDashDistance = kDefaultChargeDashDistance;
    float chargeDashSeconds = kDefaultChargeDashSeconds;
    int feintEveryNth = kDefaultFeintEveryNth;
    float feintCancelRatio = kDefaultFeintCancelRatio;
    float feintBackstepDistance = kDefaultFeintBackstepDistance;
    float feintBackstepSeconds = kDefaultFeintBackstepSeconds;
    float feintCooldownSeconds = kDefaultFeintCooldownSeconds;
    int crossUpEveryNth = kDefaultCrossUpEveryNth;
    float crossUpOvershootDistance = kDefaultCrossUpOvershootDistance;
    float crossUpDashSeconds = kDefaultCrossUpDashSeconds;
    float crossUpTelegraphSeconds = kDefaultCrossUpTelegraphSeconds;
    float strafeHoldDistance = kDefaultStrafeHoldDistance;
    float strafeSwayAmplitude = kDefaultStrafeSwayAmplitude;
    float strafeSwayPeriodSeconds = kDefaultStrafeSwayPeriodSeconds;
    float strafeHoldSeconds = kDefaultStrafeHoldSeconds;
    float strafeDashSeconds = kDefaultStrafeDashSeconds;

    /** @brief 出現済みの敵も最新の調整値を参照できる */
    static const EnemyBehaviorPattern& Get();
    /** @brief エディタの保存時に共有の調整値を更新する */
    static void Reload();
};

} // namespace engine::game
