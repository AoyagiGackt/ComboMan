/**
 * @file StageEditorRuntimeQueries.cpp
 * @brief 配置物の描画・衝突形状・実行時情報の取得
 */
#include "StageEditor.h"
#include "EngineContext.h"
#include "GimmickMotion.h"
#include "GroundSupport.h"
#include "ObjectKind.h"
#include "Camera.h"
#include "DirectXCommon.h"
#include "EnemyEntity.h"
#include "EnemyRegistry.h"
#include "EnemyTuning.h"
#include "FontRenderer.h"
#include "GameConstants.h"
#include "GameFlags.h"
#include "Input.h"
#include "KnightEnemy.h"
#include "Model.h"
#include "ModelCommon.h"
#include "ModelManager.h"
#include "Object3d.h"
#include "ParallelBundleRecorder.h"
#include "ParticleManager.h"
#include "Player.h"
#include "PlayerBridge.h"
#include "SceneShared.h"
#include "ScreenFlash.h"
#include "SrvManager.h"
#include "StringUtility.h"
#include "TimeManager.h"
#include "UiTheme.h"
#include "WinApp.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <random>
#include <set>
using namespace engine::graphics;

namespace engine::game {
namespace {
/**
 * @brief 点をX → Y → Zの順にオイラー角で回す（配置物の回転と同じ順）
 * @param value 回す点
 * @param rotation 各軸の回転角（ラジアン）
 */
Vector3 RotateEulerXYZ(const Vector3& value, const Vector3& rotation) {
    const float cx = std::cos(rotation.x), sx = std::sin(rotation.x);
    const float cy = std::cos(rotation.y), sy = std::sin(rotation.y);
    const float cz = std::cos(rotation.z), sz = std::sin(rotation.z);
    Vector3 result = value;
    result = { result.x, result.y * cx - result.z * sx, result.y * sx + result.z * cx };
    result = { result.x * cy + result.z * sy, result.y, -result.x * sy + result.z * cy };
    return { result.x * cz - result.y * sz, result.x * sz + result.y * cz, result.z };
}
/** @brief 回転した箱の全頂点を囲むワールド座標の箱を求める */
engine::AABB MakeRotatedBounds(const Vector3& center, const Vector3& halfExtent, const Vector3& rotation) {
    Vector3 lower = { FLT_MAX, FLT_MAX, FLT_MAX };
    Vector3 upper = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
    for (float x : { -halfExtent.x, halfExtent.x }) {
        for (float y : { -halfExtent.y, halfExtent.y }) {
            for (float z : { -halfExtent.z, halfExtent.z }) {
                const Vector3 corner = center + RotateEulerXYZ({ x, y, z }, rotation);
                lower = { (std::min)(lower.x, corner.x), (std::min)(lower.y, corner.y), (std::min)(lower.z, corner.z) };
                upper = { (std::max)(upper.x, corner.x), (std::max)(upper.y, corner.y), (std::max)(upper.z, corner.z) };
            }
        }
    }
    return { lower, upper };
}
} // namespace

/** @brief 描画資源の所有権を保持したまま色と描画行列を更新する */
void stageEditor::BreakableRef::SetColor(const Vector4& color) const {
    object_->SetColor(color);
    object_->Update();
}

/** @brief solid=trueのオブジェクトのワールドAABB一覧を返す（毎フレーム呼ぶ想定） */
std::vector<engine::AABB> StageEditor::GetSolidColliders() const {
    return CollectSolidColliders(true);
}

/** @brief 敵の体を除いた壁と床だけの当たり判定の一覧を返す */
std::vector<engine::AABB> StageEditor::GetTerrainColliders() const {
    return CollectSolidColliders(false);
}

/** @brief 見えて動いているブランコの位置と角度と揺れの速さを集める */
std::vector<StageEditor::SwingState> StageEditor::GetSwingStates() const {
    // 角速度は式を知らなくても求まるよう、前後の時刻の角度の差から出す
    constexpr float kSpeedSampleSeconds = 1.0f / 120.0f;
    // 場面はこのフレームのruntimeTimerを進める前に聞くので、当たり判定と同じくこのフレーム分を足して見た目の綱とそろえる
    const float motionDelta = ShouldPauseGame() || gameplayHeld_ ? 0.0f : engine::Services().time->GetDeltaTime();
    std::vector<SwingState> result;
    for (const auto& entry : objects_) {
        if (!entry.runtimeActive || !entry.visibleOverride) {
            continue;
        }
        const GimmickMotion* motion = ObjectKind::Of(entry.desc.kind).MotionOf(entry.desc);
        if (motion == nullptr || !motion->IsGrabbableSwing()) {
            continue;
        }
        const float timer = entry.runtimeTimer + motionDelta;
        const float before = motion->Evaluate(entry.desc, timer - kSpeedSampleSeconds).rotation.z;
        const float after = motion->Evaluate(entry.desc, timer + kSpeedSampleSeconds).rotation.z;
        SwingState swing;
        swing.name = entry.desc.name;
        swing.pivot = WorldPositionOf(entry.desc);
        swing.length = std::abs(entry.desc.scale.y);
        swing.angle = entry.desc.rotation.z + motion->Evaluate(entry.desc, timer).rotation.z;
        swing.angularSpeed = (after - before) / (2.0f * kSpeedSampleSeconds);
        result.push_back(swing);
    }
    return result;
}

/** @brief カメラが動ける範囲を測るための当たり判定の一覧を返す（敵の体と、条件で開く扉を除いた地形だけ） */
std::vector<engine::AABB> StageEditor::GetCameraBoundColliders() const {
    return CollectSolidColliders(false, false);
}

/** @brief 条件が成立するまで道を塞いでいる、まだ閉まっている扉の当たり判定の一覧を返す */
std::vector<engine::AABB> StageEditor::GetClosedGateColliders() const {
    std::vector<engine::AABB> result;
    for (const auto& entry : objects_) {
        if (!entry.runtimeActive || !entry.visibleOverride || !IsClosedGate(entry.desc)) {
            continue;
        }
        // 列配置の各実体ごとに、回した箱を囲む軸平行の箱にする（CollectSolidCollidersと同じ形）
        const ObjectDesc& desc = entry.desc;
        const Vector3 basePos = WorldPositionOf(desc);
        const Vector3 half = { 0.5f * std::abs(desc.scale.x), 0.5f * std::abs(desc.scale.y), 0.5f * std::abs(desc.scale.z) };
        for (int i = 0; i < static_cast<int>(entry.instances.size()); ++i) {
            result.push_back(MakeRotatedBounds(PlacementInstancePosition(desc, basePos, i), half, desc.rotation));
        }
    }
    return result;
}

/** @brief 読み込み時の埋まりを調べるために有効な置物の名前と箱を返す */
std::vector<StageEditor::PlacementItem> StageEditor::GetPlacementItems() const {
    constexpr float kHalf = 0.5f; // 中心から各面までの距離に換算するための倍率
    constexpr float kNoBlastRadius = 0.0f; // 爆風を持たない壊せる物を区別する境界
    std::vector<PlacementItem> items;
    for (const auto& entry : objects_) {
        const ObjectDesc& desc = entry.desc;
        const bool pickup = desc.kind == objectKindName::kPickup;
        if ((!pickup && desc.kind != objectKindName::kBreakable) || desc.solid || !entry.runtimeActive
            || !entry.visibleOverride || entry.breakableDestroyed || entry.pickupCollected) {
            continue;
        }
        const Vector3 center = WorldPositionOf(desc);
        const Vector3 half = { std::abs(desc.scale.x) * kHalf, std::abs(desc.scale.y) * kHalf, std::abs(desc.scale.z) * kHalf };
        items.push_back({ desc.name, center, { Subtract(center, half), center + half }, pickup, !pickup && desc.breakableRadius > kNoBlastRadius });
    }
    return items;
}

/** @brief 配置時から動いた置物も調べられるよう現在の位置を渡す */
void StageEditor::ForEachActivePlacement(const std::function<void(const std::string&, const Vector3&)>& visit) const {
    for (const auto& entry : objects_) {
        const auto& kind = entry.desc.kind;
        // 床や壁などの地形と飾り（prop）は、そばにいるだけで数えると得点が当たり前に入るので除く
        if (kind != objectKindName::kGimmick && kind != objectKindName::kBreakable && kind != objectKindName::kPickup) {
            continue;
        }
        if (!IsEntryDrawable(entry)) {
            continue;
        }
        for (const auto& instance : entry.instances) {
            visit(entry.desc.name, instance->GetTransform().translate);
        }
    }
}

/** @brief 武器の有無にかかわらず爆弾で押し戻す対象の敵を配置名とともに渡す */
void StageEditor::ForEachBombBlockingEnemy(const std::function<void(const std::string&, const EnemyEntity&)>& visit) const {
    for (const auto& entry : objects_) {
        if (entry.runtimeActive && entry.enemy && !entry.desc.isStageBoss && !entry.enemy->IsDefeated()) {
            visit(entry.desc.name, *entry.enemy);
        }
    }
}

/** @brief 敵を手前で止める壊れていない爆弾の箱を集める */
std::vector<engine::AABB> StageEditor::CollectBombBlockers() const {
    // 2.5Dのステージの奥行きの半分、敵の体は奥行きの1点で見るので手前から奥まで全部を塞ぐ
    constexpr float kStageHalfDepth = 0.5f;
    // 拡縮1の箱の半分の大きさ
    constexpr float kUnitHalfExtent = 0.5f;
    std::vector<engine::AABB> result;
    for (const auto& entry : objects_) {
        const ObjectDesc& desc = entry.desc;
        // 爆風を持つ物だけ（壊せる壁はもともとsolidで地形に入っている）
        if (desc.kind != objectKindName::kBreakable || desc.breakableRadius <= 0.0f || desc.solid
            || !entry.runtimeActive || !entry.visibleOverride || entry.breakableDestroyed) {
            continue;
        }
        const Vector3 center = WorldPositionOf(desc);
        const float halfX = kUnitHalfExtent * std::abs(desc.scale.x);
        const float halfY = kUnitHalfExtent * std::abs(desc.scale.y);
        result.push_back({ { center.x - halfX, center.y - halfY, -kStageHalfDepth }, { center.x + halfX, center.y + halfY, kStageHalfDepth } });
    }
    return result;
}

/** @brief 配置物を今の当たり判定の対象にするかを返す、ギミックの動きで一時的に消えているかは見ない */
bool StageEditor::IsSolidColliderEntry(const ObjectEntry& entry, bool includeEnemyBodies, bool includeGates, const ObjectDesc* ignored) const {
    if (&entry.desc == ignored || !entry.desc.solid || !entry.runtimeActive || !entry.visibleOverride
        || entry.pickupCollected || entry.breakableDestroyed) {
        return false;
    }
    // 地形だけが欲しい時は敵の体を除く
    if (!includeEnemyBodies && (entry.enemy || entry.knight)) {
        return false;
    }
    // 回り込み中は体の箱でもプレイヤーを押し戻さない
    if (entry.enemy && entry.enemy->PassesThroughPlayer()) {
        return false;
    }
    // solid指定のある敵でも、死体は床や壁としてプレイヤーを押し出さない
    if ((entry.enemy && entry.enemy->IsDefeated()) || (entry.knight && !entry.knight->IsAlive())) {
        return false;
    }
    // 開いていく途中で動く扉は、カメラの範囲を測る時には数えない
    if (!includeGates && IsGate(entry.desc)) {
        return false;
    }
    return true;
}

/** @brief 地形の描画モデルの三角形を1枚ずつ囲む箱をresultの後ろへ足す、モデルを読んでいなければ何もしない */
void StageEditor::AppendMeshColliders(const ObjectDesc& desc, const Vector3& basePos, std::vector<engine::AABB>& result) const {
    const std::string key = desc.model + '|' + desc.texture;
    auto modelIt = modelCache_.find(key);
    if (modelIt != modelCache_.end() && modelIt->second) {
        const auto& vertices = modelIt->second->GetVertices();
        const auto& indices = modelIt->second->GetIndices();
        // 頂点を拡縮 → 回転 → 配置位置への移動の順でワールド座標にする
        auto transformVertex = [&](const Vector4& vertex) {
            const Vector3 scaled = { vertex.x * desc.scale.x, vertex.y * desc.scale.y, vertex.z * desc.scale.z };
            return RotateEulerXYZ(scaled, desc.rotation) + basePos;
        };
        // インデックスは3つで1枚の三角形
        constexpr size_t kTriangleVertexCount = 3;
        for (size_t i = 0; i + kTriangleVertexCount <= indices.size(); i += kTriangleVertexCount) {
            const Vector3 a = transformVertex(vertices[indices[i]].position);
            const Vector3 b = transformVertex(vertices[indices[i + 1]].position);
            const Vector3 c = transformVertex(vertices[indices[i + 2]].position);
            constexpr float kColliderThickness = 0.03f;
            result.push_back({ { (std::min)({ a.x, b.x, c.x }) - kColliderThickness,
                                   (std::min)({ a.y, b.y, c.y }) - kColliderThickness,
                                   (std::min)({ a.z, b.z, c.z }) - kColliderThickness },
                { (std::max)({ a.x, b.x, c.x }) + kColliderThickness,
                    (std::max)({ a.y, b.y, c.y }),
                    (std::max)({ a.z, b.z, c.z }) + kColliderThickness } });
        }
    }
}

/** @brief solid=trueの配置物のワールドAABB一覧（includeEnemyBodies=falseなら敵の体を、includeGates=falseなら条件で開く扉を除く） */
std::vector<engine::AABB> StageEditor::CollectSolidColliders(bool includeEnemyBodies, bool includeGates,
    const ObjectDesc* ignored, bool extendGates) const {
    // 当たり判定を持ち、今ゲーム中で有効な（回収・破壊されていない）配置物だけを対象にする
    std::vector<engine::AABB> result;
    std::vector<size_t> gateIndices;
    for (const auto& entry : objects_) {
        if (!IsSolidColliderEntry(entry, includeEnemyBodies, includeGates, ignored)) {
            continue;
        }
        const ObjectDesc& desc = entry.desc;
        Vector3 basePos = WorldPositionOf(desc);
        Vector3 colliderRotation = desc.rotation;
        if (const GimmickMotion* motion = ObjectKind::Of(desc.kind).MotionOf(desc)) {
            // GetSolidColliders()はUpdateObjects()より前（このフレームのruntimeTimer加算前）に呼ばれるため、
            // そのまま使うと当たり判定が見た目より1フレーム遅れ、動く床に乗った瞬間に浮いて見える
            // このフレーム分をあらかじめ足した時刻で計算して見た目（UpdateRuntimeEntry側）と揃える
            const float motionDelta = ShouldPauseGame()
                ? gameConstants::kFrameDeltaTime
                : (gameplayHeld_ ? 0.0f : engine::Services().time->GetDeltaTime());
            const GimmickPose pose = motion->Evaluate(desc, entry.runtimeTimer + motionDelta);
            if (!pose.solid) {
                continue;
            }
            basePos = basePos + pose.position;
            colliderRotation = colliderRotation + pose.rotation;
        }
        // Terrainは描画メッシュの各三角形をAABBへ変換して表示形状の変更と同期する
        if (desc.kind == objectKindName::kTerrain && desc.meshCollider) {
            AppendMeshColliders(desc, basePos, result);
            continue;
        }
        // 回転後の表示形状を含むワールドAABBを組み立てる
        const float hx = 0.5f * std::abs(desc.scale.x);
        const float hy = 0.5f * std::abs(desc.scale.y);
        const float hz = 0.5f * std::abs(desc.scale.z);
        // 列配置の各実体ごとに、回した箱の8頂点を囲む軸平行の箱を当たり判定にする
        int instanceCount = static_cast<int>(entry.instances.size());
        for (int i = 0; i < instanceCount; ++i) {
            const Vector3 pos = PlacementInstancePosition(desc, basePos, i);
            result.push_back(MakeRotatedBounds(pos, { hx, hy, hz }, colliderRotation));
            // 条件を満たすまで閉じている扉なら、上を跳び越えられないよう後でステージ上端まで伸ばす
            if (extendGates && IsClosedGate(desc)) {
                gateIndices.push_back(result.size() - 1);
            }
        }
    }
    ExtendGatesToStageTop(result, gateIndices);
    return result;
}

#ifdef USE_IMGUI
/** @brief 回転後の底面と足場の上面から配置する高さを求める */
float StageEditor::FloorPositionY(const ObjectDesc& desc, const Vector3& world, const std::vector<engine::AABB>& floors) const {
    constexpr float kHalfExtent = 0.5f;
    const auto bounds = MakeRotatedBounds({}, { desc.scale.x * kHalfExtent, desc.scale.y * kHalfExtent,
        desc.scale.z * kHalfExtent }, desc.rotation);
    // 敵と目印は足元を基準に置く
    float offset = ObjectKind::Of(desc.kind).IsVisual() ? bounds.max.y : 0.0f;
    if (ObjectKind::Of(desc.kind).PlacesEnemy()) {
        constexpr float kKnightStandHeight = 0.9f;
        const bool knight = desc.kind == objectKindName::kEnemyKnight
            || (desc.kind == objectKindName::kSpawnPoint && desc.spawnType == "knight");
        offset = knight ? kKnightStandHeight : EnemyTuning::GetInstance()->Basic().corpseFootOffset;
    }
    // 列のどの部品も床に食い込まない高さを選ぶ
    float highest = -FLT_MAX;
    const int count = (std::max)(1, PlacementCopyCount(desc));
    for (int index = 0; index < count; ++index) {
        const Vector3 pos = PlacementInstancePosition(desc, world, index);
        const auto top = FindSupportingFloor(pos, bounds.max.x, bounds.max.z, 0.0f, floors);
        highest = (std::max)(highest, top.value_or(0.0f) + offset - (pos.y - world.y));
    }
    return highest;
}

/** @brief ひな形の全体を同じ高さだけ動かして床に乗せる */
float StageEditor::GroupFloorShift(const std::vector<ObjectDesc>& parts) const {
    if (!autoFloor_) {
        return 0.0f;
    }
    const auto floors = CollectSolidColliders(false, true, nullptr, false);
    std::optional<float> shift;
    std::map<std::string, const ObjectDesc*> parents;
    for (const auto& part : parts) {
        parents[part.name] = &part;
    }
    for (const auto& part : parts) {
        if (part.kind == objectKindName::kUIText) {
            continue;
        }
        const Vector3 world = ResolveWorldPosition(part, [&](const std::string& name) -> const ObjectDesc* {
            const auto found = parents.find(name);
            return found != parents.end() ? found->second : nullptr;
        });
        const float delta = FloorPositionY(part, world, floors) - world.y;
        shift = (std::max)(shift.value_or(delta), delta);
    }
    return shift.value_or(0.0f);
}

/** @brief 新しく置く物に自動接地の設定を適用する（背景・地形・カメラの位置・条件・文章のように、宙や奥に置く物は動かさない） */
void StageEditor::SettleNewObject(ObjectDesc& desc) const {
    static constexpr const char* kFloatingKinds[] = {
        objectKindName::kUIText, objectKindName::kBackground, objectKindName::kTerrain,
        objectKindName::kCameraPoint, objectKindName::kEventCondition,
    };
    const bool floating = std::any_of(std::begin(kFloatingKinds), std::end(kFloatingKinds), [&desc](const char* kind) {
        return desc.kind == kind;
    });
    if (autoFloor_ && !floating) {
        desc.position.y = FloorPositionY(desc, desc.position, CollectSolidColliders(false, true, nullptr, false));
    }
}
#endif

/** @brief 開き始めた扉の足元を取り出し通知を消費する */
std::vector<Vector3> StageEditor::ConsumeOpenedGatePositions() {
    std::vector<Vector3> positions;
    positions.swap(openedGatePositions_);
    return positions;
}

/** @brief 回転と列配置を含む扉の箱の下端中央を通知へ追加する */
void StageEditor::QueueOpenedGatePosition(const ObjectEntry& entry) {
    const ObjectDesc& desc = entry.desc;
    const Vector3 basePosition = WorldPositionOf(desc);
    Vector3 lower = { FLT_MAX, FLT_MAX, FLT_MAX };
    Vector3 upper = { -FLT_MAX, -FLT_MAX, -FLT_MAX };
    // 配置された全実体の回転後の頂点から箱を求める
    for (int index = 0; index < static_cast<int>(entry.instances.size()); ++index) {
        const Vector3 center = PlacementInstancePosition(desc, basePosition, index);
        const Vector3 halfExtent = { std::abs(desc.scale.x) * 0.5f,
            std::abs(desc.scale.y) * 0.5f, std::abs(desc.scale.z) * 0.5f };
        const engine::AABB bounds = MakeRotatedBounds(center, halfExtent, desc.rotation);
        lower = { (std::min)(lower.x, bounds.min.x), (std::min)(lower.y, bounds.min.y), (std::min)(lower.z, bounds.min.z) };
        upper = { (std::max)(upper.x, bounds.max.x), (std::max)(upper.y, bounds.max.y), (std::max)(upper.z, bounds.max.z) };
    }
    if (!entry.instances.empty()) {
        openedGatePositions_.push_back({ (lower.x + upper.x) * 0.5f, lower.y, (lower.z + upper.z) * 0.5f });
    }
}

/** @brief 敵を倒す等の条件が成立すると開く扉か（条件成立で消える当たり判定持ちのギミック） */
bool StageEditor::IsGate(const ObjectDesc& desc) {
    return desc.kind == objectKindName::kGimmick && desc.solid
        && !desc.activationFlag.empty() && !desc.activeWhenFlag;
}

/** @brief 敵を倒す等の条件が成立するまで道を塞ぐ扉で、まだ条件が成立していないか */
bool StageEditor::IsClosedGate(const ObjectDesc& desc) {
    return IsGate(desc) && !GameFlags::GetInstance()->GetFlag(desc.activationFlag);
}

/** @brief 閉じている扉の当たり判定を、ほかの当たり判定の上端まで伸ばす（カメラの移動範囲は変えない） */
void StageEditor::ExtendGatesToStageTop(std::vector<engine::AABB>& colliders, const std::vector<size_t>& gateIndices) {
    if (gateIndices.empty()) {
        return;
    }
    // ステージ全体の上端を求める
    float stageTop = -FLT_MAX;
    for (const engine::AABB& collider : colliders) {
        stageTop = (std::max)(stageTop, collider.max.y);
    }
    // 扉の上端をそこへそろえる
    for (size_t index : gateIndices) {
        colliders[index].max.y = (std::max)(colliders[index].max.y, stageTop);
    }
}

/** @brief kind=="breakable"で未破壊の配置物一覧を返す（毎フレーム呼ぶ想定） */
std::vector<BreakableRef> StageEditor::GetBreakables() {
    std::vector<BreakableRef> result;
    for (auto& entry : objects_) {
        if (entry.desc.kind != objectKindName::kBreakable || !entry.runtimeActive || entry.breakableDestroyed || entry.instances.empty()) {
            continue;
        }
        result.emplace_back(entry.desc, WorldPositionOf(entry.desc), entry.breakableHp, entry.breakableDestroyed, entry.instances.front().get());
    }
    return result;
}

/** @brief kind=="pickup"の回収状況を返す（HUDのx / y表示用） */
void StageEditor::GetPickupCounts(int& outCollected, int& outTotal) const {
    outCollected = 0;
    outTotal = 0;
    for (const auto& entry : objects_) {
        if (entry.desc.kind != objectKindName::kPickup || !entry.desc.enabled) {
            continue;
        }
        ++outTotal;
        if (entry.pickupCollected) {
            ++outCollected;
        }
    }
}

/** @brief 配置物を今フレーム描くか（回収済み・破壊済み・点滅で消えている間・落下中の床などは描かない） */
bool StageEditor::IsEntryDrawable(const ObjectEntry& entry) const {
    if (!entry.runtimeActive || !entry.visibleOverride || entry.pickupCollected || entry.breakableDestroyed) {
        return false;
    }
    const GimmickMotion* motion = ObjectKind::Of(entry.desc.kind).MotionOf(entry.desc);
    return motion == nullptr || motion->Evaluate(entry.desc, entry.runtimeTimer).visible;
}

/** @brief ナイト型・汎用のどちらであっても敵の本体を返す（敵でなければnullptr） */
IEnemyEntity* StageEditor::ObjectEntry::EnemyBody() const {
    if (knight) {
        return knight.get();
    }
    return enemy.get();
}

/** @brief 今フレーム描く配置物すべてにvisitを呼ぶ */
void StageEditor::VisitDrawableEntries(const std::function<void(ObjectEntry&)>& visit) {
    for (auto& entry : objects_) {
        if (IsEntryDrawable(entry)) {
            visit(entry);
        }
    }
}

/** @brief 背景を除く表示モデルを指定した描画パスへ渡す */
void StageEditor::DrawForegroundModels(void (Object3d::*draw)()) {
    VisitDrawableEntries([draw](ObjectEntry& entry) {
        if (entry.desc.kind == objectKindName::kBackground) {
            return;
        }
        for (auto& object : entry.instances) {
            (object.get()->*draw)();
        }
    });
}

/** @brief 配置物の見た目モデルをシャドウマップへ描く */
void StageEditor::DrawObjectShadows() {
    DrawForegroundModels(&Object3d::DrawShadow);
}

/** @brief 背景を除く配置モデルの法線をキャプチャする */
void StageEditor::DrawObjectNormals() {
    DrawForegroundModels(&Object3d::DrawForNormalCapture);
}

/** @brief 生成済みオブジェクトを3D描画パスへ描画する */
void StageEditor::DrawObjects() {
    // BaseScene::Render()がシーンのDraw()の直後に自動で呼ぶため自己完結させる
    // 呼び出し側が既にモデル用PSO/ルートシグネチャを設定済みである前提を置かず、ここで自分で設定する
    // （その代わり配置物は毎フレーム最後に上乗せ描画される＝ポストエフェクトの対象外になる）
    // Scene::Draw()内でHUDより前に自分で呼んだ場合は、その旨をフラグで記録する
    // （BaseScene::Render()側の自動呼び出しを止め、配置ブロックがHUDテキストの上に重なるのを防ぐ）
    objectsDrawnThisFrame_ = true;

    if (!modelCommon_ || objects_.empty()) {
        return;
    }
    modelCommon_->CommonDrawSettings();
    // ルートシグネチャを設定し直すと全ルート引数が未設定へ戻るため、
    // 平行光源、ポイントライト、シャドウマップを配置物の描画前に再設定する
    Object3d::RebindCommonLighting(modelCommon_->GetDxCommon()->GetCommandList());

    // 見た目のモデルを先にまとめて描き、敵の本体はその後にメインのスレッドで描く
    staticDrawList_.Clear();
    VisitDrawableEntries([this](ObjectEntry& entry) {
        for (auto& obj : entry.instances) {
            staticDrawList_.Add(obj.get());
        }
    });
    // 同じモデルをまとめ、半透明な物は奥から描く順に並べる（カメラが無い時は原点から見た順）
    const Vector3 cameraPosition = camera_ ? camera_->GetTranslate() : Vector3 { 0.0f, 0.0f, 0.0f };
    staticDrawList_.Sort(cameraPosition);
    DrawStaticObjects();
    VisitDrawableEntries([](ObjectEntry& entry) {
        if (entry.knight) {
            entry.knight->Draw();
        }
        if (entry.enemy) {
            entry.enemy->Draw();
        }
    });
}

/** @brief 配置物の見た目を描く、数が多ければ何本かに分けて、別々のスレッドでバンドルへ記録する */
void StageEditor::DrawStaticObjects() {
    // 1本のバンドルに入れる最少の数（少ないと分ける手間の方が大きい）
    constexpr size_t kMinObjectsPerBundle = 32;
    constexpr int kMinBundles = 2;
    const size_t count = staticDrawList_.Size();
    const int bundles = static_cast<int>((std::min)(static_cast<size_t>(ParallelBundleRecorder::GetParallelism()), count / kMinObjectsPerBundle));
    if (!ParallelBundleRecorder::IsEnabled() || bundles < kMinBundles) {
        staticDrawList_.DrawAll();
        return;
    }
    DirectXCommon* dxCommon = modelCommon_->GetDxCommon();
    dxCommon->GetBundleRecorder().RecordAndExecute(dxCommon->GetMainCommandList(), bundles, [this, dxCommon, count, bundles](int index) {
        // バンドルは呼び出したリストのヒープ・ルートシグネチャ・PSO・ライトの設定を受け継がないので、自分で設定する
        // （描画先・ビューポート・シザーは呼び出したリストのものを使う）
        engine::Services().srvManager->PreDraw();
        modelCommon_->CommonDrawSettings();
        Object3d::RebindCommonLighting(dxCommon->GetCommandList());
        const size_t begin = count * static_cast<size_t>(index) / static_cast<size_t>(bundles);
        const size_t end = count * static_cast<size_t>(index + 1) / static_cast<size_t>(bundles);
        staticDrawList_.DrawRange(begin, end);
    });
    // バンドルで変わった設定を、続けて描く敵のためにメインのリストへ戻す
    modelCommon_->CommonDrawSettings();
    Object3d::RebindCommonLighting(dxCommon->GetCommandList());
}

/** @brief kind=="ui_text"の配置物をFontRendererへ描画コマンドとして積む */
void StageEditor::DrawUIText(FontRenderer& font) const {
    // エディタ編集中だけ、テキスト表示チェックボックスoffで配置物の邪魔にならないよう隠す（実プレイ中は常に表示）
    if (visible_ && !showUIText_) {
        return;
    }
    float camX = 0.0f;
    float camY = 0.0f;
    if (camera_) {
        const Vector3& camPos = camera_->GetTranslate();
        camX = camPos.x;
        camY = camPos.y;
    }
    auto isDrawableText = [](const ObjectEntry& entry) {
        return entry.desc.kind == objectKindName::kUIText && entry.runtimeActive && entry.visibleOverride && !entry.desc.text.empty();
    };
    // 画面固定の文章が同じ位置に複数有効なときは、後に置いたもの（進行の先の案内）だけを出す
    // 区画ごとの案内を同じ場所に並べても、前の区画の文章と重なって読めなくならないようにする
    constexpr float kSameAnchorEpsilon = 0.5f;
    auto isReplacedByLaterText = [&](size_t index) {
        const ObjectDesc& desc = objects_[index].desc;
        if (desc.textSpace == TextSpace::kWorld) {
            return false;
        }
        for (size_t later = index + 1; later < objects_.size(); ++later) {
            const ObjectEntry& other = objects_[later];
            if (!isDrawableText(other) || other.desc.textSpace == TextSpace::kWorld) {
                continue;
            }
            if (std::abs(other.desc.position.x - desc.position.x) < kSameAnchorEpsilon
                && std::abs(other.desc.position.y - desc.position.y) < kSameAnchorEpsilon) {
                return true;
            }
        }
        return false;
    };
    for (size_t index = 0; index < objects_.size(); ++index) {
        const ObjectEntry& entry = objects_[index];
        const ObjectDesc& desc = entry.desc;
        if (!isDrawableText(entry) || isReplacedByLaterText(index)) {
            continue;
        }
        const Vector3 pos = WorldPositionOf(desc);
        float screenX = pos.x;
        float screenY = pos.y;
        if (desc.textSpace == TextSpace::kWorld) {
            sceneShared::WorldToScreen(pos.x, pos.y, camX, camY, screenX, screenY);
        }
        // {Steal}などの操作名は、最後に使った機器（キーボード/パッド）のボタン名へ置き換える
        const std::wstring rawText = StringUtility::ConvertString(desc.text);
        const Input* input = Input::GetCurrent();
        const std::wstring text = input ? input->ExpandPrompts(rawText) : rawText;
        // 明るい空やブロックの上でも読めるよう、ほかの案内と同じ板を文章の後ろに敷く（文字の色はレベルに置いた色のまま）
        const UiTheme& theme = Theme();
        constexpr float kTwoSides = 2.0f; // 板の両側に余白を足す倍数
        const Vector2 textSize = FontRenderer::MeasureStringW(text, desc.textScale);
        uiDraw::Plate(font, screenX - theme.padding, screenY - theme.padding, textSize.x + theme.padding * kTwoSides,
            textSize.y + theme.padding * kTwoSides, desc.textColor.w);
        if (desc.textShadow) {
            // 影の色と量はほかの文字と同じ（不透明度は本文に合わせる）
            font.DrawStringW(text, screenX + theme.shadowOffset, screenY + theme.shadowOffset,
                desc.textScale, uiDraw::Faded(theme.shadow, desc.textColor.w), desc.textBold);
        }
        font.DrawStringW(text, screenX, screenY,
            desc.textScale, desc.textColor, desc.textBold);
    }
}

/** @brief 配置済みのナイト敵一覧を返す */
std::vector<KnightEnemy*> StageEditor::GetKnights() {
    std::vector<KnightEnemy*> result;
    for (auto& entry : objects_) {
        if (entry.knight && entry.runtimeActive) {
            result.push_back(entry.knight.get());
        }
    }
    return result;
}

/** @brief 武器種別が設定されたkind=="enemy_basic"の配置物一覧を返す（毎フレーム呼ぶ想定） */
std::vector<CombatEnemyRef> StageEditor::GetCombatEnemies() const {
    std::vector<CombatEnemyRef> result;
    for (const auto& entry : objects_) {
        // 直置きの敵に加えて、spawn_pointから生成された敵も戦闘対象にする（出現制御をレベル側で組めるように）
        const bool combatKind = ObjectKind::Of(entry.desc.kind).SpawnsCombatEnemy();
        // 武器持ちの敵に加え、武器を持たないモンスターも戦闘対象にする（武器なしの騎士だけは従来どおり対象外）
        const bool hasWeapon = !entry.desc.weaponType.empty();
        if (!entry.enemy || !entry.runtimeActive || !combatKind || (!hasWeapon && !entry.enemy->IsMonster())) {
            continue;
        }
        CombatEnemyRef ref;
        ref.name = entry.desc.name;
        ref.weaponType = entry.enemyWeapon;
        ref.hasWeapon = hasWeapon;
        ref.isStageBoss = entry.desc.isStageBoss;
        ref.enemy = entry.enemy.get();
        ref.instanceId = entry.enemyInstanceId;
        result.push_back(ref);
    }
    return result;
}

/** @brief 敵グループの全滅を待つ条件ごとに、成立したかと見ている敵の様子を返す */
std::vector<EnemyGroupWatch> StageEditor::CollectEnemyGroupWatches() const {
    std::vector<EnemyGroupWatch> result;
    for (const auto& condition : objects_) {
        const ObjectDesc& desc = condition.desc;
        if (!desc.enabled || desc.enemyGroup.empty() || !ObjectKind::Of(desc.kind).WatchesEnemyGroup(desc)) {
            continue;
        }
        EnemyGroupWatch watch;
        watch.conditionName = desc.name;
        watch.group = desc.enemyGroup;
        watch.met = GameFlags::GetInstance()->GetFlag(std::string(kConditionFlagPrefix) + desc.name);
        // 同じグループの敵を、倒されたかと見えているかと一緒に集める（判定はObjectKind::IsEnemyGroupDefeatedと同じ見方）
        for (const auto& entry : objects_) {
            if (entry.desc.enemyGroup != desc.enemyGroup || &entry == &condition) {
                continue;
            }
            if (entry.knight) {
                watch.enemies.push_back({ entry.desc.name, entry.knight->GetPosition(), entry.knight->GetHp(), !entry.knight->IsAlive(), true, entry.runtimeActive });
            } else if (entry.enemy) {
                watch.enemies.push_back({ entry.desc.name, entry.enemy->GetPosition(), entry.enemy->GetHp(),
                    entry.enemy->IsDefeated(), entry.enemy->IsVisible(), entry.runtimeActive, entry.desc.isStageBoss });
            } else if (ObjectKind::Of(entry.desc.kind).SpawnsLater()) {
                watch.waitingSpawn = true;
            }
        }
        result.push_back(std::move(watch));
    }
    return result;
}


/** @brief 空の名前・重複した名前に一意な自動名を振る（Open直後に呼ぶ） */
void StageEditor::EnsureUniqueNames() {
    std::set<std::string> used;
    for (auto& entry : objects_) {
        std::string& name = entry.desc.name;
        if (name.empty() || used.count(name)) {
            std::string candidate;
            do {
                candidate = "obj_" + std::to_string(nextSerial_++);
            } while (used.count(candidate));
            name = candidate;
        }
        used.insert(name);
    }
}

/** @brief ワールド位置worldをdescの親から見た位置へ直す（ドラッグや親の付け替えで使う） */
Vector3 StageEditor::LocalPositionOf(const ObjectDesc& desc, const Vector3& world) const {
    return ResolveLocalPosition(desc, world, [this](const std::string& name) {
        return FindDescByName(name);
    });
}

/** @brief 親チェーンを解決したワールド位置を返す（親のZ回転も反映して循環は深さ上限で打ち切る） */
Vector3 StageEditor::WorldPositionOf(const ObjectDesc& desc) const {
    return ResolveWorldPosition(desc, [this](const std::string& name) {
        return FindDescByName(name);
    });
}

/** @brief candidateNameがselfNameの子孫かどうか（親に設定すると循環になる相手の判定） */
bool StageEditor::IsDescendantOf(const std::string& candidateName, const std::string& selfName) const {
    // candidateから親を辿ってselfに行き着くなら子孫（親に設定すると循環する）
    const ObjectDesc* cur = FindDescByName(candidateName);
    for (int guard = 0; guard < kMaxParentDepth && cur; ++guard) {
        if (cur->parent.empty()) {
            return false;
        }
        if (cur->parent == selfName) {
            return true;
        }
        cur = FindDescByName(cur->parent);
    }
    return false;
}

/** @brief 配置物ごとに、配置の情報とワールドの位置を渡してfnを呼ぶ（画面に固定する文章などは除く） */
void StageEditor::ForEachWorldObject(const std::function<void(const ObjectDesc&, const Vector3&)>& fn) const {
    for (const ObjectEntry& entry : objects_) {
        if (ObjectKind::Of(entry.desc.kind).IsScreenSpace(entry.desc)) {
            continue;
        }
        fn(entry.desc, WorldPositionOf(entry.desc));
    }
}

} // namespace engine::game
