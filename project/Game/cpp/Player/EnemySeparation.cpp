/** @file EnemySeparation.cpp
 * @brief 敵の壁接触・敵どうし・プレイヤーとの重なりに基づく位置補正
 */
#include "EnemySeparation.h"
#include "UniformGridX.h"
#include "IEnemyEntity.h"
#include "EnemyTuning.h"
#include "SmokeTestRunner.h"
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <optional>
#include <numeric>
#include <utility>
namespace engine::game {
namespace {
/** @brief 壁と当たる体の大きさ（敵の種類ごとに違う） */
struct WallBodyShape {
    float halfWidth;
    float height;
};

/** @brief 敵の体のうち壁と当たる範囲（足元の床に掛からないよう、位置より少し上から頭まで） */
engine::AABB EnemyWallBody(const Vector3& pos, const WallBodyShape& shape, const EnemySeparationTuning& tuning) {
    return { { pos.x - shape.halfWidth, pos.y + tuning.wallBandBottom, pos.z },
        { pos.x + shape.halfWidth, pos.y + shape.height, pos.z } };
}

/** @brief 体がブロックと横に重なっているか（奥行きは敵の位置の1点で見る） */
bool OverlapsWall(const engine::AABB& body, const engine::AABB& wall) {
    return body.max.y > wall.min.y && body.min.y < wall.max.y
        && body.min.z >= wall.min.z && body.max.z <= wall.max.z
        && body.max.x > wall.min.x && body.min.x < wall.max.x;
}

/** @brief 壁と体のすき間（押し出した直後に計算の誤差で触れたままにならないように） */
constexpr float kWallClearance = 0.001f;
// 地形全体の端をこれ以内だけ越えた敵は端の内側へ止める（天井まで打ち上げられた敵は端の壁の上を越えて吹き飛ぶので）、これより遠くは抜けた不具合として持ち場へ戻す
constexpr float kEdgeSlipMargin = 2.0f;

/**
 * @brief 体が横から壁にめり込んでいるか（上下に浅く掛かっているだけの物は横の押し出しの相手にしない）
 * @note 高く跳んで頭が天井に少し入った時に、横一列に並んだ天井の端の外まで押し出さないように
 */
bool OverlapsSideWall(const engine::AABB& body, const engine::AABB& wall) {
    if (!OverlapsWall(body, wall)) {
        return false;
    }
    const float verticalDepth = (std::min)(body.max.y, wall.max.y) - (std::max)(body.min.y, wall.min.y);
    const float horizontalDepth = (std::min)(body.max.x - wall.min.x, wall.max.x - body.min.x);
    return verticalDepth >= horizontalDepth;
}

/** @brief その横位置に置いた体が、どれかの壁に横からめり込んでいるか */
bool OverlapsAnyWall(float x, const Vector3& pos, const WallBodyShape& shape, const std::vector<engine::AABB>& walls, const UniformGridX& grid, std::vector<uint32_t>& candidates, const EnemySeparationTuning& tuning) {
    const engine::AABB body = EnemyWallBody({ x, pos.y, pos.z }, shape, tuning);
    grid.Query(body.min.x, body.max.x, candidates);
    return std::any_of(candidates.begin(), candidates.end(), [&](uint32_t index) {
        return OverlapsSideWall(body, walls[index]);
    });
}

/** @brief その横位置の体の真下に、地形が1つでもあるか（無ければステージの外とみなす） */
bool HasTerrainBelow(float x, const Vector3& pos, const WallBodyShape& shape, const std::vector<engine::AABB>& walls, const UniformGridX& grid, std::vector<uint32_t>& candidates, const EnemySeparationTuning& tuning) {
    const float bodyBottom = pos.y + tuning.wallBandBottom;
    grid.Query(x - shape.halfWidth, x + shape.halfWidth, candidates);
    return std::any_of(candidates.begin(), candidates.end(), [&](uint32_t index) {
        const engine::AABB& wall = walls[index];
        return wall.max.y <= bodyBottom && x + shape.halfWidth > wall.min.x && x - shape.halfWidth < wall.max.x
            && pos.z >= wall.min.z && pos.z <= wall.max.z;
    });
}

/** @brief 壁にめり込んでいれば、どの壁にもめり込まない一番近い横位置を返す（真下に地形がある所を優先してステージの端の壁の外へは出さない） */
float PushOutOfWalls(const Vector3& pos, const WallBodyShape& shape, const std::vector<engine::AABB>& walls, const UniformGridX& grid, std::vector<uint32_t>& candidates, const EnemySeparationTuning& tuning) {
    if (!OverlapsAnyWall(pos.x, pos, shape, walls, grid, candidates, tuning)) {
        return pos.x;
    }
    // 並べた壁は1マスずつのブロックなので、1個ずつ浅い側へ押すと隣のブロックへ押し込んで行き来する
    // 体が掛かる高さの壁の左右の端を候補にして、どの壁にも掛からない一番近い所を選ぶ
    const engine::AABB body = EnemyWallBody(pos, shape, tuning);
    std::optional<float> best;
    std::optional<float> bestOutside; // 真下に何も無い所（ステージの外）、ほかに無い時だけ使う
    for (const engine::AABB& wall : walls) {
        if (body.max.y <= wall.min.y || body.min.y >= wall.max.y || body.min.z < wall.min.z || body.max.z > wall.max.z) {
            continue;
        }
        // 上下に浅く掛かっているだけの物（天井・床）の端は候補にしない
        // ただし、めり込みの判定（OverlapsSideWall）で横からめり込んでいるとみなした物は、薄い足場でもその端を候補にする
        // （候補に入れないと、近くの端へ出せずに遠くの壁の端まで一気に飛ばしてしまう）
        const float verticalDepth = (std::min)(body.max.y, wall.max.y) - (std::max)(body.min.y, wall.min.y);
        if (verticalDepth < shape.halfWidth && !OverlapsSideWall(body, wall)) {
            continue;
        }
        const float candidatePositions[] = {
            wall.min.x - shape.halfWidth - kWallClearance,
            wall.max.x + shape.halfWidth + kWallClearance,
        };
        for (float candidate : candidatePositions) {
            if (OverlapsAnyWall(candidate, pos, shape, walls, grid, candidates, tuning)) {
                continue;
            }
            std::optional<float>& slot = HasTerrainBelow(candidate, pos, shape, walls, grid, candidates, tuning) ? best : bestOutside;
            if (!slot || std::abs(candidate - pos.x) < std::abs(*slot - pos.x)) {
                slot = candidate;
            }
        }
    }
    return best ? *best : bestOutside.value_or(pos.x);
}

/** @brief fromXからtoXへ横に動かす途中で新しく当たる壁があれば、その手前で止めた横位置を返す（fromXで既に掛かっている壁は見ない） */
float StopAtFirstWall(float fromX, float toX, const Vector3& pos, const WallBodyShape& shape, const std::vector<engine::AABB>& walls, const UniformGridX& grid, std::vector<uint32_t>& candidates, const EnemySeparationTuning& tuning) {
    if (fromX == toX) {
        return toX;
    }
    const engine::AABB body = EnemyWallBody(pos, shape, tuning);
    const bool movingRight = toX > fromX;
    const float sweepMinX = (std::min)(fromX, toX) - shape.halfWidth;
    const float sweepMaxX = (std::max)(fromX, toX) + shape.halfWidth;
    float stopX = toX;
    grid.Query(sweepMinX, sweepMaxX, candidates);
    for (uint32_t index : candidates) {
        const engine::AABB& wall = walls[index];
        const bool atBodyHeight = body.max.y > wall.min.y && body.min.y < wall.max.y && body.min.z >= wall.min.z && body.max.z <= wall.max.z;
        const bool overlappedBefore = fromX + shape.halfWidth > wall.min.x && fromX - shape.halfWidth < wall.max.x;
        if (!atBodyHeight || overlappedBefore || sweepMaxX <= wall.min.x || sweepMinX >= wall.max.x) {
            continue;
        }
        stopX = movingRight ? (std::min)(stopX, wall.min.x - shape.halfWidth - kWallClearance)
                            : (std::max)(stopX, wall.max.x + shape.halfWidth + kWallClearance);
    }
    return stopX;
}

/** @brief 指定した向き（左=-1, 右=+1）のすぐ横に壁があるか（その向きへは押されても動けない） */
bool WallOnSide(const Vector3& pos, const WallBodyShape& shape, float side, const std::vector<engine::AABB>& walls, const UniformGridX& grid, std::vector<uint32_t>& candidates, const EnemySeparationTuning& tuning) {
    // 体のその向きの端だけを細い帯で調べる（反対側の壁に触れていても誤判定しない）
    const float margin = tuning.wallContactMargin;
    engine::AABB probe = EnemyWallBody(pos, shape, tuning);
    const float edgeX = side < 0.0f ? probe.min.x : probe.max.x;
    probe.min.x = edgeX - margin;
    probe.max.x = edgeX + margin;
    grid.Query(probe.min.x, probe.max.x, candidates);
    return std::any_of(candidates.begin(), candidates.end(), [&](uint32_t index) {
        return OverlapsWall(probe, walls[index]);
    });
}
/** @brief ステージの外へ出た敵を、自動テストプレイの監視に知らせる（どこから出たかを後で追えるように） */
void ReportEscapedEnemy(const Vector3& position) {
    constexpr size_t kTextCapacity = 256; // 日本語の説明と位置が入る長さ
    constexpr const char* kFormat = "(%.1f, %.1f) で地形全体の端より外へ出ていたので持ち場へ戻した";
    char text[kTextCapacity];
    std::snprintf(text, sizeof(text), kFormat, position.x, position.y);
    SmokeTestRunner::ReportIssue("敵の位置", "ステージの外へ出た", text);
}

/** @brief 地形全体の左右の端（地形が無ければ空） */
std::optional<std::pair<float, float>> TerrainExtentX(const std::vector<engine::AABB>& walls) {
    if (walls.empty()) {
        return std::nullopt;
    }
    float minX = walls.front().min.x;
    float maxX = walls.front().max.x;
    for (const engine::AABB& wall : walls) {
        minX = (std::min)(minX, wall.min.x);
        maxX = (std::max)(maxX, wall.max.x);
    }
    return std::make_pair(minX, maxX);
}
/** @brief 左右の向き */
constexpr float kLeft = -1.0f;
constexpr float kRight = 1.0f;

/** @brief 押し離し対象の敵と壁への接触状態 */
struct Body {
    IEnemyEntity* enemy;
    bool anchored; ///< 押されても動かない（ボス）
    WallBodyShape shape; ///< 壁と当たる体の大きさ
    bool wallLeft = false; ///< 左に壁が接していて左へは動けない
    bool wallRight = false; ///< 右に壁が接していて右へは動けない
    bool moved = false;
    float startX = 0.0f; ///< 押し離す前の横位置（壁から押し出した後なので壁に掛かっていない）
    /** @brief 指定した向き（左=-1, 右=+1）に壁が無く、横へずれられるか（固定かどうかは見ない） */
    bool CanSlide(float side) const {
        return !(side < 0.0f ? wallLeft : wallRight);
    }
    /** @brief 指定した向き（左=-1, 右=+1）へほかの敵に押された時に動けるか */
    bool CanMove(float side) const {
        return !anchored && CanSlide(side);
    }
};

/** @brief 地形の外へ出た敵や壁にめり込んだ敵を戻して左右に壁があるかを調べる */
void SettleOnTerrain(std::vector<Body>& bodies, const std::vector<AABB>& walls, const UniformGridX& grid,
    std::vector<uint32_t>& candidates, const EnemySeparationTuning& tuning) {
    const std::optional<std::pair<float, float>> extent = TerrainExtentX(walls);
    // 自分の移動で壁にめり込んだ敵を先に押し戻して壁際の敵は壁の方へは押されないようにする
    for (Body& body : bodies) {
        Vector3 pos = body.enemy->GetPosition();
        const float startX = pos.x;
        // 地形全体の端より外（端の壁の向こう）へ出てしまった敵は、どの道で出たかに関係なく、持ち場へ戻してから押し出す
        // （端に置くと、部屋から遠いステージの端に敵が現れてしまう、持ち場を持たない種類だけ端の内側へ寄せる）
        if (extent && (pos.x - body.shape.halfWidth < extent->first || pos.x + body.shape.halfWidth > extent->second)) {
            const float overshoot = (std::max)(extent->first - (pos.x - body.shape.halfWidth), (pos.x + body.shape.halfWidth) - extent->second);
            const bool slipped = overshoot <= kEdgeSlipMargin;
            if (!slipped) {
                ReportEscapedEnemy(pos);
            }
            if (!slipped && body.enemy->ReturnHome()) {
                pos = body.enemy->GetPosition();
            } else {
                pos.x = std::clamp(pos.x, extent->first + body.shape.halfWidth, (std::max)(extent->first + body.shape.halfWidth, extent->second - body.shape.halfWidth));
            }
        }
        const float resolvedX = PushOutOfWalls(pos, body.shape, walls, grid, candidates, tuning);
        body.moved = resolvedX != startX;
        pos.x = resolvedX;
        body.enemy->SetPosition(pos);
        body.startX = pos.x;
        body.wallLeft = WallOnSide(pos, body.shape, kLeft, walls, grid, candidates, tuning);
        body.wallRight = WallOnSide(pos, body.shape, kRight, walls, grid, candidates, tuning);
    }
}

/** @brief 近すぎる2体の組ごとに横へ押し離す */
void SeparatePairs(std::vector<Body>& bodies, const EnemySeparationTuning& tuning) {
    // 押し出しの強さは0〜1に丸める（1で一度に重なりを全部解く）
    const float pushRate = std::clamp(tuning.pushRate, 0.0f, 1.0f);
    // 近すぎる2体の組ごとに横へ押し離す
    std::vector<size_t> order(bodies.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return bodies[a].enemy->GetPosition().x < bodies[b].enemy->GetPosition().x;
    });
    for (size_t i = 0; i < order.size(); ++i) {
        for (size_t j = i + 1; j < order.size(); ++j) {
            Body& a = bodies[order[i]];
            Body& b = bodies[order[j]];
            Vector3 posA = a.enemy->GetPosition();
            Vector3 posB = b.enemy->GetPosition();
            const float dx = posB.x - posA.x;
            const float distanceX = std::abs(dx);
            if (distanceX >= tuning.minDistanceX) {
                break;
            }
            if (distanceX >= tuning.minDistanceX || std::abs(posB.y - posA.y) >= tuning.minDistanceY) {
                continue;
            }
            // 真上に重なっている時は並び順で向きを決め、2体が同じ側へ逃げないようにする
            const float direction = distanceX > 0.0f ? (dx > 0.0f ? 1.0f : -1.0f) : 1.0f;
            const float push = (tuning.minDistanceX - distanceX) * pushRate;
            // Aは-direction、Bは +directionへずれる、片方が動けない時はもう片方が全部ずれ、両方動ける時は半分ずつ
            const bool canMoveA = a.CanMove(-direction);
            const bool canMoveB = b.CanMove(direction);
            if (!canMoveA && !canMoveB) {
                continue;
            }
            const float shareA = !canMoveB ? 1.0f : (!canMoveA ? 0.0f : 0.5f);
            const float shareB = 1.0f - shareA;
            posA.x -= direction * push * shareA;
            posB.x += direction * push * shareB;
            a.enemy->SetPosition(posA);
            b.enemy->SetPosition(posB);
            a.moved = a.moved || shareA > 0.0f;
            b.moved = b.moved || shareB > 0.0f;
        }
    }
}

/** @brief プレイヤーに近すぎる敵を、プレイヤーと反対側へ離す */
void PushFromPlayer(std::vector<Body>& bodies, const Vector3& playerPosition, const EnemySeparationTuning& tuning) {
    const float playerPushRate = std::clamp(tuning.playerPushRate, 0.0f, 1.0f);
    for (Body& body : bodies) {
        // 回り込み中も地形や他の敵との衝突は通常どおり解決する
        if (body.enemy->PassesThroughPlayer()) {
            continue;
        }
        Vector3 pos = body.enemy->GetPosition();
        const float dx = pos.x - playerPosition.x;
        const float distanceX = std::abs(dx);
        if (distanceX >= tuning.playerMinDistanceX || std::abs(pos.y - playerPosition.y) >= tuning.playerMinDistanceY) {
            continue;
        }
        // 真上に重なっている時は右へ逃がす
        const float direction = dx < 0.0f ? kLeft : kRight;
        if (!body.CanSlide(direction)) {
            continue;
        }
        pos.x += direction * (tuning.playerMinDistanceX - distanceX) * playerPushRate;
        body.enemy->SetPosition(pos);
        body.moved = true;
    }
}

} // namespace
/** @brief 壁・敵どうし・プレイヤーとの重なりを解消して見た目を更新した敵を返す */
std::vector<IEnemyEntity*> EnemySeparation::Resolve(const std::vector<Target>& targets, const std::vector<AABB>& walls,
    const std::optional<Vector3>& playerPosition) {
    UniformGridX grid;
    grid.Build(walls);
    std::vector<uint32_t> candidates;
    const EnemySeparationTuning& tuning = EnemyTuning::GetInstance()->Separation();
    // 敵ごとに動かせるか・左右に壁があるかを持つ
    std::vector<Body> bodies;
    for (const auto& [enemy, anchored] : targets) {
        bodies.push_back({ enemy, anchored, { enemy->WallBodyHalfWidth(tuning.bodyHalfWidth), enemy->WallBodyHeight(tuning.wallBandTop) } });
    }
    std::vector<IEnemyEntity*> moved;
    SettleOnTerrain(bodies, walls, grid, candidates, tuning);

    SeparatePairs(bodies, tuning);

    // プレイヤーに近すぎる敵を、プレイヤーと反対側へ離す（プレイヤーはボスにも押されないよう、ボスも離す）
    // 壁際で離れられない時は、プレイヤー側の押し出し（Player::ResolveEnemyOverlap）に任せる
    if (playerPosition) {
        PushFromPlayer(bodies, *playerPosition, tuning);
    }

    // 動いた敵だけを後始末して呼び出し側へ返す
    for (Body& body : bodies) {
        if (!body.moved) {
            continue;
        }
        // 押し離しで壁へ入った分も戻してから見た目へ反映する、何度も押されて壁の真ん中を越えると、
        // 一番近い外側が壁の向こう側になるので、まず押される前の位置から押された向きへ進めて最初の壁で止める
        Vector3 pos = body.enemy->GetPosition();
        pos.x = StopAtFirstWall(body.startX, pos.x, pos, body.shape, walls, grid, candidates, tuning);
        pos.x = PushOutOfWalls(pos, body.shape, walls, grid, candidates, tuning);
        body.enemy->SetPosition(pos);
        body.enemy->RefreshVisualTransforms();
        moved.push_back(body.enemy);
    }
    return moved;
}
}
