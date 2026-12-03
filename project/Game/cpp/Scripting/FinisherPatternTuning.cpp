/**
 * @file FinisherPatternTuning.cpp
 * @brief F の技で武器ごとに斬撃線をどう刻むかの調整値（finisher_patterns.json）を読む
 */
#include "FinisherPatternTuning.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "Logger.h"

namespace engine::game {
namespace {
constexpr const char* kConfigPath = "Resources/Config/finisher_patterns.json";

/** @brief finisher_patterns.json の1武器ぶんの項目と調整値の対応 */
constexpr JsonField<FinisherPatternData> kPatternFields[] = {
    { nullptr, "lengthScale", &FinisherPatternData::lengthScale },
    { nullptr, "thicknessScale", &FinisherPatternData::thicknessScale },
    { nullptr, "tint", &FinisherPatternData::tint },
    { nullptr, "radius", &FinisherPatternData::radius },
    { nullptr, "jitterDegrees", &FinisherPatternData::jitterDegrees },
};

/** @brief JSON に書く刻み方の名前と種類の対応 */
struct NamedFinisherPattern {
    const char* name;
    FinisherPattern pattern;
};
constexpr NamedFinisherPattern kPatternNames[] = {
    { "scatter", FinisherPattern::kScatter },
    { "pierce", FinisherPattern::kPierce },
    { "cleave", FinisherPattern::kCleave },
    { "quake", FinisherPattern::kQuake },
    { "flurry", FinisherPattern::kFlurry },
    { "crescent", FinisherPattern::kCrescent },
    { "cross", FinisherPattern::kCross },
    { "bounce", FinisherPattern::kBounce },
};

/** @brief 刻み方の名前を種類へ変換する（知らない名前はばらばらに斬る） */
FinisherPattern ParsePattern(const std::string& name) {
    for (const NamedFinisherPattern& entry : kPatternNames) {
        if (name == entry.name) {
            return entry.pattern;
        }
    }
    Logger::LogWarning("FinisherPattern: 知らない刻み方 " + name);
    return FinisherPattern::kScatter;
}

/** @brief finisher_patterns.json から武器ごとの刻み方を読む（書いていない武器はばらばらに斬る） */
std::array<FinisherPatternData, kWeaponTypeCount> LoadAll() {
    std::array<FinisherPatternData, kWeaponTypeCount> result {};
    const nlohmann::json root = JsonHelper::Load(kConfigPath);
    const auto weapons = root.is_object() ? root.find("weapons") : root.end();
    if (!root.is_object() || weapons == root.end() || !weapons->is_object()) {
        Logger::LogWarning(std::string("FinisherPattern: ") + kConfigPath + " が読めません。どの武器もばらばらに斬ります");
        return result;
    }
    for (const NamedWeaponType& entry : kWeaponTypeNames) {
        const auto found = weapons->find(entry.name);
        if (found == weapons->end() || !found->is_object()) {
            continue;
        }
        FinisherPatternData& data = result[static_cast<size_t>(entry.type)];
        ReadJsonFields(*found, kPatternFields, data);
        data.pattern = ParsePattern(found->value("pattern", std::string("scatter")));
    }
    return result;
}
} // namespace

/** @brief 武器の種類の並び順に持つ刻み方（初回に読み込む） */
std::array<FinisherPatternData, kWeaponTypeCount>& FinisherPatternTuning::Mutable() {
    static std::array<FinisherPatternData, kWeaponTypeCount> sData = LoadAll();
    return sData;
}

/** @brief その武器の刻み方を返す */
const FinisherPatternData& FinisherPatternTuning::Get(WeaponType type) {
    const size_t index = static_cast<size_t>(type);
    auto& all = Mutable();
    return all[index < all.size() ? index : 0];
}

/** @brief finisher_patterns.json を読み直す */
void FinisherPatternTuning::Reload() {
    Mutable() = LoadAll();
}

} // namespace engine::game
