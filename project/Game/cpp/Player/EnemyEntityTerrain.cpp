/** @file EnemyEntityTerrain.cpp
 * @brief 敵の地形との接触と押し出し
 */
#include "EnemyEntity.h"
#include "GroundSupport.h"
#include "GameConstants.h"
#include <algorithm>
#include <cmath>
namespace engine::game {
namespace {
constexpr float kEmbeddedLiftMax = 1.2f; // 足元が段差の中に入った時に、上へ乗せてよい段差の高さ（これより高い箱は壁として横の押し出しに任せる）
constexpr float kEmbeddedTolerance = 0.05f; // 足元が段差の上面よりこれ以上下にある時だけ、中に入ったとみなす
constexpr float kEmbeddedSideClearance = 0.01f; // 段差の横の外へ出す時に、段差の面から空ける幅
constexpr int kEmbeddedPushPasses = 3; // 横へ出した先にまた箱がある時に、出し直す回数の上限
constexpr float kEmbeddedProbeHeight = 0.3f; // 足元からこの高さまでに段差の下面があれば、体が段差に入っているとみなす（床の上に置いた段差は足元より少し上から始まる）
} // namespace
/** @brief 飛ぶ種類が上下の揺れや元の高さへ戻る動きで足場に入った時、浅い方（上か下）へ押し出す（横から入った分は壁からの押し出しに任せる） */
void EnemyEntity::PushHoverOutOfBlocksVertically(const std::vector<engine::AABB>& solids) {
    const EnemySeparationTuning& separation = EnemyTuning::GetInstance()->Separation();
    const float halfWidth = WallBodyHalfWidth(separation.bodyHalfWidth);
    // 飛ぶ種類は床に立たないので、歩く敵のように足元を少し空けず、足元から体として数える（足元が足場の上端より下に沈まないように）
    constexpr float kBandBottom = 0.0f;
    const float bandTop = WallBodyHeight(separation.wallBandTop);
    const float startY = pos_.y;
    const float startX = pos_.x;
    const engine::AABB* blockAbove = nullptr; // 元の高さへ戻るのを上から塞いでいる足場
    for (const engine::AABB& block : solids) {
        const float bodyBottom = pos_.y + kBandBottom;
        const float bodyTop = pos_.y + bandTop;
        const bool overlaps = pos_.z >= block.min.z && pos_.z <= block.max.z && pos_.x + halfWidth > block.min.x
            && pos_.x - halfWidth < block.max.x && bodyTop > block.min.y && bodyBottom < block.max.y;
        if (!overlaps) {
            continue;
        }
        // 横から入ったかどうかは、壁からの押し出し（EnemySeparation）と同じ体の範囲（足元をwallBandBottomだけ空ける）で決める
        // 違う範囲で決めると、どちらも相手が押し出すとみなして、足場の中に残ってしまう
        const float sideBodyBottom = pos_.y + separation.wallBandBottom;
        const float sideVerticalDepth = (std::min)(bodyTop, block.max.y) - (std::max)(sideBodyBottom, block.min.y);
        const float horizontalDepth = (std::min)(pos_.x + halfWidth - block.min.x, block.max.x - (pos_.x - halfWidth));
        if (sideVerticalDepth >= horizontalDepth) {
            continue;
        }
        // 体の真ん中が足場の真ん中より上なら上へ、下なら下へ出す
        const float bodyCenter = (bodyBottom + bodyTop) * kHalfRatio;
        const float blockCenter = (block.min.y + block.max.y) * kHalfRatio;
        pos_.y = bodyCenter >= blockCenter ? block.max.y - kBandBottom + kHoverBlockClearance : block.min.y - bandTop - kHoverBlockClearance;
        if (bodyCenter < blockCenter && spawnY_ > block.max.y) {
            blockAbove = &block;
        }
    }
    // 足場の下へ入り込んで元の高さへ戻れない時は、つながった足場の近い方の端へ横にずれて、外へ出てから上がる
    if (blockAbove != nullptr) {
        SlideOutFromUnderBlock(*blockAbove, solids, halfWidth);
    }
    if (pos_.y != startY || pos_.x != startX) {
        RefreshVisualTransforms();
    }
}

/** @brief 飛ぶ種類が足場の下に入り込んだ時、横につながった足場の近い方の端へ少しずつずらす（真上が塞がれて元の高さへ戻れないため） */
void EnemyEntity::SlideOutFromUnderBlock(const engine::AABB& block, const std::vector<engine::AABB>& solids, float halfWidth) {
    // 同じ高さで横に接している足場をつなげ、足場全体の左右の端を求める
    float left = block.min.x;
    float right = block.max.x;
    bool extended = true;
    while (extended) {
        extended = false;
        for (const engine::AABB& other : solids) {
            const bool sameBand = other.min.y < block.max.y && other.max.y > block.min.y;
            if (!sameBand) {
                continue;
            }
            if (other.min.x < left && other.max.x >= left - kHoverSlideJoinGap) {
                left = other.min.x;
                extended = true;
            }
            if (other.max.x > right && other.min.x <= right + kHoverSlideJoinGap) {
                right = other.max.x;
                extended = true;
            }
        }
    }
    // 近い方の端の外まで、体の幅ぶん出るように少しずつ動かす
    const float toLeft = pos_.x - (left - halfWidth);
    const float toRight = (right + halfWidth) - pos_.x;
    const float step = EnemyTuning::GetInstance()->Basic().approachSpeed * kHoverSlideSpeedScale;
    pos_.x += toLeft <= toRight ? -(std::min)(step, toLeft) : (std::min)(step, toRight);
}

/** @brief 体の真ん中が低い段差の中に入っていたら段差の上へ乗せる */
void EnemyEntity::LiftOutOfEmbeddedStep(const std::vector<engine::AABB>& solids, float footOffset) {
    // 打ち上げから元の高さへ下りた時や押されて段差の下へ入った時などで、体の真ん中が低い段差の中に入っていたら段差の上へ乗せる
    // 体の真ん中まで入り込むと横の押し出しでは出られず、埋まったまま倒せなくなるため
    const float foot = pos_.y - footOffset;
    for (const engine::AABB& block : solids) {
        const bool footInside = pos_.z >= block.min.z && pos_.z <= block.max.z && pos_.x > block.min.x && pos_.x < block.max.x
            && block.min.y < foot + kEmbeddedProbeHeight && foot < block.max.y - kEmbeddedTolerance;
        if (footInside && block.max.y - foot <= kEmbeddedLiftMax) {
            pos_.y = block.max.y + footOffset;
            fallVelY_ = 0.0f;
        }
    }
}

/** @brief 地形に合わせて高さを変える（壁を登る・段差に乗る・足場から落ちる） */
void EnemyEntity::UpdateTerrain(const std::vector<engine::AABB>& solids) {
    // 打ち上げや倒れた後の落下は別の処理が動かして飛ぶ種類は地形に関係なく浮く（上下から足場に入った分だけ押し出す）
    if (defeated_ || isLaunched_ || archetype_->Hovers() || IsScripted()) {
        climbing_ = false;
        fallVelY_ = 0.0f;
        if (archetype_->Hovers() && !defeated_ && !isLaunched_ && !IsScripted()) {
            PushHoverOutOfBlocksVertically(solids);
        }
        return;
    }
    const BasicEnemyTuning& tuning = EnemyTuning::GetInstance()->Basic();
    const EnemySeparationTuning& separation = EnemyTuning::GetInstance()->Separation();
    const float halfWidth = WallBodyHalfWidth(separation.bodyHalfWidth);
    const float height = WallBodyHeight(separation.wallBandTop);
    const float footOffset = tuning.corpseFootOffset;
    const float startY = pos_.y;
    const auto spansDepth = [this](const engine::AABB& block) {
        return pos_.z >= block.min.z && pos_.z <= block.max.z;
    };

    // 歩いている向きの体の端に当たるブロックを探して上に積まれた分も含めた壁の上面を求める
    std::optional<float> wallTop;
    if (walkDirX_ != 0.0f) {
        const float edgeX = pos_.x + walkDirX_ * halfWidth;
        const auto touchesEdge = [&](const engine::AABB& block) {
            return spansDepth(block) && edgeX + separation.wallContactMargin > block.min.x
                && edgeX - separation.wallContactMargin < block.max.x;
        };
        for (const engine::AABB& block : solids) {
            if (touchesEdge(block) && block.max.y > pos_.y + separation.wallBandBottom && block.min.y < pos_.y + height) {
                wallTop = wallTop ? (std::max)(*wallTop, block.max.y) : block.max.y;
            }
        }
        // 接しているブロックが新しく見つからなくなるまで、上へたどる（並べた壁は1個ずつのブロックになっている）
        for (bool extended = wallTop.has_value(); extended;) {
            extended = false;
            for (const engine::AABB& block : solids) {
                if (touchesEdge(block) && block.min.y <= *wallTop + separation.wallContactMargin && block.max.y > *wallTop) {
                    wallTop = block.max.y;
                    extended = true;
                }
            }
        }
    }
    LiftOutOfEmbeddedStep(solids, footOffset);
    // 登れる高さの壁で、頭の上が塞がれていなければ登る（頭の判定は壁に掛からないよう体の中ほどだけで見る）
    constexpr float kHeadCheckWidthRatio = 0.5f;
    const float headHalfWidth = halfWidth * kHeadCheckWidthRatio;
    const bool headBlocked = std::any_of(solids.begin(), solids.end(), [&](const engine::AABB& block) {
        return spansDepth(block) && pos_.x + headHalfWidth > block.min.x && pos_.x - headHalfWidth < block.max.x
            && block.max.y > pos_.y + height && block.min.y < pos_.y + height + tuning.climbSpeed;
    });
    climbing_ = wallTop && !headBlocked && *wallTop + footOffset - pos_.y <= tuning.climbMaxHeight;
    if (climbing_) {
        pos_.y = (std::min)(pos_.y + tuning.climbSpeed, *wallTop + footOffset);
        fallVelY_ = 0.0f;
    } else if (const auto floor = FindSupportingFloor(pos_, halfWidth, 0.0f, footOffset - tuning.stepUpHeight, solids)) {
        // 足元が床より下なら段差に乗せ、上なら重力で落とす（床が無い場所では配置した高さのまま）
        const float standY = *floor + footOffset;
        if (pos_.y <= standY) {
            pos_.y = standY;
            fallVelY_ = 0.0f;
        } else {
            fallVelY_ -= tuning.gravity;
            pos_.y = (std::max)(pos_.y + fallVelY_, standY);
        }
    }
    if (pos_.y != startY) {
        RefreshVisualTransforms();
    }
}

/** @brief 段差を登らない敵の体の真ん中が段差の中に入っていたら、近い方の横の外へ出す */
void EnemyEntity::PushOutOfEmbeddedBlocks(const std::vector<engine::AABB>& solids) {
    if (defeated_ || isLaunched_ || archetype_->Hovers() || IsScripted()) {
        return;
    }
    const BasicEnemyTuning& tuning = EnemyTuning::GetInstance()->Basic();
    const EnemySeparationTuning& separation = EnemyTuning::GetInstance()->Separation();
    const float halfWidth = WallBodyHalfWidth(separation.bodyHalfWidth);
    const float height = WallBodyHeight(separation.wallBandTop);
    const float foot = pos_.y - tuning.corpseFootOffset;
    const float startX = pos_.x;
    for (int pass = 0; pass < kEmbeddedPushPasses; ++pass) {
        // 体の真ん中が入っていて、足元から頭までの高さに掛かる箱（足元の床と頭の上の天井は除く）
        const auto inside = std::find_if(solids.begin(), solids.end(), [&](const engine::AABB& block) {
            return pos_.z >= block.min.z && pos_.z <= block.max.z && pos_.x > block.min.x && pos_.x < block.max.x
                && block.min.y < foot + kEmbeddedProbeHeight && block.max.y > foot + kEmbeddedTolerance && block.min.y < foot + height;
        });
        if (inside == solids.end()) {
            break;
        }
        const float left = inside->min.x - halfWidth - kEmbeddedSideClearance;
        const float right = inside->max.x + halfWidth + kEmbeddedSideClearance;
        pos_.x = pos_.x - left <= right - pos_.x ? left : right;
    }
    if (pos_.x != startX) {
        RefreshVisualTransforms();
    }
}

} // namespace engine::game
