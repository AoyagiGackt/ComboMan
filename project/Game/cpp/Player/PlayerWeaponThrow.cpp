/**
 * @file PlayerWeaponThrow.cpp
 * @brief プレイヤーが武器を捨てて投げる動きと、投げた物を地形の手前で止める判定の実装
 */
#include "Player.h"
#include "GameActions.h"
#include "GameConstants.h"
#include "Input.h"
#include "ThrownWeaponPool.h"
#include "WeaponFinisherTuning.h"
#include "WeaponManager.h"
#include <algorithm>

namespace engine::game {
namespace {
constexpr float kDiscardTerrainRadius = 0.2f; // 捨てて投げた武器が壁に触れたとみなす半径
} // namespace

/** @brief 装備を次の武器に切り替え、手放した武器を正面へ飛ばす */
void Player::UpdateWeaponThrow(Input* input, const std::vector<AABB>& blocks) {
    // 大剣の投げ技や斧の投げも同じ地形で止めるので、飛んでいない時も毎フレーム覚えておく
    throwTerrain_.blocks = blocks;
    const auto& axe = WeaponFinisherTuning::Get(WeaponType::kAxe);
    if (weaponThrow_.remainingDistance <= 0.0f) {
        weaponThrow_.secondsLeft = 0.0f;
    }
    if (!HasWeaponInFlight()) {
        if (!input->TriggerAction(GameAction::kThrowWeapon) || explorationMode_ || weaponsDropped_ || IsRampaging()) {
            return;
        }
        auto* weapons = WeaponManager::GetInstance();
        if (weapons->HasPendingWeapon() || weapons->HasPendingBossChoice()) {
            return;
        }
        const auto& weapon = weapons->GetCurrent();
        if (axe.throwSpeed <= 0.0f || axe.throwDistance <= 0.0f || axe.throwMaxSeconds <= 0.0f
            || BehaviorFor(weapon.type).IsDisarmed() || !weapons->TryBreakCurrentWeapon()) {
            return;
        }
        CancelAttacksForWeaponBreak();
        const Vector3 start = { pos_.x, pos_.y + ThrownWeaponParams::kLaunchHeight, pos_.z };
        weaponThrow_ = { weapon.type, start, lastDirX_, axe.throwMaxSeconds, 0.0f, weapon.damage, axe.throwDistance };
    }
    const float dt = gameConstants::kFrameDeltaTime;
    const float movement = ThrownWeaponParams::OutwardStep(axe.throwSpeed, axe.throwDistance, weaponThrow_.remainingDistance, dt);
    weaponThrow_.remainingDistance -= movement;
    weaponThrow_.previousX = weaponThrow_.position.x;
    weaponThrow_.spin -= weaponThrow_.direction * axe.throwSpinSpeed * dt;
    weaponThrow_.secondsLeft -= dt;

    // 壁やステージの端を越える前に、その手前で止めて砕く（越えた先で消えると壁を抜けたように見える）
    const float wantX = weaponThrow_.position.x + weaponThrow_.direction * movement;
    const float stopX = ClampThrowX(weaponThrow_.position, wantX, kDiscardTerrainRadius);
    weaponThrow_.position.x = stopX;
    // 動く足場が横や下から飛んでいる武器に近づいてきた時も、重なる前にその場で砕く（次のフレームで足場の中に入って見える）
    const Vector3& at = weaponThrow_.position;
    const bool overlappedByBlock = std::any_of(throwTerrain_.blocks.begin(), throwTerrain_.blocks.end(), [&](const AABB& block) {
        return at.x > block.min.x - kDiscardTerrainRadius && at.x < block.max.x + kDiscardTerrainRadius
            && at.y > block.min.y - kDiscardTerrainRadius && at.y < block.max.y + kDiscardTerrainRadius && at.z >= block.min.z && at.z <= block.max.z;
    });
    if (stopX != wantX || overlappedByBlock) {
        weaponThrow_.secondsLeft = 0.0f;
        throwTerrain_.wallHit = true;
        throwTerrain_.wallHitPosition = weaponThrow_.position;
    }
}

/** @brief fromからtoXへ横に投げた物が、地形とステージの端の手前で止まる横位置を返す */
float Player::ClampThrowX(const Vector3& from, float toX, float radius) const {
    float result = ClampToStageX(toX);
    const bool forward = toX >= from.x;
    for (const AABB& block : throwTerrain_.blocks) {
        // 高さと奥行きが重ならない箱は通り道に無い（半径を足すと足元の床まで壁に数えるので、ここは足さない）
        if (from.y <= block.min.y || from.y >= block.max.y || from.z < block.min.z || from.z > block.max.z) {
            continue;
        }
        // 背中側の箱は通り道に無い、進む向きの面から半径だけ手前で止める
        // 壁にぴったり付いて投げると投げ始めがもう面より奥にあるので、その時は面の手前まで戻す
        if (forward && block.max.x > from.x) {
            result = (std::min)(result, block.min.x - radius);
        } else if (!forward && block.min.x < from.x) {
            result = (std::max)(result, block.max.x + radius);
        }
    }
    return result;
}

/** @brief 投げた物の位置を中に含む地形があるか調べる */
bool Player::IsThrowBuried(const Vector3& position) const {
    return std::any_of(throwTerrain_.blocks.begin(), throwTerrain_.blocks.end(), [&](const AABB& block) {
        return position.x > block.min.x && position.x < block.max.x && position.y > block.min.y && position.y < block.max.y
            && position.z >= block.min.z && position.z <= block.max.z;
    });
}

/** @brief 捨てて投げた武器がこのフレームに壁で止まったら、その位置を返して知らせを消す */
bool Player::ConsumeWeaponThrowWallHit(Vector3& outPosition) {
    if (!throwTerrain_.wallHit) {
        return false;
    }
    throwTerrain_.wallHit = false;
    outPosition = throwTerrain_.wallHitPosition;
    return true;
}

/** @brief 地形または敵に触れたら飛行を終え、命中した時だけ威力を返す */
float Player::ConsumeWeaponThrowHit(const AABB& target) {
    return ConsumeWeaponThrowHit(target, WeaponFinisherTuning::Get(WeaponType::kAxe).throwHitRadius);
}

/** @brief このフレームの飛行区間全体で当たりを取る */
float Player::ConsumeWeaponThrowHit(const AABB& target, float radius) {
    const Vector3& p = weaponThrow_.position;
    if (!HasWeaponInFlight() || (std::max)(weaponThrow_.previousX, p.x) < target.min.x - radius
        || (std::min)(weaponThrow_.previousX, p.x) > target.max.x + radius
        || p.y < target.min.y - radius || p.y > target.max.y + radius
        || p.z < target.min.z - radius || p.z > target.max.z + radius) {
        return 0.0f;
    }
    weaponThrow_.secondsLeft = 0.0f;
    return weaponThrow_.damage;
}

} // namespace engine::game
