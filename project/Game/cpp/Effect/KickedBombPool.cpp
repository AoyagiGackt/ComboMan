/**
 * @file KickedBombPool.cpp
 * @brief 攻撃で吹き飛ばした爆弾を飛ばしてぶつかった所で爆発させる
 */
#include "KickedBombPool.h"
#include "EngineContext.h"
#include "GameConstants.h"
#include "PoolOverflowCounter.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "Logger.h"
#include "ModelCommon.h"
#include "ModelManager.h"
#include "Object3d.h"
#include <algorithm>
#include <cmath>

namespace engine::game {
namespace {
constexpr const char* kConfigPath = "Resources/Config/bomb_kick.json";

/** @brief bomb_kick.jsonの項目と調整値の対応 */
constexpr JsonField<BombKickTuning> kBombKickFields[] = {
    { "fuse", "enabled", &BombKickTuning::fuseEnabled },
    { "fuse", "rollOnHit", &BombKickTuning::fuseRollOnHit },
    { "fuse", "rollSpeedX", &BombKickTuning::fuseRollSpeedX },
    { "fuse", "rollFriction", &BombKickTuning::fuseRollFriction },
    { "fuse", "seconds", &BombKickTuning::fuseSeconds },
    { "fuse", "blinkStartInterval", &BombKickTuning::fuseBlinkStartInterval },
    { "fuse", "blinkEndInterval", &BombKickTuning::fuseBlinkEndInterval },
    { "fuse", "color", &BombKickTuning::fuseColor },
    { "fuse", "lightSparks", &BombKickTuning::fuseLightSparks },
    { nullptr, "enabled", &BombKickTuning::enabled },
    { "visual", "model", &BombKickTuning::model },
    { "visual", "texture", &BombKickTuning::texture },
    { "visual", "spinSpeed", &BombKickTuning::spinSpeed },
    { "visual", "modelRadius", &BombKickTuning::modelRadius },
    { "flight", "speedX", &BombKickTuning::speedX },
    { "flight", "launchSpeedY", &BombKickTuning::launchSpeedY },
    { "flight", "gravity", &BombKickTuning::gravity },
    { "flight", "maxSeconds", &BombKickTuning::maxSeconds },
    { "hit", "radius", &BombKickTuning::hitRadius },
    { "hit", "launchGraceSeconds", &BombKickTuning::launchGraceSeconds },
    { "effects", "launchImpact", &BombKickTuning::launchImpact },
    { "effects", "trailSparks", &BombKickTuning::trailSparks },
    { "effects", "trailInterval", &BombKickTuning::trailInterval },
    { "wall", "model", &BombKickTuning::wallModel },
    { "wall", "speedX", &BombKickTuning::wallSpeedX },
    { "wall", "launchSpeedY", &BombKickTuning::wallLaunchSpeedY },
    { "wall", "spinSpeed", &BombKickTuning::wallSpinSpeed },
    { "wall", "maxSeconds", &BombKickTuning::wallMaxSeconds },
    { "wall", "enemyDamage", &BombKickTuning::wallEnemyDamage },
    { "wall", "hitRadius", &BombKickTuning::wallHitRadius },
    { "wall", "graceSeconds", &BombKickTuning::wallGraceSeconds },
    { "roll", "speedX", &BombKickTuning::rollSpeedX },
    { "roll", "maxSeconds", &BombKickTuning::rollMaxSeconds },
    { "roll", "bounceOnWall", &BombKickTuning::rollBounceOnWall },
    { "carry", "enabled", &BombKickTuning::carryEnabled },
    { "carry", "holdSeconds", &BombKickTuning::carryHoldSeconds },
    { "carry", "height", &BombKickTuning::carryHeight },
    { "carry", "throwSpeedX", &BombKickTuning::throwSpeedX },
    { "carry", "throwMinSeconds", &BombKickTuning::throwMinSeconds },
    { "carry", "throwMaxSeconds", &BombKickTuning::throwMaxSeconds },
    { "carry", "maxFlightSeconds", &BombKickTuning::throwMaxFlightSeconds },
    { "carry", "warningRing", &BombKickTuning::carryWarningRing },
    { "carry", "throwImpact", &BombKickTuning::throwImpact },
};

constexpr float kFullFuseFraction = 1.0f; // 点火直後の点滅間隔に対応する残り時間の割合
constexpr float kSpentFuseFraction = 0.0f; // 爆発直前の点滅間隔に対応する残り時間の割合
constexpr Vector4 kWhite = { 1.0f, 1.0f, 1.0f, 1.0f }; // 点滅や枠の再利用でモデル本来の色を出すための白
constexpr float kHalf = 0.5f; // 拡縮1の箱の半分の大きさ
constexpr float kStageHalfDepth = 0.5f; // 2.5Dステージの奥行き半分
constexpr float kRollSideLift = 0.1f; // 横の当たりに数える段差の最低の高さ
constexpr float kLieDownAngle = gameConstants::kPi * kHalf; // 転がる樽を横に寝かせるX軸の回転（ラジアン）
constexpr float kMinRollRadius = 0.01f; // 拡縮や調整値が0でも転がる回転の速さを割れるようにする下限
constexpr float kZero = 0.0f; // 持っている爆弾の速さと回転の初期値
constexpr float kMinThrowTime = 0.001f; // 調整値が0でも投げる秒数で割れるようにする下限
constexpr float kMinThrowSpeed = 0.001f; // 調整値が0でも投げる横の速さで割れるようにする下限

/** @brief 奥行きを無視して球と箱の最短距離で接触を判定する */
bool TouchesBox(const Vector3& position, float radius, const engine::AABB& box) {
    const float nearestX = std::clamp(position.x, box.min.x, box.max.x);
    const float nearestY = std::clamp(position.y, box.min.y, box.max.y);
    const float dx = position.x - nearestX;
    const float dy = position.y - nearestY;
    return dx * dx + dy * dy <= radius * radius;
}

/** @brief bomb_kick.jsonから調整値を読み込む */
BombKickTuning LoadTuning() {
    BombKickTuning tuning;
    const nlohmann::json root = JsonHelper::Load(kConfigPath);
    if (!root.is_object()) {
        Logger::LogWarning(std::string("BombKick: ") + kConfigPath + " が読めません。既定値で動きます");
        return tuning;
    }
    ReadJsonFields(root, kBombKickFields, tuning);
    return tuning;
}
} // namespace

/** @brief 調整値の実体（初回に読み込む） */
BombKickTuning& BombKickTuningStore::Mutable() {
    static BombKickTuning sTuning = LoadTuning();
    return sTuning;
}

/** @brief 読み込み済みの調整値を返す */
const BombKickTuning& BombKickTuningStore::Get() {
    return Mutable();
}

/** @brief bomb_kick.jsonを読み直す */
void BombKickTuningStore::Reload() {
    Mutable() = LoadTuning();
}

/** @brief 空の入れ物を作る（見た目の実体はInitializeで作る） */
KickedBombPool::KickedBombPool() = default;

/** @brief 見た目の実体を片付ける（Object3dの定義が見えるここで破棄する） */
KickedBombPool::~KickedBombPool() = default;

/** @brief 見た目の実体を全部作る（シーンの初期化で一度だけ呼ぶ） */
void KickedBombPool::Initialize(engine::graphics::ModelCommon* modelCommon) {
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    auto* modelManager = engine::Services().models;
    bombModel_ = modelManager->GetOrLoad(modelCommon, tuning.model, tuning.texture);
    wallModel_ = modelManager->GetOrLoad(modelCommon, tuning.wallModel, tuning.texture);
    // 使い回す数だけ先に作り、ゲーム中は位置と向きとモデルの差し替えだけにする
    for (auto& object : objects_) {
        object = std::make_unique<engine::graphics::Object3d>();
        object->Initialize(modelCommon);
        object->SetModel(bombModel_);
    }
    Clear();
}

/** @brief 爆弾を吹き飛ばす（空きが無ければfalse） */
bool KickedBombPool::Launch(const Vector3& position, float dirX, const Vector3& scale, const BombPayload& payload,
    KickedObjectKind kind) {
    return Activate(position, dirX, scale, payload, kind) != nullptr;
}

/** @brief 再利用する枠に元の樽の威力と見た目を引き継ぐ */
KickedBombPool::Bomb* KickedBombPool::Activate(const Vector3& position, float dirX, const Vector3& scale,
    const BombPayload& payload, KickedObjectKind kind) {
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    auto freeSlot = std::find_if(bombs_.begin(), bombs_.end(), [](const Bomb& bomb) {
        return !bomb.active;
    });
    if (freeSlot == bombs_.end()) {
        // 空きがない依頼を数える
        engine::poolOverflowCounter::Count("kicked_bomb_pool");
        return nullptr;
    }
    // 向きだけを残し速さは種類ごとの調整値で決める
    const bool isWall = kind == KickedObjectKind::kWall;
    const bool litBomb = kind == KickedObjectKind::kLitBomb;
    const bool rolling = litBomb || kind == KickedObjectKind::kRolledBomb;
    const float direction = dirX >= 0.0f ? 1.0f : -1.0f;
    // 転がす爆弾は跳ね上げず、床の上を横へ転がす
    const float rollSpeed = litBomb ? tuning.fuseRollSpeedX : tuning.rollSpeedX;
    const float speedX = isWall ? tuning.wallSpeedX : (rolling ? rollSpeed : tuning.speedX);
    const float speedY = isWall ? tuning.wallLaunchSpeedY : (rolling ? 0.0f : tuning.launchSpeedY);
    Bomb& bomb = *freeSlot;
    bomb.active = true;
    bomb.position = position;
    bomb.velocity = { direction * speedX, speedY, 0.0f };
    bomb.scale = scale;
    bomb.spin = 0.0f;
    bomb.spinDir = -direction;
    bomb.age = 0.0f;
    bomb.trailTimer = 0.0f;
    bomb.fuseRemaining = tuning.fuseSeconds;
    bomb.blinkTimer = tuning.fuseBlinkStartInterval;
    bomb.lit = litBomb;
    bomb.payload = payload;
    bomb.kind = kind;
    bomb.holder = nullptr;
    bomb.sweptTargets.clear();
    // 同じ番号の見た目を飛ばす物のモデルへ差し替える
    engine::graphics::Object3d* object = objects_[static_cast<size_t>(freeSlot - bombs_.begin())].get();
    if (object != nullptr) {
        object->SetColor(kWhite);
        object->SetModel(isWall ? wallModel_ : bombModel_);
        // 使い回す見た目は前に飛ばした物（壁など）の大きさのままなので、最初に描かれる前に今の位置と大きさを入れる
        object->SetPosition(position);
        object->SetRotation({ 0.0f, 0.0f, 0.0f });
        object->SetScale(scale);
        object->Update();
    }
    return &bomb;
}

/** @brief 持ち主が同じ使用中の枠に限って操作する */
size_t KickedBombPool::HeldIndex(const void* holder) const {
    for (size_t i{}; i < bombs_.size(); ++i) {
        const Bomb& bomb = bombs_[i];
        if (holder && bomb.active && bomb.kind == KickedObjectKind::kHeldBomb && bomb.holder == holder) {
            return i;
        }
    }
    return bombs_.size();
}

/** @brief 一体につき一つだけ頭上に爆弾を確保する */
bool KickedBombPool::Hold(const void* holder, const Vector3& position, const Vector3& scale, const BombPayload& payload) {
    if (!holder || IsHolding(holder)) {
        return false;
    }
    Bomb* bomb = Activate(position, kZero, scale, payload, KickedObjectKind::kHeldBomb);
    if (!bomb) {
        return false;
    }
    bomb->holder = holder;
    bomb->velocity = {};
    return true;
}

/** @brief 投げるまでは頭上から離れないよう敵に位置を合わせる */
void KickedBombPool::MoveHeld(const void* holder, const Vector3& position) {
    const size_t index = HeldIndex(holder);
    if (index < bombs_.size()) {
        bombs_[index].position = position;
    }
}

/** @brief 高低差に応じた初速で狙った位置へ投げる */
bool KickedBombPool::ThrowHeld(const void* holder, const Vector3& target) {
    const size_t index = HeldIndex(holder);
    if (index == bombs_.size()) {
        return false;
    }
    Bomb& bomb = bombs_[index];
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    const float dx = target.x - bomb.position.x;
    const float minTime = (std::max)(kMinThrowTime, tuning.throwMinSeconds);
    const float t = std::clamp(std::abs(dx) / (std::max)(kMinThrowSpeed, tuning.throwSpeedX),
        minTime, (std::max)(minTime, tuning.throwMaxSeconds));
    bomb.velocity = { dx / t, (target.y - bomb.position.y + kHalf * tuning.gravity * t * t) / t, kZero };
    bomb.spinDir = -std::copysign(bomb.spinDir, dx);
    bomb.kind = KickedObjectKind::kThrownBomb;
    bomb.holder = nullptr;
    bomb.age = kZero;
    bomb.sweptTargets.clear();
    return true;
}

/** @brief 中断された投擲の威力と位置をその場の爆発へ引き継ぐ */
bool KickedBombPool::ReleaseHeld(const void* holder, BombDetonation& out) {
    const size_t index = HeldIndex(holder);
    if (index == bombs_.size()) {
        return false;
    }
    Bomb& bomb = bombs_[index];
    out = { bomb.position, bomb.payload, KickedObjectKind::kBomb };
    bomb.active = false;
    bomb.holder = nullptr;
    return true;
}

/** @brief ステージから持ち主の登録が消えても頭上の爆弾を残さない */
bool KickedBombPool::ReleaseMissingHeld(const std::function<bool(const void*)>& hasCarrier, BombDetonation& out) {
    for (const Bomb& bomb : bombs_) {
        if (bomb.active && bomb.kind == KickedObjectKind::kHeldBomb && !hasCarrier(bomb.holder)) {
            return ReleaseHeld(bomb.holder, out);
        }
    }
    return false;
}

/** @brief 再読み込みで消えた爆弾を持ち続けないよう確認する */
bool KickedBombPool::IsHolding(const void* holder) const {
    return HeldIndex(holder) < bombs_.size();
}

/** @brief 飛んでいる壁の当たり判定の箱 */
engine::AABB KickedBombPool::WallBounds(const Bomb& wall) {
    // 回りながら飛ぶので、横幅も高さの半分まで広げて倒れた向きでも敵に届くようにする
    const float halfY = kHalf * std::abs(wall.scale.y);
    const float halfX = (std::max)(kHalf * std::abs(wall.scale.x), halfY);
    return {
        { wall.position.x - halfX, wall.position.y - halfY, -kStageHalfDepth },
        { wall.position.x + halfX, wall.position.y + halfY, kStageHalfDepth }
    };
}

/** @brief 壁・床の箱のどれかに球がめり込んだか */
bool KickedBombPool::TouchesSolid(const Vector3& position, float radius, const std::vector<engine::AABB>& solids) {
    return std::any_of(solids.begin(), solids.end(), [&](const engine::AABB& box) {
        return TouchesBox(position, radius, box);
    });
}

/** @brief 床の上を転がし横から当たる段差と壁でだけ止める */
bool KickedBombPool::AdvanceRolling(Bomb& bomb, float dt, float radius, const std::vector<engine::AABB>& solids) {
    const Vector3 sideProbe = { bomb.position.x + bomb.velocity.x * dt, bomb.position.y, bomb.position.z };
    const float minSideTop = bomb.position.y - radius + kRollSideLift;
    for (const engine::AABB& box : solids) {
        if (box.max.y >= minSideTop && TouchesBox(sideProbe, radius, box)) {
            return true;
        }
    }
    bomb.position.x = sideProbe.x;
    // 縦: 落ちて床に触れたら、その床の上面へ乗せて止める
    const float previousY = bomb.position.y;
    bomb.position.y += bomb.velocity.y * dt;
    if (bomb.velocity.y > 0.0f || !TouchesSolid(bomb.position, radius, solids)) {
        return false;
    }
    float floorTop = bomb.position.y - radius;
    bool landed = false;
    for (const engine::AABB& box : solids) {
        const bool under = bomb.position.x + radius > box.min.x && bomb.position.x - radius < box.max.x;
        if (under && box.max.y <= previousY && box.max.y >= floorTop) {
            floorTop = box.max.y;
            landed = true;
        }
    }
    if (landed) {
        bomb.position.y = floorTop + radius;
    }
    bomb.velocity.y = 0.0f;
    return false;
}

/** @brief 置いた爆弾と転がる爆弾で爆発の接近を同じ点滅間隔で知らせる */
float KickedBombPool::FuseBlinkInterval(float remaining) {
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    const float fraction = tuning.fuseSeconds > kZero
        ? (std::min)(remaining / tuning.fuseSeconds, kFullFuseFraction) : kSpentFuseFraction;
    return std::lerp(tuning.fuseBlinkEndInterval, tuning.fuseBlinkStartInterval, fraction);
}

/** @brief 火の付いた爆弾の転がりと導火線を進める（時間が来たら爆発として足す） */
void KickedBombPool::UpdateLitBomb(size_t index, float dt, std::vector<BombDetonation>& detonations) {
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    Bomb& bomb = bombs_[index];
    const float speed = (std::max)(kZero, std::abs(bomb.velocity.x) - tuning.fuseRollFriction * dt);
    bomb.velocity.x = std::copysign(speed, bomb.velocity.x);
    bomb.fuseRemaining -= dt;
    if (bomb.fuseRemaining <= kZero) {
        detonations.push_back({ bomb.position, bomb.payload, KickedObjectKind::kBomb });
        bomb.active = false;
        return;
    }
    bomb.blinkTimer -= dt;
    if (bomb.blinkTimer <= kZero) {
        bomb.lit = !bomb.lit;
        bomb.blinkTimer = FuseBlinkInterval(bomb.fuseRemaining);
    }
    if (objects_[index]) {
        objects_[index]->SetColor(bomb.lit ? tuning.fuseColor : kWhite);
    }
    UpdateVisual(index);
}

/** @brief 飛んでいる爆弾を進め、ぶつかった物をこのフレームの爆発として返す */
std::vector<BombDetonation> KickedBombPool::Update(float dt, const std::vector<engine::AABB>& solids,
    const EnemyHitTest& hitsEnemy, const WallSweep& sweepEnemies, const EnemyHitTest& hitsPlayer,
    const std::function<void(const Vector3&)>& trailEmitter) {
    const BombKickTuning& tuning = BombKickTuningStore::Get();
    std::vector<BombDetonation> detonations;
    for (size_t i = 0; i < bombs_.size(); ++i) {
        Bomb& bomb = bombs_[i];
        if (!bomb.active) {
            continue;
        }
        if (bomb.kind == KickedObjectKind::kHeldBomb) {
            UpdateVisual(i);
            continue;
        }
        const bool thrown = bomb.kind == KickedObjectKind::kThrownBomb;
        const bool isWall = bomb.kind == KickedObjectKind::kWall;
        const bool litBomb = bomb.kind == KickedObjectKind::kLitBomb;
        const bool rolling = litBomb || bomb.kind == KickedObjectKind::kRolledBomb;
        // 放物線で進め飛ぶ向きへ転がるように回す（転がす爆弾は床に乗せたまま進める）
        bomb.age += dt;
        bomb.velocity.y -= tuning.gravity * dt;
        bool rolledIntoWall = false;
        if (rolling) {
            rolledIntoWall = AdvanceRolling(bomb, dt, tuning.hitRadius, solids);
            // 壁際の爆弾を敵が押すとすぐ壁に当たって敵の目の前で爆発するので、跳ね返してプレイヤーの方へ転がし直す
            if (rolledIntoWall && (litBomb || tuning.rollBounceOnWall)) {
                bomb.velocity.x = -bomb.velocity.x;
                bomb.spinDir = -bomb.spinDir;
                rolledIntoWall = false;
            }
        } else {
            bomb.position = bomb.position + bomb.velocity * dt;
        }
        if (rolling) {
            // 床の上を転がる時は進んだ距離どおりに回して遅くなれば回転も遅くなって止まる（滑って見えないように）
            bomb.spin -= bomb.velocity.x / RollRadius(bomb) * dt;
        } else {
            const float spinSpeed = isWall ? tuning.wallSpinSpeed : tuning.spinSpeed;
            bomb.spin += bomb.spinDir * spinSpeed * dt;
        }
        // 飛んでいる間は一定の間隔で火の粉を残す
        bomb.trailTimer -= dt;
        if (bomb.trailTimer <= 0.0f) {
            bomb.trailTimer = tuning.trailInterval;
            trailEmitter(bomb.position);
        }
        if (litBomb) {
            UpdateLitBomb(i, dt, detonations);
            continue;
        }
        // 壁は敵では止まらず、重なった敵を巻き込んで一緒に吹き飛ばす
        bool hitEnemy = false;
        if (rolling || thrown) {
            // 転がした敵自身や仲間では止まらず、プレイヤーにぶつかった所で爆発する
            hitEnemy = hitsPlayer(bomb.position, tuning.hitRadius);
        } else if (isWall) {
            const float dirX = bomb.velocity.x >= 0.0f ? 1.0f : -1.0f;
            sweepEnemies(WallBounds(bomb), dirX, bomb.sweptTargets);
        } else {
            hitEnemy = hitsEnemy(bomb.position, tuning.hitRadius);
        }
        // 爆弾は敵か壁・床、壁は壁・床にぶつかるか、飛びすぎたら砕ける（吹き飛んだ直後は足元の床を数えない）
        const float graceSeconds = isWall ? tuning.wallGraceSeconds : tuning.launchGraceSeconds;
        const float solidRadius = isWall ? tuning.wallHitRadius : tuning.hitRadius;
        const bool hitSolid = rolling ? rolledIntoWall : (bomb.age >= graceSeconds && TouchesSolid(bomb.position, solidRadius, solids));
        const float maxSeconds = isWall ? tuning.wallMaxSeconds : (rolling ? tuning.rollMaxSeconds : (thrown ? tuning.throwMaxFlightSeconds : tuning.maxSeconds));
        if (hitEnemy || hitSolid || bomb.age >= maxSeconds) {
            // 転がした爆弾も爆風は置いてあった時と同じにする
            detonations.push_back({ bomb.position, bomb.payload, isWall ? KickedObjectKind::kWall : KickedObjectKind::kBomb });
            bomb.active = false;
            continue;
        }
        UpdateVisual(i);
    }
    return detonations;
}

/** @brief 静止中も飛行中も現在の姿勢で描けるようにする */
void KickedBombPool::UpdateVisual(size_t index) {
    const Bomb& bomb = bombs_[index];
    engine::graphics::Object3d* object = objects_[index].get();
    if (object == nullptr) {
        return;
    }
    const bool rolling = bomb.kind == KickedObjectKind::kRolledBomb || bomb.kind == KickedObjectKind::kLitBomb;
    if (rolling) {
        // 立てた樽を奥行きの軸で回すと角が床にめり込むので、樽を寝かせて胴の丸みで転がす
        // 当たりの中心はhitRadiusの高さにあるので、胴が床に接する高さまで下げて描く
        const float lowered = BombKickTuningStore::Get().hitRadius - RollRadius(bomb);
        object->SetPosition({ bomb.position.x, bomb.position.y - lowered, bomb.position.z });
        object->SetRotation({ kLieDownAngle, kZero, bomb.spin });
    } else {
        object->SetPosition(bomb.position);
        object->SetRotation({ kZero, kZero, bomb.spin });
    }
    object->SetScale(bomb.scale);
    object->Update();
}

/** @brief 寝かせた樽の胴の半径（転がる回転の速さと床に接する高さに使う） */
float KickedBombPool::RollRadius(const Bomb& bomb) {
    return (std::max)(BombKickTuningStore::Get().modelRadius * std::abs(bomb.scale.x), kMinRollRadius);
}

/** @brief 飛んでいる爆弾を描く */
void KickedBombPool::Draw() {
    for (size_t i = 0; i < bombs_.size(); ++i) {
        if (bombs_[i].active && objects_[i]) {
            objects_[i]->Draw();
        }
    }
}

/** @brief 動きを進めずに行列だけ作り直す（とどめの演出などでUpdateを止めている間に、古いカメラの行列のまま画面に張り付かないように） */
void KickedBombPool::RefreshTransforms() {
    for (size_t i = 0; i < bombs_.size(); ++i) {
        if (bombs_[i].active && objects_[i]) {
            objects_[i]->Update();
        }
    }
}

/** @brief 飛んでいる爆弾が1つでもあるか */
bool KickedBombPool::HasActive() const {
    return std::any_of(bombs_.begin(), bombs_.end(), [](const Bomb& bomb) {
        return bomb.active;
    });
}

/** @brief 飛んでいる爆弾を全部消す */
void KickedBombPool::Clear() {
    for (Bomb& bomb : bombs_) {
        bomb.active = false;
        bomb.holder = nullptr;
    }
}

} // namespace engine::game
