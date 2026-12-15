/**
 * @file EnemyFightStyle.cpp
 * @brief 武器ごとの雑魚の動き方の読み込み
 */
#include "EnemyFightStyle.h"
#include "JsonFieldTable.h"
#include <array>
#include <iterator>

namespace engine::game {
namespace {
constexpr const char* kPath = "Resources/Config/enemy_fight_styles.json";
constexpr const char* kWeaponsKey = "weapons";
constexpr const char* kMeleeName = "melee";
constexpr const char* kRangedName = "ranged";
constexpr std::size_t kWeaponCount = std::size(kWeaponTypeNames);

constexpr JsonField<EnemyFightStyle> kFields[] = {
    { nullptr, "attack", &EnemyFightStyle::attack },
    { nullptr, "approachSpeedScale", &EnemyFightStyle::approachSpeedScale },
    { nullptr, "stopDistance", &EnemyFightStyle::stopDistance },
    { nullptr, "attackRange", &EnemyFightStyle::attackRange },
    { nullptr, "reach", &EnemyFightStyle::reach },
    { nullptr, "keepAwayDistance", &EnemyFightStyle::keepAwayDistance },
    { nullptr, "keepAwaySpeedScale", &EnemyFightStyle::keepAwaySpeedScale },
    { nullptr, "lungeDistance", &EnemyFightStyle::lungeDistance },
    { nullptr, "lungeSeconds", &EnemyFightStyle::lungeSeconds },
    { nullptr, "retreatDistance", &EnemyFightStyle::retreatDistance },
    { nullptr, "retreatSeconds", &EnemyFightStyle::retreatSeconds },
    { nullptr, "telegraphScale", &EnemyFightStyle::telegraphScale },
    { nullptr, "recoveryScale", &EnemyFightStyle::recoveryScale },
    { nullptr, "impact", &EnemyFightStyle::impact },
};

/** @brief 武器の種類の並び順で引ける動き方の一覧 */
using FightStyleTable = std::array<EnemyFightStyle, kWeaponCount>;

/** @brief ファイルのweaponsから武器名ごとの動き方を読む、書かれていない武器は既定の値 */
FightStyleTable LoadTable() {
    FightStyleTable table {};
    const nlohmann::json root = JsonHelper::Load(kPath);
    if (!root.is_object() || !root.contains(kWeaponsKey) || !root[kWeaponsKey].is_object()) {
        return table;
    }
    const nlohmann::json& weapons = root[kWeaponsKey];
    for (const NamedWeaponType& entry : kWeaponTypeNames) {
        if (!weapons.contains(entry.name) || !weapons[entry.name].is_object()) {
            continue;
        }
        const auto& weapon = weapons[entry.name];
        EnemyFightStyle& style = table[static_cast<std::size_t>(entry.type)];
        style = ReadJsonFields(weapon, kFields);
        // 配列の順序は出現位置と型の対応に使う
        const auto patterns = weapon.find("patterns");
        if (patterns != weapon.end() && patterns->is_array()) {
            for (const auto& name : *patterns) {
                if (name.is_string()) {
                    style.patterns.push_back(name.get<std::string>());
                }
            }
        }
    }
    return table;
}

/** @brief 初回に読んだ一覧の保管先 */
FightStyleTable& StoredTable() {
    static FightStyleTable sTable = LoadTable();
    return sTable;
}
} // namespace

/** @brief 設定に近接か投げるかの指定が無ければ武器の既定に従う */
bool EnemyFightStyle::ResolveMelee(bool weaponMelee) const {
    if (attack == kMeleeName) {
        return true;
    }
    if (attack == kRangedName) {
        return false;
    }
    return weaponMelee;
}

/** @brief 武器で動きを変えない敵が使う何も変えない値を返す */
const EnemyFightStyle& EnemyFightStyle::Neutral() {
    static const EnemyFightStyle kNeutral {};
    return kNeutral;
}

/** @brief 表に無い武器でも必ず使える動き方を返す */
const EnemyFightStyle& EnemyFightStyle::For(WeaponType weapon) {
    const std::size_t index = static_cast<std::size_t>(weapon);
    const FightStyleTable& table = StoredTable();
    return index < table.size() ? table[index] : Neutral();
}

/** @brief 保管先を書き換え出ている敵にもすぐ効かせる */
void EnemyFightStyle::Reload() {
    StoredTable() = LoadTable();
}

} // namespace engine::game
