/**
 * @file EnemyBehaviorPattern.cpp
 * @brief 攻撃の型ごとに分かれた設定を共通の対応表から読み取る
 */
#include "EnemyBehaviorPattern.h"
#include "JsonFieldTable.h"

namespace engine::game {
namespace {
constexpr const char* kPath = "Resources/Config/enemy_behavior_patterns.json";
constexpr JsonField<EnemyBehaviorPattern> kFields[] = {
    { "combo", "hits", &EnemyBehaviorPattern::comboHits },
    { "combo", "gapTelegraphSeconds", &EnemyBehaviorPattern::comboGapTelegraphSeconds },
    { "charge", "startRange", &EnemyBehaviorPattern::chargeStartRange },
    { "charge", "telegraphScale", &EnemyBehaviorPattern::chargeTelegraphScale },
    { "charge", "dashDistance", &EnemyBehaviorPattern::chargeDashDistance },
    { "charge", "dashSeconds", &EnemyBehaviorPattern::chargeDashSeconds },
    { "feint", "everyNth", &EnemyBehaviorPattern::feintEveryNth },
    { "feint", "cancelRatio", &EnemyBehaviorPattern::feintCancelRatio, { 0.0f, 1.0f } },
    { "feint", "backstepDistance", &EnemyBehaviorPattern::feintBackstepDistance },
    { "feint", "backstepSeconds", &EnemyBehaviorPattern::feintBackstepSeconds },
    { "feint", "cooldownSeconds", &EnemyBehaviorPattern::feintCooldownSeconds },
    { "crossUp", "everyNth", &EnemyBehaviorPattern::crossUpEveryNth },
    { "crossUp", "overshootDistance", &EnemyBehaviorPattern::crossUpOvershootDistance },
    { "crossUp", "dashSeconds", &EnemyBehaviorPattern::crossUpDashSeconds },
    { "crossUp", "telegraphSeconds", &EnemyBehaviorPattern::crossUpTelegraphSeconds },
    { "strafe", "holdDistance", &EnemyBehaviorPattern::strafeHoldDistance },
    { "strafe", "swayAmplitude", &EnemyBehaviorPattern::strafeSwayAmplitude },
    { "strafe", "swayPeriodSeconds", &EnemyBehaviorPattern::strafeSwayPeriodSeconds },
    { "strafe", "holdSeconds", &EnemyBehaviorPattern::strafeHoldSeconds },
    { "strafe", "dashSeconds", &EnemyBehaviorPattern::strafeDashSeconds },
};

/** @brief 初回参照と保存後の更新で同じ保管先を使う */
EnemyBehaviorPattern& StoredPatterns() {
    static EnemyBehaviorPattern sTable = LoadJsonFields(kPath, kFields);
    return sTable;
}
} // namespace

/** @brief 攻撃の型の調整値を返す（初回だけファイルから読む） */
const EnemyBehaviorPattern& EnemyBehaviorPattern::Get() {
    return StoredPatterns();
}

/** @brief 保管先を書き換え出ている敵にもすぐ効かせる */
void EnemyBehaviorPattern::Reload() {
    StoredPatterns() = LoadJsonFields(kPath, kFields);
}
} // namespace engine::game
