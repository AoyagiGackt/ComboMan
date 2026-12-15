/**
 * @file GamePlayBugWatcherRecent.cpp
 * @brief 自動テストプレイの監視のうち、新しく足した仕組みの残りもの（演出の姿勢・きりもみ・空中の攻撃の着地待ち・選ぶ画面・効果音・フォントの素材）を調べる所
 * @note 見つけても止めずに記録だけする、一瞬だけの様子は数えず、続いた時だけ知らせる
 */
#include "GamePlayBugWatcher.h"
#include "GameConstants.h"
#include "JsonHelper.h"
#include "Player.h"
#include "PrivateFont.h"
#include "SmokeTestRunner.h"
#include "WeaponManager.h"
#include <filesystem>
#include <set>
#include <string>

namespace engine::game {
namespace {
constexpr float kLeftoverPoseSeconds = 1.0f; // とどめの演出の姿勢がこれだけ残ったら、演出の後に戻し忘れている
constexpr float kStaleDrillSeconds = 0.5f; // きりもみの段でないのに体を回したままの時間がこれだけ続いたらおかしい
constexpr float kLandingWaitOnGroundSeconds = 1.0f; // 地面にいるのに空中の攻撃が着地を待ったままの時間がこれだけ続いたらおかしい
constexpr float kLandingWaitLongSeconds = 6.0f; // 空中の攻撃が着地を待つ時間がこれだけ続いたら、落ち続けているか着地を見落としている
constexpr float kChoiceOpenStuckSeconds = 15.0f; // 武器を選ぶ画面がこれだけ出たままなら、決定が効いていない
constexpr const char* kSoundConfigPath = "Resources/Config/sounds.json"; // 効果音の割り当て
constexpr const char* kEnemyBodyConfigPath = "Resources/Config/enemy_bodies.json"; // 人型の敵の体の表
constexpr const char* kFontConfigPath = "Resources/Config/fonts.json"; // 文字の絵に使うフォントの指定
constexpr const char* kFontKeys[] = { "ascii", "japanese" }; // fonts.jsonに書くフォントの項目
constexpr const char* kKnightBodyId = "knight"; // 表に書かなくても使える騎士の模型の体の名前
constexpr const char* kBodyAnimationKeys[] = { "idle", "run", "attack" }; // 体や武器の欄に書くアニメの項目
constexpr char kAnimationNameSeparator = '|'; // モデルの中のアニメの名前の区切り（エンジンは最後の区切りより後ろで探す）

/** @brief モデル（.gltf）の中のアニメの名前の一覧を読む（エンジンと同じく、区切りより後ろの名前にする） */
std::set<std::string> ReadAnimationNames(const std::string& modelPath) {
    std::set<std::string> names;
    const nlohmann::json model = JsonHelper::Load(modelPath);
    if (!model.is_object() || !model.contains("animations")) {
        return names;
    }
    for (const auto& animation : model["animations"]) {
        std::string name = animation.value("name", std::string());
        const size_t separator = name.find_last_of(kAnimationNameSeparator);
        if (separator != std::string::npos) {
            name = name.substr(separator + 1);
        }
        names.insert(name);
    }
    return names;
}
constexpr const char* kResourceFolder = "Resources/Config"; // 素材がばらのまま置かれているかを見る所（pakだけの配布版では調べない）
} // namespace

/** @brief 新しく足した仕組みの残りもの（演出の姿勢・きりもみ・空中の攻撃の着地待ち・選ぶ画面・効果音の素材）を調べる */
void GamePlayBugWatcher::CheckRecentFeatures(const BugWatchContext& context, float elapsed) {
    CheckAssetFilesOnce();
    CheckPlayerPoseLeftovers(context, elapsed);
    // とどめの前の主軸を選ぶ画面も含めて、選ぶ画面でゲームを止めたままになっていないか
    if (static_cast<float>(choiceFrames_) * gameConstants::kFrameDeltaTime >= kChoiceOpenStuckSeconds) {
        SmokeTestRunner::ReportIssue("武器", "選ぶ画面で止まったまま",
            "武器を選ぶ画面（とどめの前の主軸選びを含む）でゲームが " + std::to_string(static_cast<int>(kChoiceOpenStuckSeconds)) + " 秒以上止まっている");
    }
    // とどめの演出の最中に選ぶ画面が出ると、演出の姿勢のまま止まって見える（主軸はとどめの前に選ぶ）
    if (context.executionActive && WeaponManager::GetInstance()->HasPendingBossChoice()) {
        SmokeTestRunner::ReportIssue("武器", "とどめ中の主軸選び", "とどめの演出の最中に合体の主軸を選ぶ待ちになっている");
    }
}

/** @brief プレイヤーの姿勢に演出や技の残りものが無いか調べる */
void GamePlayBugWatcher::CheckPlayerPoseLeftovers(const BugWatchContext& context, float elapsed) {
    const Player* player = context.player;
    // とどめの演出が終わったのに、演出で取らせた攻撃の姿勢が残っている（宙で攻撃の格好のまま固まって見える）
    // 選択画面ととどめの演出では戦闘の更新が止まり、姿勢や着地待ちを解消できない
    const bool combatUpdating = !context.executionActive && !context.weaponChoiceOpen;
    const bool leftoverPose = combatUpdating && player->IsPreviewPoseActive();
    if (Sustained("pose_preview_left", leftoverPose, elapsed, kLeftoverPoseSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "演出の姿勢が残っている", "とどめの演出の外で演出用の攻撃の姿勢が残っている");
    }
    // きりもみの段が終わったのに体が回ったまま（斜めや逆さのまま歩いて見える）
    if (Sustained("drill_roll_left", combatUpdating && player->HasStaleDrillRoll(), elapsed, kStaleDrillSeconds)) {
        SmokeTestRunner::ReportIssue("見た目", "きりもみが残っている", "きりもみの段でないのに体を回す行列が残っている");
    }
    // 空中の攻撃の着地待ちが、地面にいるのに終わらない（攻撃が出せなくなる）
    const bool waiting = combatUpdating && player->IsComboWaitingForLanding();
    if (Sustained("air_landing_ground", waiting && player->IsOnGround(), elapsed, kLandingWaitOnGroundSeconds)) {
        SmokeTestRunner::ReportIssue("攻撃", "着地待ちが終わらない", "地面に立っているのに空中の攻撃が着地を待ったまま");
    }
    if (Sustained("air_landing_long", waiting, elapsed, kLandingWaitLongSeconds)) {
        SmokeTestRunner::ReportIssue("攻撃", "着地待ちが長すぎる",
            "空中の攻撃が " + std::to_string(static_cast<int>(kLandingWaitLongSeconds)) + " 秒以上着地を待っている（落ち続けているか着地を見落としている）");
    }
}

/** @brief sounds.jsonの効果音・enemy_bodies.jsonの体の素材とアニメの名前・fonts.jsonのフォントがそろっているか、最初に1回だけ調べる */
void GamePlayBugWatcher::CheckAssetFilesOnce() {
    if (sAssetFilesChecked) {
        return;
    }
    sAssetFilesChecked = true;
    if (!std::filesystem::exists(kResourceFolder)) {
        return;
    }
    // モデルを読み直してアニメの名前を調べるので重い、ゲームの重さとしては数えない
    SmokeTestRunner::ExcludeCurrentUpdateFromTiming();
    CheckSoundFiles();
    CheckEnemyBodyFiles();
    CheckFontFiles();
}

/** @brief fonts.jsonに書いたフォントのファイルがあり、アプリに登録できるか調べる（空の項目はWindowsのフォントなので調べない） */
void GamePlayBugWatcher::CheckFontFiles() {
    const nlohmann::json root = JsonHelper::Load(kFontConfigPath);
    if (!root.is_object()) {
        return;
    }
    for (const char* key : kFontKeys) {
        const std::string path = root.value(key, std::string());
        if (path.empty()) {
            continue;
        }
        if (!std::filesystem::exists(path)) {
            SmokeTestRunner::ReportIssue("文字", "フォントが無い " + std::string(key), path + " が見つからない（Windows のフォントで描かれる）");
            continue;
        }
        // 起動時に登録済みなので、ここでは覚えている名前を返すだけ
        if (engine::graphics::privateFont::Register(path).empty()) {
            SmokeTestRunner::ReportIssue("文字", "フォントを登録できない " + std::string(key), path + " の名前を読めないか Windows が受け付けない（Windows のフォントで描かれる）");
        }
    }
}

/** @brief sounds.jsonに書いた効果音の素材がそろっているか調べる */
void GamePlayBugWatcher::CheckSoundFiles() {
    const nlohmann::json root = JsonHelper::Load(kSoundConfigPath);
    if (!root.is_object()) {
        SmokeTestRunner::ReportIssue("音", "効果音の割り当て", std::string(kSoundConfigPath) + " が読めない");
        return;
    }
    for (const auto& [key, entry] : root.items()) {
        if (!entry.is_object()) {
            continue;
        }
        const std::string path = entry.value("path", std::string());
        if (!path.empty() && !std::filesystem::exists(path)) {
            SmokeTestRunner::ReportIssue("音", "効果音の素材が無い " + key, path + " が見つからない");
        }
    }
}

/** @brief enemy_bodies.jsonに書いたモデル・画像・形のファイルと、アニメの名前がそろっているか調べる */
void GamePlayBugWatcher::CheckEnemyBodyFiles() {
    const nlohmann::json root = JsonHelper::Load(kEnemyBodyConfigPath);
    if (!root.is_object()) {
        SmokeTestRunner::ReportIssue("敵の体", "表", std::string(kEnemyBodyConfigPath) + " が読めない");
        return;
    }
    const nlohmann::json bodies = root.value("bodies", nlohmann::json::object());
    // 体ごとに、ファイルがあるか・書いたアニメがモデルの中にあるかを調べる（知らない名前は黙って最初のアニメになる）
    const auto checkAnimation = [](const std::string& where, const std::string& modelPath, const std::set<std::string>& names, const std::string& name) {
        if (!name.empty() && names.find(name) == names.end()) {
            SmokeTestRunner::ReportIssue("敵の体", "アニメが無い " + where, modelPath + " にアニメ " + name + " が無い（最初のアニメが代わりに流れる）");
        }
    };
    std::set<std::string> motionTargets;
    const auto motionAnimations = root.value("motionAnimations", nlohmann::json::object());
    for (const auto& [knightName, bodyName] : motionAnimations.items()) {
        if (bodyName.is_string()) {
            motionTargets.insert(bodyName.get<std::string>());
        }
    }
    for (const auto& [id, body] : bodies.items()) {
        const std::string modelPath = body.value("directory", std::string()) + "/" + body.value("file", std::string());
        for (const char* key : { "texture", "shape" }) {
            const std::string path = body.value(key, std::string());
            if (path.empty() || !std::filesystem::exists(path)) {
                SmokeTestRunner::ReportIssue("敵の体", "素材が無い " + id, std::string(key) + " の " + path + " が見つからない");
            }
        }
        if (!std::filesystem::exists(modelPath)) {
            SmokeTestRunner::ReportIssue("敵の体", "モデルが無い " + id, modelPath + " が見つからない");
            continue;
        }
        const std::set<std::string> names = ReadAnimationNames(modelPath);
        for (const char* key : kBodyAnimationKeys) {
            checkAnimation(id, modelPath, names, body.value(key, std::string()));
        }
        if (!body.value("knightMotions", false)) {
            for (const std::string& target : motionTargets) {
                checkAnimation(id + " の技の動き", modelPath, names, target);
            }
        }
    }
    // 武器とボスの欄は、指した体があるか・上書きしたアニメがその体にあるかを調べる
    const auto checkUse = [&](const std::string& where, const nlohmann::json& use) {
        const std::string bodyId = use.value("body", std::string(kKnightBodyId));
        if (bodyId == kKnightBodyId) {
            return;
        }
        if (!bodies.contains(bodyId)) {
            SmokeTestRunner::ReportIssue("敵の体", "体が無い " + where, "体 " + bodyId + " が bodies に無い（騎士になる）");
            return;
        }
        const nlohmann::json& body = bodies[bodyId];
        const std::string modelPath = body.value("directory", std::string()) + "/" + body.value("file", std::string());
        const std::set<std::string> names = ReadAnimationNames(modelPath);
        for (const char* key : kBodyAnimationKeys) {
            checkAnimation(where, modelPath, names, use.value(key, std::string()));
        }
    };
    const auto weaponUses = root.value("weapons", nlohmann::json::object());
    for (const auto& [weapon, use] : weaponUses.items()) {
        checkUse("武器 " + weapon, use);
    }
    if (root.contains("boss")) {
        checkUse("ボス", root["boss"]);
    }
}

} // namespace engine::game
