/**
 * @file GamePlayBugWatcher.cpp
 * @brief 自動テストプレイの間だけ、遊んでいる様子から不具合を探してSmokeTestRunnerへ知らせる監視を実装するファイル
 * @note 見つけても止めずに記録だけする、一瞬だけの様子（吹き飛んで壁をかすめた等）は数えず、続いた時だけ知らせる
 */
#include "GamePlayBugWatcher.h"
#include "AllyBoss.h"
#include "Camera.h"
#include "CombatDepth.h"
#include "EnemyEntity.h"
#include "EnemyTuning.h"
#include "Player.h"
#include "GameConstants.h"
#include "MeleeCombo.h"
#include "WeaponManager.h"
#include "RunData.h"
#include "SmokeTestRunner.h"
#include "StageEditor.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>

namespace engine::game {
namespace {
constexpr int kNoFrames = 0; // 数え始めの値、止まっていた間のフレームを異常の時間に足さないよう区切るたびに戻す
constexpr size_t kPositionTextCapacity = 64; // 位置を文字にする時の入れ物の大きさ
constexpr int kCheckIntervalFrames = 15; // 調べる間隔（約0.25秒）
constexpr float kPlacementDepthTolerance = 0.05f; // 床に接する置物のわずかな座標誤差を許す
constexpr float kWallColumnTolerance = 0.05f; // 真ん中の横の位置がこれだけ近いブロックは、同じ列に積まれた壁とみなす
constexpr float kWallStackGap = 0.05f; // 上下のすき間がこれ以下なら、積み上がった1本の壁とみなす
constexpr float kTrailFootClearance = 0.05f; // 体の下端をこれだけ上げて調べる（立っている足元のブロックを壁と数えない）
constexpr size_t kPlayerTrailSamples = 12; // 床抜けの報告に添える直前の様子の数（約3秒ぶん）
constexpr float kAllyFarRatio = 1.5f; // 味方のボスがプレイヤーから戻す距離のこれだけ倍より離れたままならおかしい
constexpr float kAllyFallMargin = 15.0f; // 味方のボスがプレイヤーよりこれだけ下にいたままならおかしい
constexpr float kSustainSeconds = 2.0f; // 異常な状態がこれだけ続いたら知らせる
constexpr float kConditionSustainSeconds = 3.0f; // 扉の条件は、倒し切ってから成立するまでの遅れを見込んで少し長く待つ
constexpr float kStallSeconds = 20.0f; // 先へ進む操作をしているのに、これだけ右へ進めなければ知らせる
constexpr float kProgressEpsilon = 0.5f; // これ以上右へ進んだら進んだとみなす
constexpr float kBoundsMarginX = 0.0f; // ステージの地形の端からこれ以上外は、ステージの外とみなす（端の壁の外側へ抜けた敵も見つける）
constexpr float kBoundsMarginAbove = 3.0f; // 地形の一番上からこれ以上上は届かない所とみなす
constexpr float kFallMargin = 10.0f; // 地形の一番下からこれ以上下は、床を抜けて落ちたとみなす
constexpr float kBossNearDistance = 30.0f; // ボスがこの距離にいる間は、ボス戦の最中として進めなくても知らせない
constexpr float kPassThroughWallHeight = 4.0f; // これより高い壁や扉を、前に調べた時から今までに横切っていたら、すり抜けたとみなす（跳び越せない高さ）
constexpr float kPlayerBodyHalfHeight = 0.5f; // プレイヤーの当たり判定の高さの半分
constexpr float kEnemyTeleportDistance = 8.0f; // 前に調べた時（約0.25秒前）からこれ以上横へ動いた生きている敵は、瞬間移動したとみなす（速く動いて当然の時は除く）
constexpr float kHalf = 0.5f;
constexpr float kWeaponHandGap = 0.6f; // 手に持った武器が手の骨からこれ以上離れていたら浮いて見える
constexpr float kBodyVisualGap = 1.0f; // 体のモデルが当たりの位置からこれ以上ずれていたら見た目と当たりが合っていない
constexpr float kWeaponHalfLength = 0.5f; // 置かれた武器の真ん中から先までの長さ（先が天井に刺さっていないかも見る）
constexpr float kLyingWeaponHalfThickness = 0.1f; // 床に寝かせた武器の真ん中から上の面までの厚み
constexpr float kWeaponScaleTolerance = 1.05f; // 止まっている武器の大きさの上限に持たせる余裕（計算の誤差では知らせない）
constexpr float kBombOverlapDepth = 0.2f; // 敵の体が置いた爆弾にこれ以上入り込んでいたら、めり込んでいるとみなす（触れただけは数えない）
constexpr float kEnemyHeadFallback = 1.0f; // 敵の体の高さが分からない時に使う、足元から頭までの高さ
constexpr float kEnemyHeadProbeRatio = 0.8f; // 頭が埋まったかを、体の高さのこの割合の所で調べる（天井に触れただけでは数えない）
constexpr float kVisualSustainSeconds = 1.0f; // 表示の異常がこれだけ続いたら知らせる（一瞬の揺れは数えない）
constexpr float kOffScreenSustainSeconds = 1.5f; // プレイヤーがこれだけ画面の外にいたら知らせる
constexpr float kScreenEdgeNdc = 1.05f; // 画面の端（正規化した座標）、少しはみ出すだけなら数えない
constexpr float kMinClipW = 0.0001f; // これ以下のwではカメラの後ろとみなす
constexpr float kPlayerCenterHeight = 0.5f; // 画面の中かを調べる時に使う、足元から体の真ん中までの高さ
constexpr float kFightableEnemyDistance = 6.0f; // 扉の条件で待っている倒せる敵がこの距離にいる間は、ボットが倒せていないだけとみなして知らせない

/** @brief 位置に数でない値が混ざっていないか */
bool IsFinite(const Vector3& position) {
    return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z);
}

/** @brief 位置を報告用の文字にする */
std::string FormatPosition(const Vector3& position) {
    char text[kPositionTextCapacity];
    std::snprintf(text, sizeof(text), "(%.1f, %.1f)", position.x, position.y);
    return text;
}

/** @brief 地形の箱をまとめて、ステージの広さの箱を作る（地形が無ければfalse） */
bool ComputeStageBounds(const std::vector<AABB>& terrain, AABB& bounds) {
    if (terrain.empty()) {
        return false;
    }
    bounds = { { FLT_MAX, FLT_MAX, -FLT_MAX }, { -FLT_MAX, -FLT_MAX, FLT_MAX } };
    for (const AABB& box : terrain) {
        bounds.min.x = (std::min)(bounds.min.x, box.min.x);
        bounds.min.y = (std::min)(bounds.min.y, box.min.y);
        bounds.max.x = (std::max)(bounds.max.x, box.max.x);
        bounds.max.y = (std::max)(bounds.max.y, box.max.y);
    }
    return true;
}

/** @brief その位置が地形の中に埋まっているか */
bool IsInsideTerrain(const Vector3& position, const std::vector<AABB>& terrain) {
    // 奥行きにも移動できる面では、手前や奥の地形と画面上で重なるだけのことがある
    const bool checkDepth = CombatDepth::IsActive();
    return std::any_of(terrain.begin(), terrain.end(), [&](const AABB& box) {
        return position.x > box.min.x && position.x < box.max.x && position.y > box.min.y && position.y < box.max.y
            && (!checkDepth || (position.z > box.min.z && position.z < box.max.z));
    });
}

/** @brief 届かない所にいるなら、その理由を返す（いなければ空） */
std::string UnreachableReason(const Vector3& position, bool visible, const AABB& bounds, bool hasBounds, const std::vector<AABB>& terrain) {
    if (!IsFinite(position)) {
        return "位置が数でない値";
    }
    if (!visible) {
        return "見えないのに生きている";
    }
    if (hasBounds) {
        if (position.x < bounds.min.x - kBoundsMarginX || position.x > bounds.max.x + kBoundsMarginX) {
            return "ステージの横の外にいる";
        }
        if (position.y > bounds.max.y + kBoundsMarginAbove) {
            return "地形の一番上より上（屋根の上など）にいる";
        }
        if (position.y < bounds.min.y - kFallMargin) {
            return "床を抜けて下に落ちている";
        }
    }
    if (IsInsideTerrain(position, terrain)) {
        return "地形の中に埋まっている";
    }
    return std::string();
}

} // namespace

/** @brief 最初の押し戻しで配置の重なりが消える前に調べる */
void GamePlayBugWatcher::CheckPlacementOnLoad(const StageEditor& editor) const {
    if (!SmokeTestRunner::IsActive()) {
        return;
    }
    const auto terrain = editor.GetTerrainColliders();
    const auto items = editor.GetPlacementItems();
    std::vector<const StageEditor::PlacementItem*> bombs;
    for (const auto& item : items) {
        if (item.bomb) {
            bombs.push_back(&item);
        }
        const AABB& box = item.bounds;
        float deepest {};
        for (const AABB& solid : terrain) {
            if (box.max.x <= solid.min.x || box.min.x >= solid.max.x || box.max.z <= solid.min.z || box.min.z >= solid.max.z) {
                continue;
            }
            const Vector3& center = item.center;
            if (item.pickup && (center.x <= solid.min.x || center.x >= solid.max.x || center.y <= solid.min.y || center.y >= solid.max.y
                || center.z <= solid.min.z || center.z >= solid.max.z)) {
                continue;
            }
            const float depth = (std::min)(box.max.y, solid.max.y) - (std::max)(box.min.y, solid.min.y);
            deepest = (std::max)(deepest, depth);
        }
        if (deepest > kPlacementDepthTolerance) {
            SmokeTestRunner::ReportIssue("置き方", editor.GetLevelPath() + " " + item.name,
                "地形に埋まっている " + FormatPosition(item.center) + " 深さ " + std::to_string(deepest));
        }
    }
    if (bombs.empty()) {
        return;
    }
    const EnemySeparationTuning& tuning = EnemyTuning::GetInstance()->Separation();
    editor.ForEachBombBlockingEnemy([&](const std::string& name, const EnemyEntity& enemy) {
        const Vector3 pos = enemy.GetPosition();
        const float halfWidth = enemy.WallBodyHalfWidth(tuning.bodyHalfWidth);
        const float bottom = pos.y + tuning.wallBandBottom;
        const float top = pos.y + enemy.WallBodyHeight(tuning.wallBandTop);
        for (const auto* bomb : bombs) {
            const AABB& box = bomb->bounds;
            if (pos.x + halfWidth > box.min.x && pos.x - halfWidth < box.max.x && top > box.min.y && bottom < box.max.y) {
                SmokeTestRunner::ReportIssue("置き方", editor.GetLevelPath() + " " + name + " / " + bomb->name,
                    "敵 " + name + " " + FormatPosition(pos) + " が配置時に爆弾 " + bomb->name + " " + FormatPosition(bomb->center) + " に重なっている");
            }
        }
    });
}

/** @brief 自動テストプレイの監視で、プレイヤーの今の様子を直前の記録に足す */
void GamePlayBugWatcher::RecordPlayerTrail(const BugWatchContext& context, const Vector3& position) {
    const Player* player = context.player;
    const EnemyEntity* boss = context.boss;
    std::string sample = FormatPosition(position) + (player->IsOnGround() ? " 接地" : " 空中");
    // 床抜けにつながりそうな動きの最中かを添える
    if (player->IsDodging()) {
        sample += " 回避";
    }
    if (player->IsMeleeAttacking()) {
        const MeleeAttackDef* attack = player->GetActiveMeleeAttack();
        sample += attack != nullptr ? " 攻撃 " + std::string(attack->id) : " 攻撃";
    }
    if (player->IsSkillSequenceActive()) {
        sample += " 固有技";
    }
    if (player->IsWarping()) {
        sample += " ワープ";
    }
    if (player->IsRampaging()) {
        sample += " 乱舞";
    }
    if (context.executionActive) {
        sample += " とどめ";
    }
    if (boss != nullptr && !boss->IsDefeated()) {
        sample += " ボス " + FormatPosition(boss->GetPosition());
    }
    state_.playerTrail.push_back(sample);
    if (state_.playerTrail.size() > kPlayerTrailSamples) {
        state_.playerTrail.erase(state_.playerTrail.begin());
    }
}

/** @brief 自動テストプレイの時だけ、床抜けを直前の様子と一緒に知らせる */
void GamePlayBugWatcher::ReportPlayerFall(const Vector3& position, const Vector3& lastSafeGround) const {
    if (!SmokeTestRunner::IsActive()) {
        return;
    }
    SmokeTestRunner::ReportIssue("プレイヤー", "落下", "床を抜けて地形の一番下より下にいた " + FormatPosition(position)
        + "（最後に立っていた床へ戻した）、最後に床に立っていた所 " + FormatPosition(lastSafeGround)
        + "" + FormatPlayerTrail());
}

/** @brief 直前の様子の記録を報告に添える1行の文にする */
std::string GamePlayBugWatcher::FormatPlayerTrail() const {
    std::string trail;
    for (const std::string& sample : state_.playerTrail) {
        trail += (trail.empty() ? "" : " → ") + sample;
    }
    return "直前の様子（約 " + std::to_string(kCheckIntervalFrames) + " フレームごと古い順）: " + trail;
}

/** @brief 自動テストプレイの監視で、武器の持ち方に不具合が無いか調べる */
void GamePlayBugWatcher::CheckWeapons() {
    const WeaponManager* weapons = WeaponManager::GetInstance();
    const int weaponCount = static_cast<int>(weapons->GetList().size());
    // 選んでいる枠と、手に持っている武器が食い違っていないか
    const int selected = weapons->GetSelectedSlot();
    if (selected >= 0 && weapons->HasEquippedWeapon() && weapons->GetSlotWeaponIndex(selected) != weapons->GetIndex()) {
        SmokeTestRunner::ReportIssue("武器", "持っている武器", "枠 " + std::to_string(selected + 1) + " の武器と手に持っている武器が違う");
    }
    // 合体の相棒の番号が、武器の一覧の中にあるか（ボスの枠も含む）
    for (int slot = 0; slot <= WeaponManager::kBossSlot; ++slot) {
        const int partner = weapons->GetFusedWeaponIndex(slot);
        if (partner >= weaponCount || (partner >= 0 && weapons->GetSlotWeaponIndex(slot) < 0)) {
            SmokeTestRunner::ReportIssue("武器", "合体", "枠 " + std::to_string(slot + 1) + " の合体の相棒の番号がおかしい " + std::to_string(partner));
        }
    }
}

/** @brief 自動テストプレイの監視で、味方のボスに不具合が無いか調べる（離れすぎたまま・落ちたまま・体力が範囲の外） */
void GamePlayBugWatcher::CheckAlly(const BugWatchContext& context, float elapsed) {
    if (context.ally == nullptr || !context.ally->IsActive()) {
        return;
    }
    const Vector3& allyPos = context.ally->GetPosition();
    const Vector3 playerPos = context.player->GetPosition();
    // 離れすぎたら戻すはずなので、離れたままなら戻す処理が効いていない
    const bool tooFar = std::abs(allyPos.x - playerPos.x) > AllyTune().leashDistance * kAllyFarRatio;
    if (Sustained("ally_far", tooFar, elapsed, kSustainSeconds)) {
        SmokeTestRunner::ReportIssue("味方のボス", "離れすぎ", "プレイヤー " + FormatPosition(playerPos) + " から離れたまま " + FormatPosition(allyPos));
    }
    const bool fellOut = allyPos.y < playerPos.y - kAllyFallMargin;
    if (Sustained("ally_fall", fellOut, elapsed, kSustainSeconds)) {
        SmokeTestRunner::ReportIssue("味方のボス", "落下", "プレイヤーよりずっと下にいる " + FormatPosition(allyPos));
    }
    const float hp = context.ally->HpRatio();
    if (hp < 0.0f || hp > 1.0f) {
        SmokeTestRunner::ReportIssue("味方のボス", "体力", "体力の割合が範囲の外 " + std::to_string(hp));
    }
}

/** @brief 自動テストプレイの間だけ、遊んでいる様子から不具合を探してSmokeTestRunnerへ知らせる */
void GamePlayBugWatcher::Run(const BugWatchContext& context) {
    if (!SmokeTestRunner::IsActive() || context.player == nullptr || context.editor == nullptr) {
        return;
    }
    const bool combatUpdating = !context.executionActive && !context.weaponChoiceOpen;
    if (combatUpdating) {
        ++combatFrames_;
    }
    if (context.weaponChoiceOpen) {
        ++choiceFrames_;
    } else {
        choiceFrames_ = kNoFrames;
    }
    if (--state_.framesUntilCheck > 0) {
        return;
    }
    state_.framesUntilCheck = kCheckIntervalFrames;
    const float elapsed = static_cast<float>(combatUpdating ? combatFrames_ : kNoFrames) * gameConstants::kFrameDeltaTime;
    combatFrames_ = kNoFrames;

    // 地形（敵の体と扉を除く）からステージの広さを測る
    const std::vector<AABB> terrain = context.editor->GetCameraBoundColliders();
    AABB stageBounds {};
    const bool hasBounds = ComputeStageBounds(terrain, stageBounds);
    // 不在や非表示で調べなかった相手の時間を、再び現れた時に足さない
    previousSuspectSeconds_.swap(state_.suspectSeconds);
    state_.suspectSeconds.clear();
    CheckPlayer(context, stageBounds, hasBounds, terrain, elapsed);
    CheckWeapons();
    CheckAlly(context, elapsed);
    CheckEnemies(context, stageBounds, hasBounds, terrain, elapsed);
    CheckEnemyGroupConditions(context, stageBounds, hasBounds, terrain, elapsed);
    CheckVisuals(context, terrain, elapsed);
    CheckRecentFeatures(context, elapsed);
}

/** @brief 異常な状態がthreshold秒続いたか（相手ごとにkeyで数える） */
bool GamePlayBugWatcher::Sustained(const std::string& key, bool active, float elapsed, float threshold) {
    if (!active) {
        return false;
    }
    const auto previous = std::find_if(previousSuspectSeconds_.begin(), previousSuspectSeconds_.end(), [&](const auto& entry) {
        return entry.first == key;
    });
    const float seconds = previous == previousSuspectSeconds_.end() ? elapsed : previous->second + elapsed;
    state_.suspectSeconds.emplace_back(key, seconds);
    return seconds >= threshold;
}

/** @brief 前に調べた時から今までに壁や閉じた扉をすり抜けていないか調べる（前の位置を覚え直す前に呼ぶ） */
void GamePlayBugWatcher::CheckWallPassThrough(const BugWatchContext& context, const Vector3& position) {
    // 前に調べた時から今までに、跳び越せない高さの壁や閉じた扉の真ん中を体の高さで横切っていたら、すり抜けている
    if (state_.hasLastPlayerPosition) {
        const Vector3& from = state_.lastPlayerPosition;
        const float minX = (std::min)(from.x, position.x);
        const float maxX = (std::max)(from.x, position.x);
        const std::vector<AABB> solids = context.editor->GetTerrainColliders();
        // 高さ1のブロックを積んだ壁もあるので、同じ横の位置にすき間なく積み上がったブロックを1本の壁として見る
        // （床・階段・天井のように間の空いたブロックは別々に数える、立っている足元のブロックは体に数えない）
        const auto wallSegmentAt = [&](float centerX, float y, float& bottom, float& top) {
            bool found = false;
            for (const AABB& other : solids) {
                const bool sameColumn = std::abs((other.min.x + other.max.x) * kHalf - centerX) < kWallColumnTolerance;
                if (sameColumn && other.max.y > y - kPlayerBodyHalfHeight + kTrailFootClearance && other.min.y < y + kPlayerBodyHalfHeight) {
                    bottom = other.min.y;
                    top = other.max.y;
                    found = true;
                    break;
                }
            }
            if (!found) {
                return false;
            }
            // 上下に接しているブロックをつなげて、積み上がった壁の上下の端を求める
            bool extended = true;
            while (extended) {
                extended = false;
                for (const AABB& other : solids) {
                    if (std::abs((other.min.x + other.max.x) * kHalf - centerX) >= kWallColumnTolerance) {
                        continue;
                    }
                    if (other.min.y < bottom && other.max.y >= bottom - kWallStackGap) {
                        bottom = other.min.y;
                        extended = true;
                    }
                    if (other.max.y > top && other.min.y <= top + kWallStackGap) {
                        top = other.max.y;
                        extended = true;
                    }
                }
            }
            return true;
        };
        for (const AABB& block : solids) {
            const float centerX = (block.min.x + block.max.x) * kHalf;
            if (!(minX < centerX && centerX < maxX)) {
                continue;
            }
            // 動く前と後の両方の体の高さに、同じ1本の高い壁があれば、すり抜けている
            float fromBottom = 0.0f;
            float fromTop = 0.0f;
            float toBottom = 0.0f;
            float toTop = 0.0f;
            const bool atFrom = wallSegmentAt(centerX, from.y, fromBottom, fromTop);
            const bool atTo = wallSegmentAt(centerX, position.y, toBottom, toTop);
            const bool sameWall = atFrom && atTo && fromBottom == toBottom && fromTop == toTop;
            if (sameWall && fromTop - fromBottom >= kPassThroughWallHeight) {
                SmokeTestRunner::ReportIssue("プレイヤー", "壁抜け", FormatPosition(from) + " から " + FormatPosition(position)
                    + " へ動いた間に x=" + std::to_string(centerX) + " の壁か閉じた扉をすり抜けた" + FormatPlayerTrail());
                break;
            }
        }
    }
}

/** @brief 先へ進む操作を続けているのに右へ進めなくなっていないか調べる */
void GamePlayBugWatcher::CheckProgress(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed) {
    const EnemyEntity* boss = context.boss;
    const Vector3 position = context.player->GetPosition();
    // 先へ進む操作をしている間に、右へ進めなくなっていないか（ボス戦の最中は止まって当然なので数えない）
    const bool expecting = !context.weaponChoiceOpen && !context.executionActive && SmokeTestRunner::IsExpectingProgress();
    if (!expecting) {
        state_.wasExpectingProgress = false;
        return;
    }
    if (!state_.wasExpectingProgress) {
        state_.wasExpectingProgress = true;
        state_.bestX = position.x;
        state_.stallSeconds = 0.0f;
        return;
    }
    if (position.x > state_.bestX + kProgressEpsilon) {
        state_.bestX = position.x;
        state_.stallSeconds = 0.0f;
        return;
    }
    const bool bossNearOrDown = boss != nullptr
        && (boss->IsDefeated() || std::abs(boss->GetPosition().x - position.x) < kBossNearDistance);
    // 倒せる敵が近くか後ろに残っていて扉が閉まっているのは当然（右へ進み続けるボットが、近くや通り過ぎた敵を倒せていないだけ）
    // 前の遠くに残っている敵は、閉じた扉の向こうで本当に届かないことがあるので数える
    const auto fightableNear = [&]() {
        for (const EnemyGroupWatch& watch : context.editor->CollectEnemyGroupWatches()) {
            if (watch.met) {
                continue;
            }
            for (const WatchedEnemyState& enemy : watch.enemies) {
                const bool fightable = !enemy.defeated && enemy.active
                    && UnreachableReason(enemy.position, enemy.visible, stageBounds, hasBounds, terrain).empty();
                const bool nearOrBehind = std::abs(enemy.position.x - position.x) <= kFightableEnemyDistance || enemy.position.x < position.x;
                if (fightable && nearOrBehind) {
                    return true;
                }
            }
        }
        return false;
    };
    if (bossNearOrDown || context.finalBossMode || fightableNear()) {
        state_.stallSeconds = 0.0f;
        return;
    }
    state_.stallSeconds += elapsed;
    if (state_.stallSeconds < kStallSeconds) {
        return;
    }
    state_.stallSeconds = 0.0f;
    // どの条件が成立していないかと、その条件で生き残っている敵の様子も添えて、扉の前で止まっている訳を分かるようにする
    std::string unmet;
    std::string survivors;
    for (const EnemyGroupWatch& watch : context.editor->CollectEnemyGroupWatches()) {
        if (watch.met) {
            continue;
        }
        unmet += (unmet.empty() ? "" : ", ") + watch.conditionName;
        for (const WatchedEnemyState& enemy : watch.enemies) {
            if (enemy.defeated) {
                continue;
            }
            survivors += (survivors.empty() ? "" : ", ") + enemy.name + " " + FormatPosition(enemy.position) + " 体力 " + std::to_string(enemy.hp)
                + (enemy.active ? "" : " 無効中") + (enemy.visible ? "" : " 見えない");
        }
    }
    SmokeTestRunner::ReportIssue("先へ進めない", "x=" + std::to_string(static_cast<int>(state_.bestX)),
        "右へ進む操作を続けても " + FormatPosition(position) + " から進めない、成立していない条件: " + (unmet.empty() ? "なし" : unmet)
            + "、残っている敵: " + (survivors.empty() ? "なし" : survivors));
}

/** @brief プレイヤーの位置・体力・先へ進めるかを調べる */
void GamePlayBugWatcher::CheckPlayer(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed) {
    const Player* player = context.player;
    const Vector3 position = player->GetPosition();
    if (!IsFinite(position)) {
        SmokeTestRunner::ReportIssue("プレイヤー", "位置", "位置に数でない値が入った");
        return;
    }
    // 手順がプレイヤーを離れた所へ移した後は、移す前の位置と比べない（壁抜けや先へ進めないと間違えないように）
    if (state_.teleportCount != SmokeTestRunner::TeleportCount()) {
        state_.teleportCount = SmokeTestRunner::TeleportCount();
        state_.hasLastPlayerPosition = false;
        state_.wasExpectingProgress = false;
        state_.playerTrail.clear();
        state_.lastGroundedPosition = position;
    }
    if (player->IsOnGround()) {
        state_.lastGroundedPosition = position;
    }
    RecordPlayerTrail(context, position);
    CheckWallPassThrough(context, position);
    state_.lastPlayerPosition = position;
    state_.hasLastPlayerPosition = true;
    const bool fellOut = hasBounds && position.y < stageBounds.min.y - kFallMargin;
    if (Sustained("player_fall", fellOut, elapsed, kSustainSeconds)) {
        // どこから抜けたかを追えるよう、最後に床に立っていた所も添える
        SmokeTestRunner::ReportIssue("プレイヤー", "落下", "床を抜けて地形の一番下より下にいる " + FormatPosition(position)
            + "、最後に床に立っていた所 " + FormatPosition(state_.lastGroundedPosition));
    }
    const RunData* runData = RunData::GetInstance();
    if (runData->GetHp() < 0 || runData->GetHp() > runData->GetMaxHp()) {
        SmokeTestRunner::ReportIssue("プレイヤー", "体力", "体力が範囲の外 " + std::to_string(runData->GetHp()) + " / " + std::to_string(runData->GetMaxHp()));
    }

    CheckProgress(context, stageBounds, hasBounds, terrain, elapsed);
}

/** @brief ボス以外の生きている敵が、置いてある爆弾にめり込んだままでないか調べる */
void GamePlayBugWatcher::CheckEnemiesInBombs(const BugWatchContext& context, float elapsed) {
    const std::vector<AABB> bombs = context.editor->GetPlacedBombBounds();
    if (bombs.empty()) {
        return;
    }
    for (const CombatEnemyRef& ref : context.editor->GetCombatEnemies()) {
        const EnemyEntity* enemy = ref.enemy;
        if (ref.isStageBoss || enemy == nullptr || enemy->IsDefeated()) {
            continue;
        }
        const Vector3 position = enemy->GetPosition();
        const float halfWidth = enemy->WallBodyHalfWidth(kHalf) - kBombOverlapDepth;
        const bool inside = std::any_of(bombs.begin(), bombs.end(), [&](const AABB& bomb) {
            return position.x + halfWidth > bomb.min.x && position.x - halfWidth < bomb.max.x
                && position.y + kBombOverlapDepth < bomb.max.y && position.y + enemy->WallBodyHeight(kEnemyHeadFallback) > bomb.min.y;
        });
        if (Sustained("enemy_in_bomb_" + std::to_string(ref.instanceId), inside, elapsed, kVisualSustainSeconds)) {
            SmokeTestRunner::ReportIssue("敵の位置", "爆弾にめり込んでいる " + ref.name, "敵 " + FormatPosition(position) + " が置いてある爆弾の中にいる");
        }
    }
}

/** @brief 生きている敵が届かない所にいないか・生き返っていないかを調べる */
void GamePlayBugWatcher::CheckEnemies(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed) {
    CheckEnemiesInBombs(context, elapsed);
    // 無効中や撃破中を挟んだ移動は、一度の監視間隔で動いた距離とは比べられない
    decltype(state_.enemyLastPositions) previousPositions;
    previousPositions.swap(state_.enemyLastPositions);
    for (const CombatEnemyRef& ref : context.editor->GetCombatEnemies()) {
        const EnemyEntity* enemy = ref.enemy;
        const std::pair<const EnemyEntity*, uint64_t> identity = { enemy, ref.instanceId };
        auto& seen = state_.defeatedSeen;
        const bool wasDefeated = std::find(seen.begin(), seen.end(), identity) != seen.end();
        if (enemy->IsDefeated()) {
            if (!wasDefeated) {
                seen.push_back(identity);
            }
            continue;
        }
        // 前に調べた時から理由も無く一気に遠くへ動いていたら、どこからどこへ動いたかを知らせる（端へ戻された・持ち場へ戻された敵を見つける）
        // ボスの技・吹き飛び・急降下などの台本の動きは速くて当然なので、前か今のどちらかがそうなら数えない
        const Vector3 position = enemy->GetPosition();
        const bool fastMoveExpected = ref.isStageBoss || enemy->IsBlownAway() || enemy->IsScripted();
        const auto last = previousPositions.find(ref.instanceId);
        if (last != previousPositions.end() && !last->second.fastMoveExpected && !fastMoveExpected
            && std::abs(position.x - last->second.position.x) >= kEnemyTeleportDistance) {
            SmokeTestRunner::ReportIssue("敵の位置", "瞬間移動 " + ref.name,
                FormatPosition(last->second.position) + " から " + FormatPosition(position) + " へ、吹き飛びも技も無しに一気に動いた（体力 "
                    + std::to_string(enemy->GetHp()) + "）");
        }
        state_.enemyLastPositions[ref.instanceId] = { position, fastMoveExpected };
        // 倒されたのを見た敵が、同じ実体のまま倒されていない扱いに戻った
        if (wasDefeated) {
            SmokeTestRunner::ReportIssue("敵が生き返った", ref.name,
                "倒された後に倒されていない扱いに戻った（体力 " + std::to_string(enemy->GetHp()) + "、" + FormatPosition(enemy->GetPosition())
                    + (enemy->IsVisible() ? "" : "、見えない") + "）");
            seen.erase(std::remove(seen.begin(), seen.end(), identity), seen.end());
        }
        // ステージのボスは段差に入り込んでも横へ押し出され、足元の点が低い段差に掛かるだけで届かないわけではないので、埋まっているかは見ない
        const std::string reason = UnreachableReason(enemy->GetPosition(), enemy->IsVisible(), stageBounds, hasBounds, ref.isStageBoss ? std::vector<AABB> {} : terrain);
        if (Sustained("enemy_" + std::to_string(ref.instanceId), !reason.empty(), elapsed, kSustainSeconds)) {
            SmokeTestRunner::ReportIssue("届かない所の敵", ref.name,
                reason + " " + FormatPosition(enemy->GetPosition()) + " 体力 " + std::to_string(enemy->GetHp()) + (ref.isStageBoss ? "（ボス）" : ""));
        }
    }
}

/** @brief 敵グループの全滅を待つ条件（扉など）が、倒し切ったのに成立しない所を探す */
void GamePlayBugWatcher::CheckEnemyGroupConditions(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed) {
    for (const EnemyGroupWatch& watch : context.editor->CollectEnemyGroupWatches()) {
        // 出現待ちの敵がいる間と、敵がまだ1体も出ていない間は成立しなくて当然
        bool stuck = false;
        std::string detail;
        if (!watch.met && !watch.waitingSpawn && !watch.enemies.empty()) {
            // 生きている敵が残っていて、その全員が届かない所にいたら、プレイヤーには倒し切ったように見えている
            int aliveCount = 0;
            int unreachableCount = 0;
            for (const WatchedEnemyState& enemy : watch.enemies) {
                if (enemy.defeated) {
                    continue;
                }
                ++aliveCount;
                const std::string reason = enemy.active ? UnreachableReason(enemy.position, enemy.visible, stageBounds, hasBounds, enemy.stageBoss ? std::vector<AABB> {} : terrain)
                                                        : std::string("無効中なのに生きている（攻撃が当たらない）");
                if (!reason.empty()) {
                    ++unreachableCount;
                    detail += (detail.empty() ? "" : ", ") + enemy.name + "（" + reason + " " + FormatPosition(enemy.position)
                        + " 体力 " + std::to_string(enemy.hp) + "）";
                }
            }
            if (aliveCount == 0) {
                stuck = true;
                detail = "全員倒されているのに条件が成立していない";
            } else if (unreachableCount == aliveCount) {
                stuck = true;
                detail = "残りの敵が全員届かない所にいる: " + detail;
            }
        }
        if (Sustained("condition_" + watch.conditionName, stuck, elapsed, kConditionSustainSeconds)) {
            SmokeTestRunner::ReportIssue("扉の条件が成立しない", watch.conditionName, "グループ " + watch.group + ": " + detail);
        }
    }
}

/** @brief ステージを読み直した時に、前のステージの様子を忘れる */
void GamePlayBugWatcher::ResetForLevel() {
    // 前の面と同じ名前の敵や扉でも、位置と異常の継続時間は引き継げない
    state_ = {};
    previousSuspectSeconds_.clear();
    combatFrames_ = kNoFrames;
    choiceFrames_ = kNoFrames;
}

/** @brief 見た目の不具合を探す（武器が手から浮く・地形にめり込む・見た目と当たりのずれ・画面の外） */
void GamePlayBugWatcher::CheckVisuals(const BugWatchContext& context, const std::vector<AABB>& terrain, float elapsed) {
    for (const CombatEnemyRef& ref : context.editor->GetCombatEnemies()) {
        if (ref.enemy != nullptr && ref.enemy->IsVisible()) {
            CheckEnemyVisual(ref, terrain, elapsed);
        }
    }
    CheckThrownWeapons(context, terrain, elapsed);
    CheckPlayerOnScreen(context, elapsed);
}

/** @brief 敵1体の見た目（体・手に持った武器・落とした武器）に不具合が無いか調べる */
void GamePlayBugWatcher::CheckEnemyVisual(const CombatEnemyRef& ref, const std::vector<AABB>& terrain, float elapsed) {
    const EnemyEntity& enemy = *ref.enemy;
    const std::string& name = ref.name;
    const std::string timerId = std::to_string(ref.instanceId);
    const EnemyEntity::VisualProbe probe = enemy.ProbeVisuals();
    // 数でない値が入ると、モデルが消えたり画面いっぱいに伸びたりする
    if (!IsFinite(probe.actualBody) || !IsFinite(probe.weaponPosition) || !IsFinite(probe.weaponScale)) {
        SmokeTestRunner::ReportIssue("見た目", "数でない値 " + name, "体か武器の位置・大きさに数でない値が入った");
        return;
    }
    // 体のモデルが当たりの位置から離れたまま（見た目だけ残る・当たりだけ動く）
    // モンスターは上下に揺れて奥へずれるので横だけ比べる
    const float dx = probe.actualBody.x - probe.expectedBody.x;
    const float dy = probe.actualBody.y - probe.expectedBody.y;
    const float bodyGap = probe.monsterLook ? std::abs(dx) : std::sqrt(dx * dx + dy * dy);
    if (Sustained("visual_body_" + timerId, bodyGap > kBodyVisualGap, elapsed, kVisualSustainSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "体と当たりのずれ " + name,
            "体のモデル " + FormatPosition(probe.actualBody) + " が当たりの位置 " + FormatPosition(probe.expectedBody) + " から離れている");
    }
    // 手に持った武器が手から離れて宙に浮いている
    if (probe.checkHand && !probe.handFound) {
        if (Sustained("visual_missing_hand_" + timerId, true, elapsed, kVisualSustainSeconds)) {
            SmokeTestRunner::ReportIssue("見た目", "手の骨が無い " + name, "武器を付ける手の骨が見つからず武器が手に付かない");
        }
    } else {
        const float hx = probe.weaponPosition.x - probe.handPosition.x;
        const float hy = probe.weaponPosition.y - probe.handPosition.y;
        const float hz = probe.weaponPosition.z - probe.handPosition.z;
        const bool floating = probe.checkHand && std::sqrt(hx * hx + hy * hy + hz * hz) > kWeaponHandGap;
        if (Sustained("visual_hand_" + timerId, floating, elapsed, kVisualSustainSeconds)) {
            SmokeTestRunner::ReportIssue("見た目", "武器が手から浮いている " + name,
                "武器 " + FormatPosition(probe.weaponPosition) + " が手 " + FormatPosition(probe.handPosition) + " から離れている");
        }
    }
    // 落とした武器や撃破後に浮かべた武器が地形にめり込んでいる（真ん中と上の先を見る、床に寝かせた武器は先が上を向かないので厚みの分だけ見る）
    const float tipHeight = probe.weaponLying ? kLyingWeaponHalfThickness : kWeaponHalfLength;
    const Vector3 weaponTip = { probe.weaponPosition.x, probe.weaponPosition.y + tipHeight, probe.weaponPosition.z };
    const bool buried = probe.weaponResting && (IsInsideTerrain(probe.weaponPosition, terrain) || IsInsideTerrain(weaponTip, terrain));
    // 落とした武器や浮かべた武器に、手に持つ間だけの大きさの倍率が残っている（巨大な武器が転がって見える）
    const bool oversized = probe.weaponResting && probe.weaponScale.y > probe.restingWeaponMaxScale.y * kWeaponScaleTolerance;
    if (Sustained("visual_weapon_scale_" + timerId, oversized, elapsed, kVisualSustainSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "置かれた武器が大きすぎる " + name, "落とした武器か浮かべた武器の大きさ " + FormatPosition(probe.weaponScale)
            + " が上限 " + FormatPosition(probe.restingWeaponMaxScale) + " を超えている");
    }
    if (Sustained("visual_dropped_" + timerId, buried, elapsed, kVisualSustainSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "置かれた武器が地形の中 " + name, "落とした武器か浮かべた武器が " + FormatPosition(probe.weaponPosition) + " で地形に刺さっている");
    }
    // 体の上のほうが天井や足場の中に埋まったまま（跳びかかりや打ち上げで上がりすぎた）
    const float headHeight = enemy.WallBodyHeight(kEnemyHeadFallback) * kEnemyHeadProbeRatio;
    const Vector3 head = { probe.expectedBody.x, probe.expectedBody.y + headHeight, probe.expectedBody.z };
    // ステージのボスは体が大きく、頭の高さの点が部屋の上の飾りや梁に掛かるだけのことが多い（跳ぶ技は頭上の空きを見て高さを抑えている）ので調べない
    const bool headBuried = !ref.isStageBoss && !enemy.IsDefeated() && IsInsideTerrain(head, terrain);
    if (Sustained("visual_head_" + timerId, headBuried, elapsed, kVisualSustainSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "体が天井に埋まっている " + name, "敵の頭 " + FormatPosition(head) + " が地形の中にある");
    }
}

/** @brief プレイヤーが投げた武器が地形の中に入っていないか調べる */
void GamePlayBugWatcher::CheckThrownWeapons(const BugWatchContext& context, const std::vector<AABB>& terrain, float elapsed) {
    const Player* player = context.player;
    // 捨てて投げた武器は飛んでいる時間が短いので、見つけたらすぐ知らせる
    if (player->HasWeaponInFlight() && IsInsideTerrain(player->GetWeaponThrowPosition(), terrain)) {
        SmokeTestRunner::ReportIssue("見た目", "投げた武器が壁の中", "捨てて投げた武器が " + FormatPosition(player->GetWeaponThrowPosition()) + " で地形に入った");
    }
    // 投げた大剣は渦を巻いて留まるので、続いた時だけ知らせる
    const bool swordBuried = player->IsGreatswordSpinning() && IsInsideTerrain(player->GetGreatswordThrowPos(), terrain);
    if (Sustained("visual_greatsword", swordBuried, elapsed, kVisualSustainSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "投げた大剣が壁の中", "渦を巻く大剣が " + FormatPosition(player->GetGreatswordThrowPos()) + " で地形に埋まっている");
    }
}

/** @brief プレイヤーが画面の外へ出たままになっていないか調べる */
void GamePlayBugWatcher::CheckPlayerOnScreen(const BugWatchContext& context, float elapsed) {
    // とどめの演出はカメラを大きく動かすので数えない、ラスボスの闘技場は見た目を回して置くので当たりの位置では比べられない
    if (context.camera == nullptr || context.executionActive || context.finalBossMode) {
        return;
    }
    const Vector3 feet = context.player->GetPosition();
    const Vector3 center = { feet.x, feet.y + kPlayerCenterHeight, feet.z };
    // 行ベクトルの規約でclip = world * VP
    const Matrix4x4 vp = Multiply(context.camera->GetViewMatrix(), context.camera->GetProjectionMatrix());
    const float cx = center.x * vp.m[0][0] + center.y * vp.m[1][0] + center.z * vp.m[2][0] + vp.m[3][0];
    const float cy = center.x * vp.m[0][1] + center.y * vp.m[1][1] + center.z * vp.m[2][1] + vp.m[3][1];
    const float cw = center.x * vp.m[0][3] + center.y * vp.m[1][3] + center.z * vp.m[2][3] + vp.m[3][3];
    const bool offScreen = cw <= kMinClipW || std::abs(cx / cw) > kScreenEdgeNdc || std::abs(cy / cw) > kScreenEdgeNdc;
    if (Sustained("visual_offscreen", offScreen, elapsed, kOffScreenSustainSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "プレイヤーが画面の外", "プレイヤー " + FormatPosition(feet) + " がカメラに映っていない");
    }
}

} // namespace engine::game
