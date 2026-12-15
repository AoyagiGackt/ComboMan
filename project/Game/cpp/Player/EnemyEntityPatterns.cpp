/**
 * @file EnemyEntityPatterns.cpp
 * @brief 雑魚敵の攻撃の組み立てと準備移動を型ごとに決める
 */
#include "EnemyEntity.h"
#include "EnemyBehaviorPattern.h"
#include "GameConstants.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace engine::game {
namespace {
/** @brief 等間隔の配置でも座標の上位ビットの違いを候補の選択に反映する */
std::uint32_t SpawnHash(float spawnX) {
    constexpr std::uint32_t kMixMultiplier = 0x45d9f3bu;
    constexpr int kHalfWordBits = 16;
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(spawnX));
    std::memcpy(&bits, &spawnX, sizeof(bits));
    bits = (bits ^ (bits >> kHalfWordBits)) * kMixMultiplier;
    bits = (bits ^ (bits >> kHalfWordBits)) * kMixMultiplier;
    return bits ^ (bits >> kHalfWordBits);
}

/** @brief 周期が正の場合だけ初段の累計から発動を決める */
bool IsDue(unsigned int count, int interval) {
    return interval > 0 && count % static_cast<unsigned int>(interval) == 0;
}
} // namespace

/** @brief 準備移動を持たない型は武器の予備動作から入る */
void EnemyEntity::AttackPattern::Begin(EnemyEntity& enemy, float, float seconds) const {
    enemy.BeginTelegraph(seconds);
}

/** @brief 型が踏み込みを指定しない場合は武器の移動量を使う */
void EnemyEntity::AttackPattern::Lunge(EnemyEntity& enemy) const {
    enemy.StartDash(enemy.facingSign_ * enemy.fightStyle_->lungeDistance, enemy.fightStyle_->lungeSeconds);
}

/** @brief 攻撃の持続が終わるたびに残りの段数で次の予告を決める */
class EnemyEntity::ComboPattern final : public AttackPattern {
public:
    /** @brief 初撃を総段数に含めて追加分だけを個体に記録する */
    void Begin(EnemyEntity& enemy, float, float seconds) const override {
        enemy.remainingHits_ = (std::max)(1, EnemyBehaviorPattern::Get().comboHits) - 1;
        enemy.BeginTelegraph(seconds);
    }

    /** @brief 最終段の終了時だけ武器の硬直と後退を許可する */
    bool Chain(EnemyEntity& enemy) const override {
        if (enemy.remainingHits_ == 0) {
            return false;
        }
        --enemy.remainingHits_;
        enemy.BeginTelegraph(EnemyBehaviorPattern::Get().comboGapTelegraphSeconds);
        return true;
    }
};

/** @brief 長い予告を遠距離から見せて攻撃の発生時に距離を詰める */
class EnemyEntity::ChargePattern final : public AttackPattern {
public:
    /** @brief 武器の通常射程より手前でも構えられる */
    float StartRange(float range) const override {
        return (std::max)(range, EnemyBehaviorPattern::Get().chargeStartRange);
    }

    /** @brief 元の武器の予告時間にための倍率を重ねる */
    void Begin(EnemyEntity& enemy, float, float seconds) const override {
        enemy.BeginTelegraph(seconds * EnemyBehaviorPattern::Get().chargeTelegraphScale);
    }

    /** @brief 武器の踏み込みを突進距離で置き換える */
    void Lunge(EnemyEntity& enemy) const override {
        const auto& config = EnemyBehaviorPattern::Get();
        enemy.StartDash(enemy.facingSign_ * config.chargeDashDistance, config.chargeDashSeconds);
    }
};

/** @brief 規定回の予備動作だけを途中で切り上げて後退に転じる */
class EnemyEntity::FeintPattern final : public AttackPattern {
public:
    /** @brief 中断する予告も初段として数え次の周期に進める */
    void Begin(EnemyEntity& enemy, float, float seconds) const override {
        const auto& config = EnemyBehaviorPattern::Get();
        enemy.feintPending_ = IsDue(enemy.attackCount_, config.feintEveryNth);
        const float ratio = std::clamp(config.feintCancelRatio, 0.0f, 1.0f);
        enemy.BeginTelegraph(enemy.feintPending_ ? seconds * ratio : seconds);
    }

    /** @brief 短縮した予告が尽きたら攻撃判定を出す前に待機へ戻す */
    bool Cancel(EnemyEntity& enemy) const override {
        if (!enemy.feintPending_) {
            return false;
        }
        const auto& config = EnemyBehaviorPattern::Get();
        enemy.ResetAttackState();
        enemy.StartDash(-enemy.facingSign_ * config.feintBackstepDistance, config.feintBackstepSeconds);
        enemy.attackTimer_ = config.feintCooldownSeconds;
        return true;
    }
};

/** @brief 反対側の着地点が持ち場の範囲内にあるときだけ予告前に滑る */
class EnemyEntity::CrossUpPattern final : public AttackPattern {
public:
    /** @brief 着地点は開始時の相手の位置から決めて途中で追尾しない */
    void Begin(EnemyEntity& enemy, float playerX, float seconds) const override {
        const auto& config = EnemyBehaviorPattern::Get();
        const float targetX = playerX + enemy.facingSign_ * config.crossUpOvershootDistance;
        const float leash = EnemyTuning::GetInstance()->Basic().leashDistance;
        if (!IsDue(enemy.attackCount_, config.crossUpEveryNth) || std::abs(targetX - enemy.spawnX_) > leash
            || config.crossUpDashSeconds <= 0.0f || config.crossUpOvershootDistance <= 0.0f) {
            enemy.BeginTelegraph(seconds);
            return;
        }
        enemy.preparation_ = Preparation::kCrossing;
        enemy.StartDash(targetX - enemy.pos_.x, config.crossUpDashSeconds);
    }

    /** @brief 滑り終えた位置で相手の方向を取り直してから予告を出す */
    void Prepare(EnemyEntity& enemy, float playerX) const override {
        if (enemy.dashTimer_ <= 0.0f) {
            enemy.facingSign_ = playerX >= enemy.pos_.x ? 1.0f : -1.0f;
            enemy.BeginTelegraph(EnemyBehaviorPattern::Get().crossUpTelegraphSeconds);
        }
    }
};

/** @brief 相手からの目標距離を周期的に変えてから予告と同時に接近する */
class EnemyEntity::StrafePattern final : public AttackPattern {
public:
    /** @brief 待機距離に到達した時点で間合いの調整を始める */
    float StartRange(float range) const override {
        return (std::max)(range, EnemyBehaviorPattern::Get().strafeHoldDistance);
    }

    /** @brief 待機中は追跡歩行を止めて距離の制御を型に移す */
    void Begin(EnemyEntity& enemy, float, float) const override {
        enemy.preparation_ = Preparation::kHolding;
        enemy.holdElapsed_ = 0.0f;
    }

    /** @brief 相手が動いても通常の歩幅で目標距離に追従する */
    float HoldStep(const EnemyEntity& enemy, float playerX) const override {
        const auto& config = EnemyBehaviorPattern::Get();
        const float period = (std::max)(gameConstants::kFrameDeltaTime, config.strafeSwayPeriodSeconds);
        const float wave = std::sin(gameConstants::kTwoPi * enemy.holdElapsed_ / period);
        const float distance = (std::max)(0.0f, config.strafeHoldDistance + config.strafeSwayAmplitude * wave);
        const auto& tuning = EnemyTuning::GetInstance()->Basic();
        const float targetX = std::clamp(playerX - enemy.facingSign_ * distance,
            enemy.spawnX_ - tuning.leashDistance, enemy.spawnX_ + tuning.leashDistance);
        const float step = (std::max)(0.0f, tuning.approachSpeed * enemy.fightStyle_->approachSpeedScale
            * enemy.speedScale_ * enemy.statusSpeedScale_);
        return std::clamp(targetX - enemy.pos_.x, -step, step);
    }

    /** @brief 待機終了時の間合いから武器が届く距離までを予告時間で詰める */
    void Prepare(EnemyEntity& enemy, float playerX) const override {
        const auto& config = EnemyBehaviorPattern::Get();
        enemy.holdElapsed_ += gameConstants::kFrameDeltaTime;
        if (enemy.holdElapsed_ < config.strafeHoldSeconds) {
            return;
        }
        // 待つ間に相手が遠くへ離れても保っていた間合いより先へは滑らせない
        const float gap = (std::min)(std::abs(playerX - enemy.pos_.x), config.strafeHoldDistance + config.strafeSwayAmplitude);
        const float distance = (std::max)(0.0f, gap - enemy.GetMeleeReach() * 0.5f);
        enemy.StartDash(enemy.facingSign_ * distance, config.strafeDashSeconds);
        enemy.BeginTelegraph(config.strafeDashSeconds);
    }
};

/** @brief 同じ座標と候補の並びから常に同じ型を選ぶ */
void EnemyEntity::SelectPattern() {
    pattern_ = nullptr;
    attackCount_ = 0;
    const auto& names = fightStyle_->patterns;
    if (names.empty()) {
        return;
    }
    // 型のインスタンスは判断だけを共有し途中の状態は各個体に置く
    static const ComboPattern kCombo;
    static const ChargePattern kCharge;
    static const FeintPattern kFeint;
    static const CrossUpPattern kCrossUp;
    static const StrafePattern kStrafe;
    /** @brief 設定の名前と振る舞いを一対一に対応させる */
    struct Entry {
        const char* name;
        const AttackPattern* pattern;
    };
    static const Entry kPatterns[] = {
        { "combo", &kCombo }, { "charge", &kCharge }, { "feint", &kFeint },
        { "crossUp", &kCrossUp }, { "strafe", &kStrafe },
    };
    const auto& name = names[SpawnHash(spawnX_) % names.size()];
    for (const Entry& entry : kPatterns) {
        if (name == entry.name) {
            pattern_ = entry.pattern;
            return;
        }
    }
}

/** @brief 被弾や撃破の後に残った移動や連撃が再開するのを防ぐ */
void EnemyEntity::InterruptPattern() {
    if (pattern_) {
        ResetAttackState();
        attackTimer_ = 0.0f;
    }
}
} // namespace engine::game
