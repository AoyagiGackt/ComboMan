/** @file MeleeComboPose.cpp
 * @brief 近接攻撃の全身回転と傾きの補間
 */
#include "MeleeCombo.h"
#include "Easing.h"

namespace engine::game {
namespace {
// 体の傾きを振りかぶり・振り抜き・構え直しの3相に分ける時刻（ヒットタイミング・段の長さに対する比）
constexpr float kFullTurn = 1.0f;
constexpr float kWindupEndRatio = 0.6f;
constexpr float kStrikeEndHitRatio = 1.3f;
constexpr float kStrikeEndDurationRatio = 0.75f;
constexpr float kRecoverBeginRatio = 0.8f;
} // namespace

/** @brief 段の定義に従った体のその場回転（ラジアン、体の向きに足す） */
float MeleeComboController::GetBodyTurnOffset() const {
    if (active_ == nullptr || active_->bodyTurns == 0.0f) {
        return 0.0f;
    }
    // 振り抜きの終わりまでに回り切り、その後は正面へ戻った状態（整数回転なら見た目は元の向き）で構え直す
    if (active_->airControlled && active_->cancelTime > float{}) {
        return active_->bodyTurns * gameConstants::kTwoPi * (std::min)(timer_ / active_->cancelTime, kFullTurn);
    }
    const float strikeEnd = (std::min)(active_->hitTime * kStrikeEndHitRatio, active_->duration * kStrikeEndDurationRatio);
    const float t = easing::EaseOutCubic((std::min)(timer_ / strikeEnd, 1.0f));
    return active_->bodyTurns * gameConstants::kTwoPi * t;
}

/** @brief GetBodyLeanOffset用: 振りかぶり→振り抜き→構え直しの3相でfrom/toを補間する */
Vector3 MeleeComboController::BlendPhase(const Vector3& from, const Vector3& to) const {
    // 振りかぶり → 振り抜き → 構え直し の3相をヒットタイミング基準で組む
    const float windupEnd = active_->hitTime * kWindupEndRatio; // 振りかぶり完了
    const float strikeEnd = (std::min)(active_->hitTime * kStrikeEndHitRatio, active_->duration * kStrikeEndDurationRatio); // 振り抜き完了
    const float recoverBeg = active_->duration * kRecoverBeginRatio; // 構え直し開始

    auto lerp3 = [](const Vector3& a, const Vector3& b, float t) -> Vector3 {
        return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
    };
    const Vector3 neutral = { 0.0f, 0.0f, 0.0f };

    if (timer_ < windupEnd) {
        float t = easing::EaseOutQuad(timer_ / windupEnd);
        return lerp3(neutral, from, t);
    }
    if (timer_ < strikeEnd) {
        // 一番目立つ振り抜き、鋭さ重視で先に一気に動かす
        float t = easing::EaseOutCubic((timer_ - windupEnd) / (strikeEnd - windupEnd));
        return lerp3(from, to, t);
    }
    if (timer_ < recoverBeg) {
        return to;
    }
    float t = easing::EaseInOutQuad((std::min)((timer_ - recoverBeg) / (active_->duration - recoverBeg), 1.0f));
    return lerp3(to, neutral, t);
}
/** @brief 現在の体の傾きオフセットを返す（同じ振りかぶり→振り抜き→構え直しのタイミングで補間） */
Vector3 MeleeComboController::GetBodyLeanOffset() const {
    if (active_ == nullptr) {
        return { 0.0f, 0.0f, 0.0f };
    }
    Vector3 lean = BlendPhase(active_->bodyLeanFrom, active_->bodyLeanTo);
    if (active_->airPitchTurns != float{} && active_->hitTime > float{}) {
        lean.x += active_->airPitchTurns * gameConstants::kTwoPi * (std::min)(timer_ / active_->hitTime, kFullTurn);
    }
    return lean;
}
} // namespace engine::game
