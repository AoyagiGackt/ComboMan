/**
 * @file EnemyEntityReactions.cpp
 * @brief 武器を持つ敵の、打ち上げ・吹き飛び・被弾硬直と、武器を落とす処理
 */
#include "EnemyEntity.h"
#include "ActionFeelTuning.h"
#include "EnemyTuning.h"
#include "GameConstants.h"
#include "GroundSupport.h"
#include <algorithm>
#include <cmath>

namespace engine::game {
namespace {
constexpr float kWallStopClearance = 0.001f; ///< 壁際で止めた体と壁のすき間（計算の誤差で触れたままにならないように）
constexpr float kMinTimeSlowScale = 0.05f; ///< 時間を遅くする割合の下限（止まるとヒットストップと区別が付かない）
} // namespace

/** @brief 倒れた体を真下の床まで重力で落とす（宙で倒れた敵や、乗っていた足場が消えた体が浮いたまま止まらないように） */
void EnemyEntity::DropCorpseTo(const std::optional<float>& floorY, bool allowFallOut) {
    const std::optional<float> previousFloorY = corpseFloorY_;
    const float restY = pos_.y;
    corpseFallStarted_ = true;
    float targetY = pos_.y;
    if (floorY) {
        targetY = *floorY;
        corpseFloorY_ = floorY;
    } else if (previousFloorY && allowFallOut) {
        // 乗っていた床が無くなり、下にも床が無い体は画面の下まで落とす
        targetY = pos_.y - kCorpseFallOutDistance;
        corpseFloorY_.reset();
    } else {
        return; // 最初から床の無い所で倒れた体と、落としてはいけない体は、その高さに留める
    }
    if (pos_.y <= targetY) {
        // もう床の上にいる、乗っている床が上がった時は、めり込まないよう上がった分だけ一緒に持ち上げる
        if (previousFloorY && targetY > *previousFloorY && pos_.y < targetY) {
            pos_.y = (std::min)(pos_.y + (targetY - *previousFloorY), targetY);
            RefreshVisualTransforms();
        }
        return;
    }
    // 打ち上げと同じ重力の処理で落として着地目標だけ床の高さへ差し替える（落ちた武器もここへ落ちる）
    launchOriginY_ = targetY;
    if (!isLaunched_) {
        isLaunched_ = true;
        velY_ = 0.0f;
    }
    // 同じ床に転がっていた武器も、浮いたまま残らないよう一緒に落とし直す
    const bool weaponOnSameFloor = std::abs(droppedWeaponGroundY_ - kDroppedWeaponRestHeight - restY) <= kSameFloorTolerance;
    if (weaponDropped_ && droppedWeaponLanded_ && !weaponPulled_ && weaponOnSameFloor) {
        droppedWeaponGroundY_ = targetY + kDroppedWeaponRestHeight;
        droppedWeaponVelY_ = 0.0f;
        droppedWeaponLanded_ = false;
    }
}
/** @brief 上方向の初速を与えて打ち上げる */
void EnemyEntity::Launch(float velY) {
    // 台本で動かしている間は位置を台本だけが決める
    if (IsScripted()) {
        return;
    }
    if (!isLaunched_) {
        launchOriginY_ = pos_.y; // 最初の打ち上げ時点の高さを着地目標として記録する（空中コンボ中は上書きしない）
    }
    // 打ち上げは吹き飛びとして扱い、届かない所で止まったらResolveBlownAwayで倒す
    BeginBlownAway();
    InterruptPattern();
    isLaunched_ = true;
    velY_ = velY;
    airComboTimer_ = EnemyTuning::GetInstance()->Basic().airComboHold;
}
/** @brief 近接コンボのヒットに対する吹き飛び・打ち上げを与える */
void EnemyEntity::ApplyComboReaction(float knockDirX, float knockY,
    bool switchPull, float playerX, bool finisher) {
    if (defeated_ || IsScripted()) {
        return;
    }
    if (switchPull) {
        const float toPlayer = playerX - pos_.x;
        knockVelX_ = std::clamp(toPlayer * kSwitchPullStrength, -kSwitchPullClamp, kSwitchPullClamp);
        airComboTimer_ = EnemyTuning::GetInstance()->Basic().airComboHold + kSwitchPullAirComboBonus;
    } else {
        // 加算すると段を重ねるほど遠ざかって次の段が空振りするため、毎ヒット上書きして途中の段は前進距離より短く押すだけにする
        knockVelX_ = knockDirX * (finisher ? kFinisherKnockDirXScale : kKnockDirXScale);
        // 締めの大きな吹き飛びは、壁を突き抜けたり届かない所で止まったりしたら倒す
        if (finisher) {
            BeginBlownAway();
        }
    }
    if (knockY > kLaunchThreshold) {
        Launch(knockY);
    }
}
/** @brief 跳ねて近づく（被弾の吹き飛びとは別なので、壁や高い所で止まっても倒れない） */
void EnemyEntity::Hop(float dirX, float speedX, float speedY) {
    if (defeated_ || IsScripted()) {
        return;
    }
    // 横の勢いはコンボの締めと同じ倍率で滑らせ、上は打ち上げと同じ重力で弧を描かせる（吹き飛びの印は立てない）
    knockVelX_ = dirX * speedX * kFinisherKnockDirXScale;
    if (speedY <= kLaunchThreshold) {
        return;
    }
    if (!isLaunched_) {
        launchOriginY_ = pos_.y;
    }
    InterruptPattern();
    isLaunched_ = true;
    velY_ = speedY;
    airComboTimer_ = EnemyTuning::GetInstance()->Basic().airComboHold;
}

/** @brief 宙にいる間の上下を地形に合わせる（頭が上の箱に当たったら止め、着地する高さを真下の床にする） */
void EnemyEntity::ResolveAirborneTerrain(const std::vector<engine::AABB>& solids) {
    // 倒れた体の落下と台本で動かしている間は別の処理が高さを決め、飛ぶ種類は浮いている高さへ戻るので床へは下ろさない
    if (!isLaunched_ || defeated_ || IsScripted() || archetype_->Hovers()) {
        return;
    }
    const EnemySeparationTuning& separation = EnemyTuning::GetInstance()->Separation();
    const float halfWidth = WallBodyHalfWidth(separation.bodyHalfWidth);
    const float height = WallBodyHeight(separation.wallBandTop);
    const float footOffset = EnemyTuning::GetInstance()->Basic().corpseFootOffset;
    const auto overlapsBody = [&](const engine::AABB& block) {
        return pos_.z >= block.min.z && pos_.z <= block.max.z && pos_.x + halfWidth > block.min.x && pos_.x - halfWidth < block.max.x;
    };
    // 頭: 上がっている間に、このフレームで上の箱の下面を越えたら、その下で止めて落とし始める
    if (velY_ > 0.0f) {
        const float headNow = pos_.y + height;
        const float headBefore = headNow - velY_;
        for (const engine::AABB& block : solids) {
            if (overlapsBody(block) && block.min.y >= headBefore - kHeadHitMargin && block.min.y < headNow) {
                pos_.y = block.min.y - height - kHeadHitMargin;
                velY_ = 0.0f;
                break;
            }
        }
    }
    // 着地する高さ: 真下で一番高い床（跳ねて高い段に乗った時はその上、段の外へ出た時は下の床）、床が無ければ今のまま
    if (const auto floor = FindSupportingFloor(pos_, halfWidth, 0.0f, footOffset, solids)) {
        launchOriginY_ = *floor + footOffset;
    }
}

/** @brief 被弾硬直を与える（硬直中は歩かず攻撃も進めず、のけぞった姿勢になる） */
void EnemyEntity::ApplyHitstun(float seconds, bool interruptAttack) {
    if (defeated_) {
        return;
    }
    hitstunTimer_ = (std::max)(hitstunTimer_, seconds);
    if (interruptAttack || (pattern_ && seconds > 0.0f)) {
        ResetAttackState();
        attackTimer_ = (std::max)(attackTimer_, kPostHitstunAttackDelay);
    }
}
/** @brief 大技の締めで斜め上へ大きく打ち飛ばして回転させながら飛ばす（撃破済みでも飛ばす） */
void EnemyEntity::ApplyHomeRun(float dirX) {
    // 撃破済みでも飛ばす（とどめの一撃で遠くまで打ち飛ばすのが見せ場なので、ApplyComboReactionの撃破ガードは通さない）
    knockVelX_ = dirX * kHomeRunSpeedX;
    Launch(kHomeRunLaunchY);
    homeRunSpinTimer_ = kHomeRunSpinSeconds;
    homeRunSpinAngle_ = 0.0f;
    ResetAttackState();
    DropWeapon();
}
/** @brief 持っている武器をその場に落とす（以後は本体から離れて地面に転がる） */
void EnemyEntity::DropWeapon() {
    // 膝をつくボスは武器を手放さない（倒れた後に地面へ突き立てて見せるため）
    if (weaponDropped_ || kneelOnDefeat_) {
        return;
    }
    weaponDropped_ = true;
    droppedWeaponLanded_ = false;
    // 手を離れた武器は、拾える武器として落ちている物と同じ大きさに戻す（体の模型に合わせて大きくしたのは手に持つ間だけ）
    weaponObject_->SetScale(weaponScale_);
    droppedWeaponPos_ = weaponObject_->GetTransform().translate;
    droppedWeaponVelY_ = kDroppedWeaponPopY;
    droppedWeaponSpin_ = 0.0f;
    // 打ち上げ中なら打ち上げ前の足元、地上ならいまの足元を地面とみなす（手元より上にはしない、地形に合わせるまでの仮の高さ）
    droppedWeaponGroundY_ = (std::min)((isLaunched_ ? launchOriginY_ : pos_.y) + kDroppedWeaponRestHeight, droppedWeaponPos_.y);
}
/** @brief 落としている途中の武器を地形に合わせる（箱の中で手を離れたら体の上へ戻して上の箱で止め、真下の床に置く） */
void EnemyEntity::ResolveDroppedWeaponTerrain(const std::vector<engine::AABB>& solids) {
    // 撃破後に浮かべる武器は、壁・天井・段差に刺さらない位置と高さの範囲に収める（生き返った時は前の位置を使わない）
    if (defeated_ && !weaponPulled_) {
        PlaceOfferClearOfTerrain(solids);
    } else if (!defeated_) {
        hasOfferX_ = false;
    }
    if (!weaponDropped_ || droppedWeaponLanded_) {
        return;
    }
    const auto spansWeapon = [this](const engine::AABB& block) {
        return droppedWeaponPos_.x > block.min.x && droppedWeaponPos_.x < block.max.x
            && droppedWeaponPos_.z >= block.min.z && droppedWeaponPos_.z <= block.max.z;
    };
    const auto containsWeapon = [&](const engine::AABB& block) {
        return spansWeapon(block) && droppedWeaponPos_.y > block.min.y && droppedWeaponPos_.y < block.max.y;
    };
    // 壁際や低い足場の横では、向いている側へずらした手元が箱の中に入るので、体の真上へ戻す
    // 体の真上も箱の中なら（体ごと壁に押し付けられた時）、近い方の箱の横の外へよける
    if (std::any_of(solids.begin(), solids.end(), containsWeapon)) {
        droppedWeaponPos_.x = pos_.x;
        droppedWeaponPos_.x = StepOutOfBlocksX(droppedWeaponPos_.x, droppedWeaponPos_.y, droppedWeaponPos_.z, solids);
    }
    // 跳ね上がっている間に、このフレームで上の箱の下面を越えたら、その下で止めて落とし始める
    if (droppedWeaponVelY_ > 0.0f) {
        const float before = droppedWeaponPos_.y - droppedWeaponVelY_;
        for (const engine::AABB& block : solids) {
            if (spansWeapon(block) && block.min.y >= before - kHeadHitMargin && block.min.y < droppedWeaponPos_.y) {
                droppedWeaponPos_.y = block.min.y - kHeadHitMargin;
                droppedWeaponVelY_ = 0.0f;
                break;
            }
        }
    }
    // 置く高さ: 真下で一番高い床（足場から外へ落とした時は下の床、浮いた足場の下で落とした時は足場ではなく下の床）
    if (const auto floor = FindSupportingFloor(droppedWeaponPos_, 0.0f, 0.0f, 0.0f, solids)) {
        droppedWeaponGroundY_ = *floor + kDroppedWeaponRestHeight;
    }
}
/** @brief 高さyでxが箱の中にあれば、近い方の箱の横の外へずらしたxを返す */
float EnemyEntity::StepOutOfBlocksX(float x, float y, float z, const std::vector<engine::AABB>& solids) {
    // よけた先が隣の箱の中のこともあるので、箱の中でなくなるまで数回やり直す
    for (int pass = 0; pass < kOfferPlacementPasses; ++pass) {
        const auto inside = std::find_if(solids.begin(), solids.end(), [&](const engine::AABB& block) {
            return x > block.min.x && x < block.max.x && y > block.min.y && y < block.max.y && z >= block.min.z && z <= block.max.z;
        });
        if (inside == solids.end()) {
            break;
        }
        const float left = inside->min.x - kOfferSideClearance;
        const float right = inside->max.x + kOfferSideClearance;
        x = x - left <= right - x ? left : right;
    }
    return x;
}

/** @brief 撃破後に浮かべる武器の横の位置と上下の範囲を、壁・天井・段差に刺さらないように決める */
void EnemyEntity::PlaceOfferClearOfTerrain(const std::vector<engine::AABB>& solids) {
    const Vector3 base = GetWeaponPickupPosition();
    float x = base.x;
    float ceiling = kNoOfferCeiling;
    float floor = kNoOfferFloor;
    float stepDirection = 0.0f; // 一度よけ始めた向き（2つの箱の間を行ったり来たりしないよう、次からも同じ向きへよける）
    // 最後の回はよけずに、その位置で測った天井と床をそのまま使う（よけた先の高さを測らずに決めると刺さる）
    for (int pass = 0; pass <= kOfferPlacementPasses; ++pass) {
        ceiling = kNoOfferCeiling;
        floor = kNoOfferFloor;
        const engine::AABB* wall = nullptr; // 回収位置の高さを丸ごとふさぐ高い箱（倒れた体の真ん中が壁の中に入った時）
        const engine::AABB* lowestCeiling = nullptr; // 一番低い天井
        for (const engine::AABB& block : solids) {
            // 回る武器の幅の分だけ広く見て、箱の端にも刺さらないようにする
            if (!(x > block.min.x - kOfferSideClearance && x < block.max.x + kOfferSideClearance && base.z >= block.min.z && base.z <= block.max.z)) {
                continue;
            }
            if (block.min.y > base.y) {
                // 真上の天井や足場の下面より下に収める（低い天井の下で倒すと刺さって見える）
                if (block.min.y - kOfferCeilingClearance < ceiling) {
                    ceiling = block.min.y - kOfferCeilingClearance;
                    lowestCeiling = &block;
                }
            } else if (block.max.y > base.y) {
                // 打ち上げで天井の近くまで上がって倒れ、回収位置が天井の箱の下面のすぐ上に入った時は、天井の下面の下に浮かべる
                // 床の上に置いた段差（下面のすぐ下に別の箱がある）は、倒れた体が掛かっただけなので天井とはみなさない
                const bool restsOnSolid = std::any_of(solids.begin(), solids.end(), [&](const engine::AABB& below) {
                    return &below != &block && x > below.min.x && x < below.max.x && std::abs(below.max.y - block.min.y) <= kOfferRestTolerance;
                });
                const bool justAboveBottom = !restsOnSolid && base.y - block.min.y <= kOfferCeilingClearance && base.y - block.min.y < block.max.y - base.y;
                if (justAboveBottom) {
                    if (block.min.y - kOfferCeilingClearance < ceiling) {
                        ceiling = block.min.y - kOfferCeilingClearance;
                        lowestCeiling = &block;
                    }
                } else if (block.max.y - base.y <= kOfferStepMaxHeight) {
                    // 倒れた体が低い段差に掛かり回収位置が段差の中にある時は、段差の上面より上に浮かべる
                    floor = (std::max)(floor, block.max.y + kOfferCeilingClearance);
                } else {
                    wall = &block;
                }
            }
        }
        // 低い天井の下で回収位置より下げる時も、真下の床より下には沈めない
        if (const auto ground = FindSupportingFloor({ x, base.y, base.z }, 0.0f, 0.0f, 0.0f, solids)) {
            floor = (std::max)(floor, *ground + kDroppedWeaponRestHeight);
        }
        // 壁の中でなく、天井と床の間に武器が収まるなら、ここに浮かべる（低い天井の下では回収位置より下げてもよい）
        const bool fits = ceiling >= floor;
        // よけきれない狭い所では、最後に見た位置で天井の下に収める
        if ((wall == nullptr && fits) || pass == kOfferPlacementPasses) {
            break;
        }
        // 壁の中か、低い天井と段差の間に収まらない時は、ふさいでいる箱の横の外へよけて決め直す（最初は近い方へ）
        const engine::AABB& blocker = wall != nullptr ? *wall : *lowestCeiling;
        const float left = blocker.min.x - kOfferSideClearance - kOfferSideClearance;
        const float right = blocker.max.x + kOfferSideClearance + kOfferSideClearance;
        if (stepDirection == 0.0f) {
            stepDirection = x - left <= right - x ? -1.0f : 1.0f;
        }
        x = stepDirection < 0.0f ? left : right;
    }
    offerX_ = x;
    hasOfferX_ = true;
    offerCeilingY_ = ceiling;
    offerFloorY_ = floor;
}

/** @brief 落とした武器を指定位置へ寄せる（武器回収の吸い込み演出用） */
void EnemyEntity::PullDroppedWeaponToward(const Vector3& target, float rate) {
    if (!weaponDropped_) {
        return;
    }
    droppedWeaponLanded_ = true; // 吸い込み中は落下させない
    weaponPulled_ = true; // 浮かべるのをやめ吸い寄せる位置をそのまま使う
    droppedWeaponPos_.x += (target.x - droppedWeaponPos_.x) * rate;
    droppedWeaponPos_.y += (target.y - droppedWeaponPos_.y) * rate;
    weaponObject_->SetPosition(droppedWeaponPos_);
    weaponObject_->Update();
}
/** @brief 吹き飛ばされた敵が、壁を突き抜けたり屋根の上などの届かない所へ行ったら倒す */
bool EnemyEntity::ResolveBlownAway(const std::vector<engine::AABB>& solids) {
    if (!blownAway_) {
        return false;
    }
    if (defeated_ || IsScripted()) {
        blownAway_ = false;
        return false;
    }
    const BasicEnemyTuning& tuning = EnemyTuning::GetInstance()->Basic();
    const EnemySeparationTuning& separation = EnemyTuning::GetInstance()->Separation();
    const float bodyBottom = pos_.y + separation.wallBandBottom;
    const float bodyTop = pos_.y + WallBodyHeight(separation.wallBandTop);
    const auto overlapsBodyHeight = [&](const engine::AABB& block) {
        return pos_.z >= block.min.z && pos_.z <= block.max.z && block.max.y > bodyBottom && block.min.y < bodyTop;
    };
    const auto defeatHere = [this]() {
        knockVelX_ = 0.0f;
        blownAway_ = false;
        TakeDamage(hp_);
        return true;
    };

    // 壁の真ん中を越えた敵は、押し出すと壁の向こう側へ出てしまうので、突き抜けたものとして倒す（体は手前に残す）
    const float fromX = previousX_;
    const float toX = pos_.x;
    if (fromX != toX) {
        const float minX = (std::min)(fromX, toX);
        const float maxX = (std::max)(fromX, toX);
        for (const engine::AABB& block : solids) {
            const float centerX = (block.min.x + block.max.x) * 0.5f;
            const bool crossedCenter = minX < centerX && centerX <= maxX;
            if (crossedCenter && overlapsBodyHeight(block)) {
                const float side = toX > fromX ? -1.0f : 1.0f;
                pos_.x = (side < 0.0f ? block.min.x : block.max.x) + side * WallBodyHalfWidth(separation.bodyHalfWidth);
                return defeatHere();
            }
        }
    }

    // 飛んでいる間と滑っている間は待ち、止まってから少し待って地形に合わせ終わった所で調べる
    if (isLaunched_ || std::abs(knockVelX_) > kKnockbackStopSpeed) {
        blownSettleTimer_ = 0.0f;
        return false;
    }
    blownSettleTimer_ += gameConstants::kFrameDeltaTime;
    if (blownSettleTimer_ < tuning.blownAwaySettleSeconds) {
        return false;
    }
    blownAway_ = false;
    // 元の高さよりずっと高い所（屋根の上など）で止まった敵は、プレイヤーが届かないので倒す（飛ぶ種類は元の高さへ戻るので見ない）
    const bool strandedHigh = !archetype_->Hovers() && pos_.y - blownFromY_ > tuning.blownAwayKillRise;
    // 体の中心が地形の中に埋まったまま止まった敵も倒す
    const bool embedded = std::any_of(solids.begin(), solids.end(), [&](const engine::AABB& block) {
        return pos_.x > block.min.x && pos_.x < block.max.x && pos_.z >= block.min.z && pos_.z <= block.max.z
            && pos_.y > block.min.y && pos_.y < block.max.y;
    });
    if (strandedHigh || embedded) {
        return defeatHere();
    }
    return false;
}

/** @brief このフレームの横の動きで新しく壁へ入った・壁をまたいだ敵を、来た側の壁際で止める */
bool EnemyEntity::StopAtWallsEnteredThisFrame(const std::vector<engine::AABB>& solids) {
    // とどめの打ち飛ばしは倒した後も大きく飛ばすので、倒した敵も止める（止めないと薄い壁の向こうへ抜ける）
    if (IsScripted() || previousX_ == pos_.x) {
        return false;
    }
    const EnemySeparationTuning& separation = EnemyTuning::GetInstance()->Separation();
    const float halfWidth = WallBodyHalfWidth(separation.bodyHalfWidth);
    const float bodyBottom = pos_.y + separation.wallBandBottom;
    const float bodyTop = pos_.y + WallBodyHeight(separation.wallBandTop);
    // 1フレームで大きく動いた時に壁を飛び越さないよう、動く前から今までの体の通り道で調べる
    const float sweepMinX = (std::min)(previousX_, pos_.x) - halfWidth;
    const float sweepMaxX = (std::max)(previousX_, pos_.x) + halfWidth;
    const bool movingRight = pos_.x > previousX_;
    std::optional<float> stopX;
    for (const engine::AABB& block : solids) {
        const bool atBodyHeight = pos_.z >= block.min.z && pos_.z <= block.max.z && block.max.y > bodyBottom && block.min.y < bodyTop;
        const bool overlappedBefore = previousX_ + halfWidth > block.min.x && previousX_ - halfWidth < block.max.x;
        const bool sweptInto = sweepMaxX > block.min.x && sweepMinX < block.max.x;
        if (!atBodyHeight || overlappedBefore || !sweptInto) {
            continue;
        }
        // 来た側の壁際、いくつもの壁に掛かったら、一番手前の壁で止める
        const float candidate = movingRight ? block.min.x - halfWidth - kWallStopClearance : block.max.x + halfWidth + kWallStopClearance;
        if (!stopX || (movingRight ? candidate < *stopX : candidate > *stopX)) {
            stopX = candidate;
        }
    }
    if (!stopX) {
        return false;
    }
    const float hitSpeed = knockVelX_;
    pos_.x = *stopX;
    knockVelX_ = 0.0f;
    TryWallBounce(hitSpeed);
    return true;
}

/** @brief 持ち場（出てきた位置）へ戻して吹き飛びの勢いを止める（ステージの外へ出てしまった時に使う） */
bool EnemyEntity::ReturnHome() {
    // 勢いを残すと、戻した所からまた同じ向きへ飛んで外へ出てしまう
    knockVelX_ = 0.0f;
    velY_ = 0.0f;
    isLaunched_ = false;
    blownAway_ = false;
    SetPosition({ spawnX_, spawnY_, pos_.z });
    return true;
}

/** @brief この敵の時間だけを遅くする（歩き・攻撃・吹き飛び・アニメのすべて、台本で動かしている間は遅くしない） */
void EnemyEntity::ApplyTimeSlow(float seconds, float scale) {
    timeSlowTimer_ = (std::max)(timeSlowTimer_, seconds);
    timeSlowScale_ = std::clamp(scale, kMinTimeSlowScale, 1.0f);
}

/** @brief 時間が遅い間に、このフレームを進めないならtrue（進めないフレームは止まった時と同じ見た目の更新だけにする） */
bool EnemyEntity::SkipFrameForTimeSlow() {
    if (timeSlowTimer_ <= 0.0f) {
        return false;
    }
    timeSlowTimer_ = (std::max)(timeSlowTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
    if (timeSlowTimer_ <= 0.0f) {
        timeSlowAccumulator_ = 0.0f;
        return false;
    }
    // 割合を積み上げて、1を超えたフレームだけ進める（割合0.35なら3フレームに1回くらい）
    timeSlowAccumulator_ += timeSlowScale_;
    if (timeSlowAccumulator_ >= 1.0f) {
        timeSlowAccumulator_ -= 1.0f;
        return false;
    }
    return true;
}

/** @brief 速く落ちてきて床に着いた時に、跳ね返らせる（吹き飛びの途中だけ） */
bool EnemyEntity::TryFloorBounce(float fallSpeed) {
    const ActionFeelTuning& feel = ActionFeel();
    if (!feel.bounceEnabled || !blownAway_ || floorBouncesLeft_ <= 0 || fallSpeed < feel.floorBounceMinFallSpeed) {
        return false;
    }
    --floorBouncesLeft_;
    velY_ = fallSpeed * feel.floorBounceFactor;
    MarkBounce(false);
    return true;
}

/** @brief 速く壁にぶつかった時に、跳ね返らせる（吹き飛びの途中の、生きている敵だけ） */
void EnemyEntity::TryWallBounce(float hitSpeed) {
    const ActionFeelTuning& feel = ActionFeel();
    if (!feel.bounceEnabled || !blownAway_ || defeated_ || wallBouncesLeft_ <= 0 || std::abs(hitSpeed) < feel.wallBounceMinSpeed) {
        return;
    }
    --wallBouncesLeft_;
    // 来た向きへ跳ね返して少し浮かせて戻ってきた所をもう一度殴れるようにする
    knockVelX_ = -hitSpeed * feel.wallBounceFactor;
    Launch(feel.wallBounceLift);
    TakeDamage(feel.wallBounceDamage);
    MarkBounce(true);
}

/** @brief 跳ね返ったことをシーンへ知らせる印を付ける */
void EnemyEntity::MarkBounce(bool onWall) {
    bouncePending_ = true;
    bounceOnWall_ = onWall;
    bouncePosition_ = pos_;
}

/** @brief このフレームまでに壁か床で跳ね返っていれば、その場所を受け取って知らせを消す */
bool EnemyEntity::ConsumeBounce(Vector3& position, bool& onWall) {
    if (!bouncePending_) {
        return false;
    }
    bouncePending_ = false;
    position = bouncePosition_;
    onWall = bounceOnWall_;
    return true;
}

/** @brief 吹き飛び始めを記録する（もう吹き飛んでいる間は、最初に立っていた高さを残す） */
void EnemyEntity::BeginBlownAway() {
    if (!blownAway_) {
        blownAway_ = true;
        blownFromY_ = isLaunched_ ? launchOriginY_ : pos_.y;
        // 新しい吹き飛びごとに壁と床で跳ね返れる回数を戻す
        wallBouncesLeft_ = ActionFeel().wallBounceCount;
        floorBouncesLeft_ = ActionFeel().floorBounceCount;
    }
    blownSettleTimer_ = 0.0f;
}

} // namespace engine::game
