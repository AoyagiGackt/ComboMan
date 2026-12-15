/**
 * @file GamePlaySceneMonsters.cpp
 * @brief 道中のモンスターの個性の動き（ドラゴンは火を吐く・スケルトンは骨を投げる・スライムは跳ねる・コウモリは急降下）
 */
#include "GamePlayScene.h"
#include "EnemyEffectLibrary.h"
#include "GameConstants.h"
#include "HitEffectLibrary.h"
#include "MonsterTraitTuning.h"
#include "StageEditor.h"
#include <algorithm>
#include <cmath>

namespace engine::game {
namespace {
constexpr float kFirstActionDelay = 1.0f; // 近づいてから最初の動きまでの最短の秒数（入った瞬間に一斉に動かないように）
constexpr float kWarningPulseSeconds = 0.15f; // 身構えている間に輪を出す間隔
constexpr float kSwoopTargetHeight = 0.4f; // 急降下でプレイヤーの足元からこの高さを狙う
constexpr float kHalf = 0.5f; // 扇の真ん中を求める

constexpr float kZero = 0.0f; // 線分がその軸に動かない時と経過秒数の初期値
constexpr float kSegmentStart = 0.0f; // 線分の始点の割合
constexpr float kSegmentEnd = 1.0f; // 線分の終点の割合
constexpr float kTerrainInset = 0.05f; // 地形の箱をこれだけ内側に縮めて調べる（天井や床に触れているだけの線を通れない扱いにしない）

/** @brief 軸ごとの通過区間を重ねて線分の途中にある箱だけを数える */
bool SegmentHitsBoxXY(const Vector3& from, const Vector3& to, const AABB& box) {
    float enter = kSegmentStart;
    float leave = kSegmentEnd;
    const auto clip = [&](float start, float end, float boxMin, float boxMax) {
        // 縮めると無くなる薄い扉は、消さずに真ん中の線として残す
        const float middle = (boxMin + boxMax) * kHalf;
        const float minimum = (std::min)(boxMin + kTerrainInset, middle);
        const float maximum = (std::max)(boxMax - kTerrainInset, middle);
        const float delta = end - start;
        if (delta == kZero) {
            return start >= minimum && start <= maximum;
        }
        const float a = (minimum - start) / delta;
        const float b = (maximum - start) / delta;
        enter = (std::max)(enter, (std::min)(a, b));
        leave = (std::min)(leave, (std::max)(a, b));
        return enter <= leave;
    };
    return clip(from.x, to.x, box.min.x, box.max.x) && clip(from.y, to.y, box.min.y, box.max.y);
}

/** @brief 急降下の経路に閉じた扉や壁があれば通行を止める */
bool SwoopHitsTerrain(const Vector3& from, const Vector3& to, const std::vector<AABB>& terrain) {
    return std::any_of(terrain.begin(), terrain.end(), [&](const AABB& box) {
        return SegmentHitsBoxXY(from, to, box);
    });
}
} // namespace

/** @brief 道中のモンスターの個性の動きを1フレーム進める（毎フレーム呼ぶ） */
void GamePlayScene::UpdateMonsterTraits(float dt) {
    for (auto& entry : weaponEnemies_) {
        EnemyEntity* enemy = entry.enemy;
        // 倒れたら途中の動きをやめる（急降下の途中なら台本モードを外す）
        if (enemy == nullptr || enemy->IsDefeated()) {
            if (enemy != nullptr && entry.trait.phase != MonsterTraitState::Phase::kIdle) {
                enemy->SetScripted(false);
            }
            entry.trait = {};
            continue;
        }
        const MonsterTraitData& data = MonsterTraitTuning::Get(enemy->GetMonsterKind());
        // 跳ねた後や打ち上げられた後に着地した瞬間の粒と輪
        if (enemy->JustLanded()) {
            const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
            fx.SparksIfNamed(data.landSparks, enemy->GetPosition());
            fx.RingIfNamed(data.landRing, enemy->GetPosition());
        }
        if (entry.carryingBomb || data.trait == MonsterTrait::kNone) {
            continue;
        }
        UpdateMonsterTrait(entry, data, dt);
    }
}

/** @brief モンスター1体の個性の動きを進める（待つ → 身構える → 動く） */
void GamePlayScene::UpdateMonsterTrait(WeaponEnemyEntry& entry, const MonsterTraitData& data, float dt) {
    EnemyEntity& enemy = *entry.enemy;
    MonsterTraitState& state = entry.trait;
    const Vector3& ppos = player_->GetPosition();
    const Vector3 epos = enemy.GetPosition();
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    // 吹き飛んでいる・止まっている間は動きを始めない（身構えている途中なら潰れる）
    const bool reeling = enemy.IsInHitstun() || enemy.IsLaunched() || !enemy.IsVisible();
    switch (state.phase) {
    case MonsterTraitState::Phase::kIdle: {
        const bool inRange = DistanceSquaredXY(ppos, epos) <= data.range * data.range;
        if (!inRange) {
            state.timer = (std::max)(state.timer, kFirstActionDelay);
            return;
        }
        state.timer -= dt;
        if (state.timer > 0.0f || reeling || enemy.IsScripted()) {
            return;
        }
        // 跳ねるは身構えずにすぐ跳ぶ
        if (data.trait == MonsterTrait::kHop) {
            // 被弾の吹き飛びとは別の跳び方にする（吹き飛びの扱いだと、壁際で倒れたり地形を見ずに着地したりする）
            enemy.Hop(sceneShared::SignOf(ppos.x - epos.x), data.hopX, data.hopY);
            fx.SparksIfNamed(data.actSparks, epos);
            EnemyEffectLibrary::EmitAttack({ pm_, &rng_ }, EnemyEffectLibrary::KindOf(enemy), epos, sceneShared::SignOf(ppos.x - epos.x));
            state.timer = data.interval;
            return;
        }
        state.phase = MonsterTraitState::Phase::kTelegraph;
        state.timer = data.telegraphSeconds;
        state.pulse = 0.0f;
        enemy.FaceTowardX(ppos.x);
        return;
    }
    case MonsterTraitState::Phase::kTelegraph:
        // 攻撃を当てて止めれば身構えを潰せる
        if (reeling) {
            state.phase = MonsterTraitState::Phase::kIdle;
            state.timer = data.interval;
            return;
        }
        state.pulse -= dt;
        if (state.pulse <= 0.0f) {
            state.pulse = kWarningPulseSeconds;
            fx.Ring(data.warningRing, epos);
        }
        state.timer -= dt;
        if (state.timer <= 0.0f) {
            PerformMonsterTrait(entry, data);
        }
        return;
    case MonsterTraitState::Phase::kSwoopDown:
    case MonsterTraitState::Phase::kSwoopUp:
        UpdateMonsterSwoop(entry, data, dt);
        return;
    }
}

/** @brief 身構え終わったモンスターの動きを出す（火を吐く・骨を投げる・急降下を始める） */
void GamePlayScene::PerformMonsterTrait(WeaponEnemyEntry& entry, const MonsterTraitData& data) {
    EnemyEntity& enemy = *entry.enemy;
    MonsterTraitState& state = entry.trait;
    const Vector3& ppos = player_->GetPosition();
    const Vector3 epos = enemy.GetPosition();
    const Vector3 mouth = { epos.x, epos.y + data.launchHeight, epos.z };
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    if (data.trait == MonsterTrait::kSwoop) {
        state.to = { ppos.x, ppos.y + kSwoopTargetHeight, epos.z };
        if (SwoopHitsTerrain(epos, state.to, GetStageEditor().GetTerrainColliders())) {
            state.phase = MonsterTraitState::Phase::kIdle;
            state.timer = data.interval;
            return;
        }
    }
    fx.Sparks(data.actSparks, mouth);
    // 種類ごとのGPUパーティクル（火を吐く・骨を投げる・急降下を始める瞬間）
    EnemyEffectLibrary::EmitAttack({ pm_, &rng_ }, EnemyEffectLibrary::KindOf(enemy), mouth, sceneShared::SignOf(ppos.x - epos.x));
    state.phase = MonsterTraitState::Phase::kIdle;
    state.timer = data.interval;
    // 火を吐く（まっすぐ扇状）と骨を投げる（山なり）は、共通の弾を出す処理で出す
    if (data.trait == MonsterTrait::kFireBreath || data.trait == MonsterTrait::kBoneThrow) {
        EnemyVolleyShot shot;
        shot.count = data.count;
        shot.spreadDegrees = data.spreadDegrees;
        shot.speed = data.speed;
        shot.riseSpeed = data.riseSpeed;
        shot.gravity = data.trait == MonsterTrait::kBoneThrow ? data.gravity : 0.0f;
        shot.lifetime = data.lifetime;
        shot.damage = data.damage;
        SpawnEnemyVolley(mouth, ppos, shot);
        return;
    }
    if (data.trait == MonsterTrait::kSwoop) {
        // 今の所からプレイヤーの所まで降り、元の所へ戻る（その間は台本モードで動かす）
        state.from = epos;
        state.elapsed = 0.0f;
        state.struck = false;
        state.phase = MonsterTraitState::Phase::kSwoopDown;
        enemy.SetScripted(true);
        enemy.SetScriptedFacing(state.to.x - state.from.x);
    }
}

/** @brief originからtargetへ向けて弾をまとめて出す（gravityが0なら扇状に狙い、そうでなければ山なりに投げる） */
void GamePlayScene::SpawnEnemyVolley(const Vector3& origin, const Vector3& target, const EnemyVolleyShot& shot) {
    const int count = (std::max)(shot.count, 1);
    const float middle = static_cast<float>(count - 1) * kHalf;
    const float aim = std::atan2(target.y - origin.y, target.x - origin.x);
    const float dirX = sceneShared::SignOf(target.x - origin.x);
    for (int i = 0; i < count; ++i) {
        const float offset = (static_cast<float>(i) - middle) * shot.spreadDegrees * gameConstants::kDegToRad;
        EnemyBullet bullet;
        bullet.pos = origin;
        if (shot.gravity > 0.0f) {
            // 山なり: 横の速さは同じで、上向きの速さを数ごとに少しずつ変える
            bullet.vel = { dirX * shot.speed, shot.riseSpeed + offset * shot.speed, 0.0f };
        } else {
            // まっすぐ: 狙う向きから扇状に広げる
            bullet.vel = { std::cos(aim + offset) * shot.speed, std::sin(aim + offset) * shot.speed, 0.0f };
        }
        bullet.timer = shot.lifetime;
        bullet.damage = shot.damage;
        bullet.gravity = shot.gravity;
        enemyBullets_.push_back(bullet);
    }
}

/** @brief 急降下と戻りを進め、降りる途中で体が当たったらダメージ（1回だけ） */
void GamePlayScene::UpdateMonsterSwoop(WeaponEnemyEntry& entry, const MonsterTraitData& data, float dt) {
    EnemyEntity& enemy = *entry.enemy;
    MonsterTraitState& state = entry.trait;
    // 殴られたら急降下をやめ、その場から殴られた動きに任せる（台本のまま元の場所へ戻ると、殴っている最中に飛んでいく）
    if (enemy.IsInHitstun()) {
        enemy.SetScripted(false);
        state.phase = MonsterTraitState::Phase::kIdle;
        state.timer = data.interval;
        return;
    }
    state.elapsed += dt;
    const bool down = state.phase == MonsterTraitState::Phase::kSwoopDown;
    const float seconds = down ? data.swoopSeconds : data.returnSeconds;
    const float t = seconds > 0.0f ? std::clamp(state.elapsed / seconds, 0.0f, 1.0f) : 1.0f;
    // 降りる時は加速し戻る時は減速する
    const Vector3 position = down ? Lerp(state.from, state.to, t * t) : Lerp(state.to, state.from, 1.0f - (1.0f - t) * (1.0f - t));
    if (down && SwoopHitsTerrain(enemy.GetPosition(), position, GetStageEditor().GetTerrainColliders())) {
        state.to = enemy.GetPosition();
        state.elapsed = kZero;
        state.phase = MonsterTraitState::Phase::kSwoopUp;
        return;
    }
    enemy.SetPosition(position);
    if (down && !state.struck && StrikePlayerFromBoss(EnemyHitBoxAt(position), position, data.damage)) {
        state.struck = true;
    }
    if (t < 1.0f) {
        return;
    }
    if (down) {
        state.phase = MonsterTraitState::Phase::kSwoopUp;
        state.elapsed = 0.0f;
        return;
    }
    // 戻り終えたらふだんの動きへ戻す
    enemy.SetScripted(false);
    state.phase = MonsterTraitState::Phase::kIdle;
    state.timer = data.interval;
}

} // namespace engine::game
