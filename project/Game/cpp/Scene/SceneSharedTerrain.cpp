/** @file SceneSharedTerrain.cpp
 *  @brief プレイヤーの高速移動と地形の衝突判定
 */
#include "SceneShared.h"
#include "Player.h"
#include <algorithm>
#include <cmath>

namespace engine::game::sceneShared {
namespace {
constexpr float kWallColumnTolerance = 0.05f; // 真ん中の横の位置がこれだけ近いブロックは、同じ列に積まれた壁とみなす
constexpr float kHalf = 0.5f; // 箱の真ん中を出す割合
} // namespace

/** @brief 移動前後の体の高さで壁の列を横切ったか調べる */
bool DidPlayerCrossWall(const Player& player, const Vector3& from, const Vector3& to, const std::vector<AABB>& solids) {
    if (from.x == to.x) {
        return false;
    }
    // 体の高さは動く前と後の両方で見る（跳び越えた壁や、上から落ちてきた所の床は数えない）
    const AABB now = player.GetCollider().aabb;
    const Vector3& current = player.GetPosition();
    const float bottomOffset = now.min.y - current.y + kFootClearance;
    const float topOffset = now.max.y - current.y;
    const auto atBodyHeight = [&](const AABB& solid, float y) {
        return solid.max.y > y + bottomOffset && solid.min.y < y + topOffset;
    };
    const float minX = (std::min)(from.x, to.x);
    const float maxX = (std::max)(from.x, to.x);
    // 高さ1のブロックを積んだ壁もあるので、横切った真ん中の位置に並ぶブロックを1本の列として見て、
    // 動く前の体の高さにも動いた後の体の高さにも、その列のどれかがあれば壁を横切ったとみなす（低い壁を跳び越えた時は数えない）
    const auto columnAt = [&](float centerX, float y) {
        return std::any_of(solids.begin(), solids.end(), [&](const AABB& other) {
            return std::abs((other.min.x + other.max.x) * kHalf - centerX) < kWallColumnTolerance && atBodyHeight(other, y);
        });
    };
    for (const AABB& solid : solids) {
        const float centerX = (solid.min.x + solid.max.x) * kHalf;
        if (minX < centerX && centerX < maxX && columnAt(centerX, from.y) && columnAt(centerX, to.y)) {
            return true;
        }
    }
    return false;
}

/** @brief 壁を横切った時は移動前の横位置へ戻す */
void RestorePlayerAtWall(Player& player, const Vector3& from, const std::vector<AABB>& terrain) {
    Vector3 position = player.GetPosition();
    if (DidPlayerCrossWall(player, from, position, terrain)) {
        position.x = from.x;
        player.SetPosition(position);
    }
}
} // namespace engine::game::sceneShared
