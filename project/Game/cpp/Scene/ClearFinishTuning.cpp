/**
 * @file ClearFinishTuning.cpp
 * @brief クリアの決め演出の調整値をclear_finish.jsonから読み込む
 */
#include "ClearFinishTuning.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "Logger.h"
#include <algorithm>
#include <string>

namespace engine::game::clearFinishTuning {
namespace {
constexpr const char* kConfigPath = "Resources/Config/clear_finish.json";

/** @brief clear_finish.jsonの項目と、読み込み先のメンバの対応 */
constexpr JsonField<FinishTuning> kFinishFields[] = {
    { nullptr, "style", &FinishTuning::style },
    { nullptr, "dimColor", &FinishTuning::dimColor },
    { nullptr, "dimSeconds", &FinishTuning::dimSeconds },
    { "cuts", "count", &FinishTuning::cutCount },
    { "cuts", "countJitter", &FinishTuning::cutCountJitter },
    { "cuts", "interval", &FinishTuning::cutInterval },
    { "cuts", "intervalJitter", &FinishTuning::cutIntervalJitter },
    { "cuts", "spreadU", &FinishTuning::cutSpreadU },
    { "cuts", "spreadV", &FinishTuning::cutSpreadV },
    { "cuts", "layout", &FinishTuning::cutLayout },
    { "cuts", "angleDegrees", &FinishTuning::cutAngleDegrees },
    { "cuts", "angleJitter", &FinishTuning::cutAngleJitter },
    { "cuts", "ringRadius", &FinishTuning::cutRingRadius },
    { "cuts", "seconds", &FinishTuning::cutSeconds },
    { "cuts", "thickness", &FinishTuning::cutThickness },
    { "cuts", "remainThickness", &FinishTuning::cutRemainThickness },
    { "cuts", "flash", &FinishTuning::cutFlash },
    { "cuts", "impact", &FinishTuning::cutImpact },
    { "cuts", "sound", &FinishTuning::cutSound },
    { "blade", "silenceSeconds", &FinishTuning::bladeSilenceSeconds },
    { "blade", "slashSeconds", &FinishTuning::slashSeconds },
    { "blade", "thickness", &FinishTuning::slashThickness },
    { "blade", "remainThickness", &FinishTuning::slashRemainThickness },
    { "blade", "thinSeconds", &FinishTuning::slashThinSeconds },
    { "blade", "glowScale", &FinishTuning::slashGlowScale },
    { "blade", "coreColor", &FinishTuning::slashCoreColor },
    { "blade", "glowColor", &FinishTuning::slashGlowColor },
    { "blade", "holdSeconds", &FinishTuning::slashHoldSeconds },
    { "blade", "angleJitter", &FinishTuning::slashAngleJitter },
    { "blade", "offsetJitter", &FinishTuning::slashOffsetJitter },
    { "blade", "flash", &FinishTuning::slashFlash },
    { "blade", "impact", &FinishTuning::slashImpact },
    { "blade", "sound", &FinishTuning::slashSound },
    { "blasts", "count", &FinishTuning::blastCount },
    { "blasts", "countJitter", &FinishTuning::blastCountJitter },
    { "blasts", "interval", &FinishTuning::blastInterval },
    { "blasts", "intervalJitter", &FinishTuning::blastIntervalJitter },
    { "blasts", "margin", &FinishTuning::blastMargin },
    { "blasts", "layout", &FinishTuning::blastLayout },
    { "blasts", "rowV", &FinishTuning::blastRowV },
    { "blasts", "flame", &FinishTuning::blastFlame },
    { "blasts", "size", &FinishTuning::blastSize },
    { "blasts", "seconds", &FinishTuning::blastSeconds },
    { "blasts", "coreScale", &FinishTuning::blastCoreScale },
    { "blasts", "color", &FinishTuning::blastColor },
    { "blasts", "coreColor", &FinishTuning::blastCoreColor },
    { "blasts", "flash", &FinishTuning::blastFlash },
    { "blasts", "impact", &FinishTuning::blastImpact },
    { "blasts", "sound", &FinishTuning::blastSound },
    { "bomb", "silenceSeconds", &FinishTuning::bombSilenceSeconds },
    { "bomb", "size", &FinishTuning::finaleBlastSize },
    { "bomb", "seconds", &FinishTuning::finaleBlastSeconds },
    { "bomb", "holdSeconds", &FinishTuning::bombHoldSeconds },
    { "bomb", "flash", &FinishTuning::finaleFlash },
    { "bomb", "impact", &FinishTuning::finaleImpact },
    { "bomb", "sound", &FinishTuning::finaleSound },
    { "shatter", "seconds", &FinishTuning::shatterSeconds },
    { "shatter", "crackWidth", &FinishTuning::crackWidth },
    { "shatter", "shardSpeed", &FinishTuning::shardSpeed },
    { nullptr, "soundVolume", &FinishTuning::soundVolume },
};

/** @brief blade.slashes（{ angleDegrees, delay }の配列）を読む（無ければfallbackを返す） */
std::vector<FinishSlash> ReadSlashes(const nlohmann::json& root, const std::vector<FinishSlash>& fallback) {
    const auto blade = root.find("blade");
    if (blade == root.end() || !blade->contains("slashes") || !(*blade)["slashes"].is_array()) {
        return fallback;
    }
    std::vector<FinishSlash> slashes;
    for (const auto& item : (*blade)["slashes"]) {
        FinishSlash slash;
        slash.angleDegrees = item.value("angleDegrees", slash.angleDegrees);
        slash.delay = item.value("delay", slash.delay);
        slashes.push_back(slash);
    }
    return slashes.empty() ? fallback : slashes;
}

/** @brief 本数を負にせず、減らす数を0〜本数の範囲に収める（スプライトを最初に最大の本数だけ作るため） */
void SanitizeCounts(FinishTuning& tuning) {
    tuning.cutCount = (std::max)(tuning.cutCount, 0);
    tuning.blastCount = (std::max)(tuning.blastCount, 0);
    tuning.cutCountJitter = std::clamp(tuning.cutCountJitter, 0, tuning.cutCount);
    tuning.blastCountJitter = std::clamp(tuning.blastCountJitter, 0, tuning.blastCount);
}

/** @brief scopeに書いた項目だけをfallbackから差し替えた決め方を作る */
FinishProfile ReadProfile(const nlohmann::json& scope, const FinishProfile& fallback) {
    FinishProfile profile = fallback;
    ReadJsonFields(scope, kFinishFields, profile.tuning);
    profile.slashes = ReadSlashes(scope, fallback.slashes);
    SanitizeCounts(profile.tuning);
    return profile;
}

/** @brief clear_finish.jsonからクリアの決め演出の設定を読み込む */
FinishConfig LoadConfig() {
    FinishConfig config;
    const nlohmann::json root = JsonHelper::Load(kConfigPath);
    if (!root.is_object()) {
        Logger::LogWarning(std::string("ClearFinish: ") + kConfigPath + " が読めません。既定値で動きます");
        return config;
    }
    config.base = ReadProfile(root, config.base);
    // weaponsには倒し方ごとに既定と違う項目だけを書く
    const auto weapons = root.find("weapons");
    if (weapons == root.end() || !weapons->is_object()) {
        return config;
    }
    for (const auto& item : weapons->items()) {
        if (item.key().starts_with('_') || !item.value().is_object()) {
            continue;
        }
        config.profiles.emplace_back(item.key(), ReadProfile(item.value(), config.base));
    }
    return config;
}

/** @brief 決め方1つぶんの斬線のスプライトの数 */
size_t SlashSpritesOf(const FinishProfile& profile) {
    return static_cast<size_t>(profile.tuning.cutCount) + profile.slashes.size();
}

/** @brief 決め方1つぶんの衝撃のスプライトの数（最後の一撃の1つを足す） */
size_t BlastSpritesOf(const FinishProfile& profile) {
    return static_cast<size_t>(profile.tuning.blastCount) + 1;
}

/** @brief すべての決め方の中で一番多いスプライトの数 */
size_t MaxSpritesOver(size_t (*countOf)(const FinishProfile&)) {
    const FinishConfig& config = Config();
    size_t most = countOf(config.base);
    for (const auto& entry : config.profiles) {
        most = (std::max)(most, countOf(entry.second));
    }
    return most;
}
} // namespace

/** @brief 読み込み済みの設定（初回に読む、変更は次回起動時に反映） */
const FinishConfig& Config() {
    static const FinishConfig kConfig = LoadConfig();
    return kConfig;
}

/** @brief 倒し方の名前に合う決め方を探して無ければ既定の決め方 */
const FinishProfile& ProfileFor(const std::string& name) {
    const FinishConfig& config = Config();
    for (const auto& [profileName, profile] : config.profiles) {
        if (profileName == name) {
            return profile;
        }
    }
    return config.base;
}

/** @brief どの決め方でも足りる斬線のスプライトの数 */
size_t MaxSlashSprites() {
    return MaxSpritesOver(&SlashSpritesOf);
}

/** @brief どの決め方でも足りる衝撃のスプライトの数 */
size_t MaxBlastSprites() {
    return MaxSpritesOver(&BlastSpritesOf);
}
} // namespace engine::game::clearFinishTuning
