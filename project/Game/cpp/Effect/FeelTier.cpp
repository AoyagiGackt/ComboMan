/**
 * @file FeelTier.cpp
 * @brief 手応えの段（feel_tiers.json）の読み込みと、名前からの引き当て
 */
#include "FeelTier.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "Logger.h"
#include <array>
#include <cstddef>

namespace engine::game {
namespace {
constexpr const char* kConfigPath = "Resources/Config/feel_tiers.json";
constexpr std::size_t kTierCount = static_cast<std::size_t>(FeelTier::kCount);

/** @brief 段の名前（FeelTier の並びと同じ） */
constexpr std::array<const char*, kTierCount> kNames = { "tick", "light", "medium", "strong", "heavy", "finisher", "climax" };

/** @brief JSON に無い時の段の値（FeelTier の並びと同じ） */
constexpr std::array<FeelTierDef, kTierCount> kDefaults = { {
    { 1, 0.05f, 0.06f },
    { 2, 0.10f, 0.08f },
    { 4, 0.16f, 0.12f },
    { 6, 0.22f, 0.15f },
    { 9, 0.30f, 0.20f },
    { 12, 0.40f, 0.24f },
    { 16, 0.55f, 0.35f },
} };

/** @brief 1段ぶんの JSON のキーと FeelTierDef のメンバの対応 */
constexpr JsonField<FeelTierDef> kTierFields[] = {
    { nullptr, "hitStop", &FeelTierDef::hitStop },
    { nullptr, "shake", &FeelTierDef::shake },
    { nullptr, "shakeSeconds", &FeelTierDef::shakeSeconds },
};

/** @brief feel_tiers.json の tiers を段の並びで読む（無い段は既定値） */
std::array<FeelTierDef, kTierCount> LoadTiers() {
    std::array<FeelTierDef, kTierCount> tiers = kDefaults;
    const nlohmann::json root = JsonHelper::Load(kConfigPath);
    const auto found = root.find("tiers");
    if (found == root.end() || !found->is_object()) {
        return tiers;
    }
    for (std::size_t i = 0; i < kTierCount; ++i) {
        const auto tier = found->find(kNames[i]);
        if (tier != found->end()) {
            ReadJsonFields(*tier, kTierFields, tiers[i]);
        }
    }
    return tiers;
}
} // namespace

namespace feelTier {

/** @brief 段の値（初めて呼んだ時に feel_tiers.json を読む） */
const FeelTierDef& Get(FeelTier tier) {
    static const std::array<FeelTierDef, kTierCount> kTiers = LoadTiers();
    const std::size_t index = static_cast<std::size_t>(tier);
    return kTiers[index < kTierCount ? index : 0];
}

/** @brief 段の止めのフレーム数 */
int HitStopFrames(FeelTier tier) {
    return Get(tier).hitStop;
}

/** @brief 名前の段の止めのフレーム数（空や知らない名前なら 0） */
int HitStopFrames(const std::string& name) {
    FeelTier tier = FeelTier::kTick;
    return Parse(name, tier) ? HitStopFrames(tier) : 0;
}

/** @brief 名前から段を探す */
bool Parse(const std::string& name, FeelTier& tier) {
    if (name.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < kTierCount; ++i) {
        if (name == kNames[i]) {
            tier = static_cast<FeelTier>(i);
            return true;
        }
    }
    // 書き間違いは止めずに知らせる（その技は止まらない）
    Logger::LogWarning("[FeelTier] 知らない段の名前です: " + name);
    return false;
}

/** @brief 段の名前 */
const char* Name(FeelTier tier) {
    const std::size_t index = static_cast<std::size_t>(tier);
    return index < kTierCount ? kNames[index] : "";
}

} // namespace feelTier
} // namespace engine::game
