/**
 * @file SwingGrab.cpp
 * @brief ブランコにつかまる・揺れに運ばれる・飛び出す処理
 */
#include "SwingGrab.h"
#include "GameActions.h"
#include "GameConstants.h"
#include "Input.h"
#include "JsonFieldTable.h"
#include "Player.h"
#include <algorithm>
#include <cmath>

namespace engine::game {
namespace {

/** @brief ブランコの手触りの調整値 */
struct SwingGrabTuning {
    float grabRadius = 0.9f; ///< 足元と座板がこれより近ければ乗る
    float rideHeight = 0.55f; ///< 座板から体の真ん中（プレイヤーの位置）までの高さ、体の箱の半分に座板の厚みを足した値
    float grabBelow = 0.2f; ///< 足元が座板よりこれ以上下にある時は乗らない（下から跳び上がって吸い付かないように）
    float regrabSeconds = 0.4f; ///< 離した後、この秒数はつかまらない
    float jumpScale = 0.8f; ///< 飛び出す時のふつうのジャンプに対する強さ
    float flingScale = 1.0f; ///< 揺れの横の勢いを飛び出しに乗せる割合
    float verticalCarryScale = 1.0f; ///< 揺れの上向きの勢いを飛び出しに乗せる割合
    float flingDecay = 0.92f; ///< 横の勢いを毎フレーム掛けて弱める割合
    float flingStopSpeed = 0.2f; ///< 横の勢いがこれより弱くなったら止める
};

constexpr const char* kPath = "Resources/Config/swing_gimmick.json";
constexpr JsonField<SwingGrabTuning> kFields[] = {
    { nullptr, "grabRadius", &SwingGrabTuning::grabRadius },
    { nullptr, "rideHeight", &SwingGrabTuning::rideHeight },
    { nullptr, "grabBelow", &SwingGrabTuning::grabBelow },
    { nullptr, "regrabSeconds", &SwingGrabTuning::regrabSeconds },
    { nullptr, "jumpScale", &SwingGrabTuning::jumpScale },
    { nullptr, "flingScale", &SwingGrabTuning::flingScale },
    { nullptr, "verticalCarryScale", &SwingGrabTuning::verticalCarryScale },
    { nullptr, "flingDecay", &SwingGrabTuning::flingDecay, { 0.0f, 1.0f } },
    { nullptr, "flingStopSpeed", &SwingGrabTuning::flingStopSpeed },
};

/** @brief 初回に読んだ調整値を返す */
const SwingGrabTuning& Tuning() {
    static const SwingGrabTuning kTuning = LoadJsonFields(kPath, kFields);
    return kTuning;
}

/** @brief 支点から綱の先の取っ手の位置を求める（回転Zは真下から +X側へ振れる向きが正） */
Vector3 HandleOf(const StageEditor::SwingState& swing) {
    return { swing.pivot.x + std::sin(swing.angle) * swing.length, swing.pivot.y - std::cos(swing.angle) * swing.length, swing.pivot.z };
}

/** @brief 名前でブランコを探す、見つからなければnullptr */
const StageEditor::SwingState* FindSwing(const std::vector<StageEditor::SwingState>& swings, const std::string& name) {
    const auto found = std::find_if(swings.begin(), swings.end(), [&name](const StageEditor::SwingState& swing) { return swing.name == name; });
    return found != swings.end() ? &*found : nullptr;
}

} // namespace

/** @brief 判定と表示がずれないよう同じ計算の座板の位置を返す */
Vector3 SwingGrab::HandlePosition(const StageEditor::SwingState& swing) {
    return HandleOf(swing);
}

/** @brief 座板に乗れる足元からの距離を返す */
float SwingGrab::GrabRadius() {
    return Tuning().grabRadius;
}

/** @brief 座板から体の真ん中までの高さを返す */
float SwingGrab::RideHeight() {
    return Tuning().rideHeight;
}

/** @brief 乗り続けなければ飛び出しの勢いを渡してから次に乗れる座板を探す */
void SwingGrab::Update(Player& player, Input* input, const std::vector<StageEditor::SwingState>& swings) {
    regrabTimer_ = (std::max)(regrabTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
    if (IsHolding() && UpdateHold(player, input, swings)) {
        return;
    }
    ApplyFling(player);
    TryGrab(player, swings);
}

/** @brief 乗っている間の位置を座板に合わせ降りたらfalseを返す */
bool SwingGrab::UpdateHold(Player& player, Input* input, const std::vector<StageEditor::SwingState>& swings) {
    const StageEditor::SwingState* swing = FindSwing(swings, heldName_);
    if (swing == nullptr) {
        // ブランコが消えたり止まったりしたら、その場で降りて落ちる
        Release(player, nullptr);
        return false;
    }
    const Vector3 handle = HandleOf(*swing);
    const Vector3 current = player.GetPosition();
    // 座板は綱と一緒に傾くが、体はまっすぐ立たせたまま足元を座板の真ん中に乗せる
    player.SetPosition({ handle.x, handle.y + Tuning().rideHeight, current.z });
    // 重力で溜まった落ちる速さを残すと、離した瞬間に急に落ちる
    player.HoldInAir();
    if (input->TriggerAction(GameAction::kJump)) {
        Release(player, swing);
        return false;
    }
    if (input->TriggerAction(GameAction::kDown)) {
        Release(player, nullptr);
        return false;
    }
    return true;
}

/** @brief 空中で足元が触れている座板があれば乗る */
void SwingGrab::TryGrab(Player& player, const std::vector<StageEditor::SwingState>& swings) {
    // 地上で座板の近くを歩いただけ・技の最中・降りた直後は乗らない
    if (player.IsOnGround() || regrabTimer_ > 0.0f || player.IsDodging() || player.IsRampaging() || player.IsFinisherCharging()) {
        return;
    }
    const Vector3 body = player.GetPosition();
    const float feetY = body.y - Tuning().rideHeight;
    const float radiusSq = Tuning().grabRadius * Tuning().grabRadius;
    for (const StageEditor::SwingState& swing : swings) {
        const Vector3 handle = HandleOf(swing);
        const float dx = handle.x - body.x;
        const float dy = handle.y - feetY;
        if (dy > Tuning().grabBelow || dx * dx + dy * dy > radiusSq) {
            continue;
        }
        heldName_ = swing.name;
        flingVelocityX_ = 0.0f;
        player.SetPosition({ handle.x, handle.y + Tuning().rideHeight, body.z });
        player.HoldInAir();
        return;
    }
}

/** @brief 飛び出した横の勢いを着地するまで少しずつ弱めながら渡す */
void SwingGrab::ApplyFling(Player& player) {
    if (flingVelocityX_ == 0.0f) {
        return;
    }
    // 着地したら勢いを捨てる、滑って見えないように
    if (player.IsOnGround() || std::abs(flingVelocityX_) < Tuning().flingStopSpeed) {
        flingVelocityX_ = 0.0f;
        return;
    }
    player.AddExternalShiftX(flingVelocityX_ * gameConstants::kFrameDeltaTime);
    flingVelocityX_ *= Tuning().flingDecay;
}

/** @brief 座板から離れ飛び出す時だけ揺れの勢いを乗せる */
void SwingGrab::Release(Player& player, const StageEditor::SwingState* leapFrom) {
    heldName_.clear();
    regrabTimer_ = Tuning().regrabSeconds;
    flingVelocityX_ = 0.0f;
    if (leapFrom == nullptr) {
        return;
    }
    // 座板は円の接線の向きへ動いているので、その速さを横と縦に分けて乗せる
    const float tangentSpeed = leapFrom->length * leapFrom->angularSpeed;
    flingVelocityX_ = tangentSpeed * std::cos(leapFrom->angle) * Tuning().flingScale;
    const float upward = (std::max)(tangentSpeed * std::sin(leapFrom->angle), 0.0f);
    player.LeapFromHold(Tuning().jumpScale, upward * Tuning().verticalCarryScale * gameConstants::kFrameDeltaTime);
}

} // namespace engine::game
