/**
 * @file GameSmokeTestClearShowcase.cpp
 * @brief 自動テストの手順clearShowcase（クリアの決め演出を倒し方を決めて確認用に始め、決めた時刻の画面を保存する）
 * @note 手順の表に{ "action": "clearShowcase", "profile": "Spear", "strikeShots": [0.5], "shatterShots": [0.3, 0.9] }のように書く
 *       画面はsmoke_test/clear_showcase/倒し方_番号_場面.pngに保存する、確認用のクリアなのでランの進行とセーブには反映しない
 */
#include "GameSmokeTest.h"
#include "GameConstants.h"
#include "ScreenCapture.h"
#include "StringUtility.h"
#include <cstdio>

namespace engine::game {
namespace {
constexpr const char* kShowcaseFolder = "smoke_test/clear_showcase"; // 画面を保存するフォルダ
constexpr size_t kShotNameCapacity = 160; // 保存するファイルの名前の長さの上限
constexpr float kDefaultStrikeShot = 0.5f; // strikeShotsを書かない時に撮る、演出を始めてからの秒数
constexpr float kDefaultShatterShots[] = { 0.3f, 0.9f, 1.6f }; // shatterShotsを書かない時に撮る、割れ始めてからの秒数

/** @brief 手順の表の秒数の並びを読む（書いていなければfallback） */
std::vector<float> ReadSeconds(const nlohmann::json& raw, const char* key, std::vector<float> fallback) {
    const auto found = raw.find(key);
    if (found == raw.end() || !found->is_array()) {
        return fallback;
    }
    std::vector<float> seconds;
    for (const nlohmann::json& value : *found) {
        if (value.is_number()) {
            seconds.push_back(value.get<float>());
        }
    }
    return seconds;
}
} // namespace

/** @brief 頼んだ倒し方の名前をシーンへ渡して撮り始める */
std::string GameSmokeTest::ConsumeClearShowcaseRequest() {
    if (sClearShowcase.phase != ShowcasePhase::kRequested) {
        return std::string();
    }
    sClearShowcase.phase = ShowcasePhase::kRunning;
    return sClearShowcase.profile;
}

/** @brief 決めの段階は始めてからの秒数で、割れてからは割れ始めからの秒数で画面を保存して、全部撮ったら終える */
void GameSmokeTest::CaptureClearShowcase(bool striking, engine::ScreenCapture& capture) {
    ClearShowcase& showcase = sClearShowcase;
    if (showcase.phase != ShowcasePhase::kRunning) {
        return;
    }
    ++showcase.frames;
    // 1フレームに頼める画面は1枚なので、時刻が重なった物は次のフレームへ回す
    if (striking) {
        const float seconds = static_cast<float>(showcase.frames) * gameConstants::kFrameDeltaTime;
        if (showcase.nextStrike < showcase.strikeShots.size() && seconds >= showcase.strikeShots[showcase.nextStrike]) {
            ++showcase.nextStrike;
            RequestShowcaseShot(capture, "strike");
        }
        return;
    }
    // 決めが終わった最初のフレームは、割る前の画面を撮る所なので全部の印が入った絵になる
    if (showcase.shatterFrame < 0) {
        showcase.shatterFrame = showcase.frames;
        RequestShowcaseShot(capture, "marks");
        return;
    }
    const float sinceShatter = static_cast<float>(showcase.frames - showcase.shatterFrame) * gameConstants::kFrameDeltaTime;
    if (showcase.nextShatter < showcase.shatterShots.size() && sinceShatter >= showcase.shatterShots[showcase.nextShatter]) {
        ++showcase.nextShatter;
        RequestShowcaseShot(capture, "shatter");
    }
    if (showcase.nextShatter >= showcase.shatterShots.size()) {
        showcase.phase = ShowcasePhase::kDone;
    }
}

/** @brief 倒し方と番号と場面を名前にして次に描いた絵を保存するよう頼む */
void GameSmokeTest::RequestShowcaseShot(engine::ScreenCapture& capture, const char* moment) {
    ClearShowcase& showcase = sClearShowcase;
    char name[kShotNameCapacity];
    std::snprintf(name, sizeof(name), "%s/%s_%02d_%s.png", kShowcaseFolder, showcase.profile.c_str(), showcase.shotCount, moment);
    ++showcase.shotCount;
    capture.RequestScreenshot(StringUtility::ConvertString(name));
}

/** @brief ステージの中で頼みを出し、シーンが演出を始めて撮り終えるまで待つ */
bool GameSmokeTest::UpdateClearShowcase(const SmokeTestStep& step) {
    ClearShowcase& showcase = sClearShowcase;
    if (showcase.phase == ShowcasePhase::kDone) {
        showcase = {};
        return true;
    }
    if (showcase.phase != ShowcasePhase::kIdle) {
        return false;
    }
    // ステージに入って画面の切り替えが済んでから頼む
    if (GetCurrentSceneName() != kGameplaySceneName || IsChangingScene()) {
        return false;
    }
    showcase.profile = step.raw.value("profile", std::string());
    showcase.strikeShots = ReadSeconds(step.raw, "strikeShots", { kDefaultStrikeShot });
    showcase.shatterShots = ReadSeconds(step.raw, "shatterShots", { std::begin(kDefaultShatterShots), std::end(kDefaultShatterShots) });
    showcase.phase = ShowcasePhase::kRequested;
    return false;
}

} // namespace engine::game
