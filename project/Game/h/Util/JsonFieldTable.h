/**
 * @file JsonFieldTable.h
 * @brief 設定構造体のメンバとJSONのキーの対応表から、まとめて値を読み書きする仕組み
 * @note 調整値を足す時は、構造体にメンバを足して対応表に1行足すだけでJSONから読めるようになる
 *       JSONに無い項目は構造体の既定値のまま残る
 *       行の最後に{ 下限, 上限 }を書くと読み込む時に範囲へ収め調整値エディタではスライダーになる
 *       1つの表でファイル全体を読むならLoadJsonFieldsを使うと書き間違えたキーもログで分かる
 */
#pragma once
#include "Vector3.h"
#include "JsonFieldInfo.h"
#include "JsonHelper.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include "Vector4.h"
#include "json.hpp"
#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

namespace engine::game {

/** @brief JSONの1項目とそれを書き込むメンバの対応 */
template <class Data>
struct JsonField {
    const char* section; ///< ルート直下のオブジェクト名（nullptrならルート直下のキー）
    const char* key; ///< 項目の名前
    std::variant<int Data::*, long long Data::*, float Data::*, bool Data::*, std::string Data::*, Vector3 Data::*, Vector4 Data::*> member; ///< 書き込む先
    JsonRange range {}; ///< 数値が取ってよい範囲（書かなければ範囲なし）
};

namespace jsonFieldDetail {
    inline constexpr std::size_t kVector3Size = 3;

    inline constexpr std::size_t kColorSize = 4;

    /**
     * @brief JSONの値を項目の型に合わせて代入する
     * @return 型が合わず元の値を残した時はfalse
     */
    template <class Value>
    bool Assign(Value& target, const nlohmann::json& value) {
        if constexpr (std::is_same_v<Value, Vector3>) {
            if (value.is_array() && value.size() >= kVector3Size
                && value[0].is_number() && value[1].is_number() && value[2].is_number()) {
                target = { value[0].get<float>(), value[1].get<float>(), value[2].get<float>() };
                return true;
            }
        } else if constexpr (std::is_same_v<Value, Vector4>) {
            // 色は4成分をまとめて検証して不正な配列なら現在値を保つ
            if (value.is_array() && value.size() == kColorSize) {
                target = JsonHelper::ReadColor(value, target);
                return true;
            }
        } else if constexpr (std::is_same_v<Value, std::string>) {
            if (value.is_string()) {
                target = value.get<std::string>();
                return true;
            }
        } else if constexpr (std::is_same_v<Value, bool>) {
            if (value.is_boolean()) {
                target = value.get<bool>();
                return true;
            }
        } else {
            if (value.is_number()) {
                const double number = value.get<double>();
                if (std::isfinite(number)
                    && number >= static_cast<double>((std::numeric_limits<Value>::lowest)())
                    && number <= static_cast<double>((std::numeric_limits<Value>::max)())) {
                    target = value.get<Value>();
                    return true;
                }
            }
        }
        return false;
    }

    /** @brief 数値を範囲に収める（数値でない型には何もしない） */
    template <class Value>
    void ClampToRange([[maybe_unused]] Value& target, [[maybe_unused]] const JsonRange& range, [[maybe_unused]] const std::string& fieldPath) {
        if constexpr (std::is_arithmetic_v<Value> && !std::is_same_v<Value, bool>) {
            const Value clamped = (std::clamp)(target, static_cast<Value>(range.min), static_cast<Value>(range.max));
            if (clamped != target) {
                JsonFieldInfo::Warn(fieldPath + " の値 " + std::to_string(target) + " を範囲に収めて " + std::to_string(clamped) + " にしました");
                target = clamped;
            }
        }
    }

    /** @brief 節と項目を点でつないだ名前 */
    template <class Data>
    std::string FieldPath(const JsonField<Data>& field) {
        return field.section != nullptr ? std::string(field.section) + "." + field.key : std::string(field.key);
    }

    /** @brief 対応表のどの行にも無いキーを書き間違いとして知らせる（_で始まる説明用のキーは除く） */
    template <class Data, std::size_t N>
    void WarnUnknownKeys(const nlohmann::json& scope, const char* section, const JsonField<Data> (&fields)[N], const std::string& fileName) {
        for (const auto& item : scope.items()) {
            const std::string& key = item.key();
            if (key.starts_with('_')) {
                continue;
            }
            const bool known = std::any_of(std::begin(fields), std::end(fields), [&](const JsonField<Data>& field) {
                // ルートでは節の名前もキーとして数える
                if (section == nullptr) {
                    return key == (field.section != nullptr ? field.section : field.key);
                }
                return field.section != nullptr && std::string_view(field.section) == section && key == field.key;
            });
            if (!known) {
                JsonFieldInfo::Warn(fileName + " の " + (section != nullptr ? std::string(section) + "." : std::string()) + key
                    + " は読まれていません、名前を確かめてください");
            } else if (section == nullptr && item.value().is_object()) {
                WarnUnknownKeys(item.value(), key.c_str(), fields, fileName);
            }
        }
    }

    /** @brief 項目の値をJSONへ変換する */
    template <class Value>
    nlohmann::json ToJson(const Value& value) {
        if constexpr (std::is_same_v<Value, Vector3>) {
            return nlohmann::json::array({ value.x, value.y, value.z });
        } else if constexpr (std::is_same_v<Value, Vector4>) {
            return nlohmann::json::array({ value.x, value.y, value.z, value.w });
        } else {
            return nlohmann::json(value);
        }
    }
} // namespace jsonFieldDetail

/**
 * @brief 対応表のとおりにrootからdataへ値を読み込む
 * @note 型の合わない値は無視して元の値を残しログで知らせる
 */
template <class Data, std::size_t N>
void ReadJsonFields(const nlohmann::json& root, const JsonField<Data> (&fields)[N], Data& data) {
    if (!root.is_object()) {
        return;
    }
    for (const JsonField<Data>& field : fields) {
        const nlohmann::json* scope = &root;
        if (field.section != nullptr) {
            const auto section = root.find(field.section);
            if (section == root.end() || !section->is_object()) {
                continue;
            }
            scope = &*section;
        }
        const auto value = scope->find(field.key);
        if (value == scope->end()) {
            continue;
        }
        // nullは値を書いていないのと同じに扱う
        if (value->is_null()) {
            continue;
        }
        std::visit([&](const auto& member) {
            auto& target = data.*member;
            if (!jsonFieldDetail::Assign(target, *value)) {
                JsonFieldInfo::Warn(jsonFieldDetail::FieldPath(field) + " の値の型が違うので元の値のままにしました: " + value->dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
            } else if (field.range.IsSet()) {
                jsonFieldDetail::ClampToRange(target, field.range, jsonFieldDetail::FieldPath(field));
            }
        }, field.member);
    }
}

/** @brief 既定値で生成した設定へ対応表を適用して独立した値として返す */
template <class Data, std::size_t N>
Data ReadJsonFields(const nlohmann::json& root, const JsonField<Data> (&fields)[N]) {
    Data result;
    ReadJsonFields(root, fields, result);
    return result;
}

/**
 * @brief 1つの対応表で書き表せる設定ファイルを読む
 * @note 対応表に無いキーを書き間違いとして知らせ範囲を調整値エディタへ伝える
 *       対応表の外でも中身を読んでいるファイルには使わない
 */
template <class Data, std::size_t N>
Data LoadJsonFields(const char* path, const JsonField<Data> (&fields)[N]) {
    const std::string fileName = std::filesystem::path(path).filename().string();
    for (const JsonField<Data>& field : fields) {
        if (field.range.IsSet()) {
            JsonFieldInfo::SetRange(fileName, jsonFieldDetail::FieldPath(field), field.range);
        }
    }
    const nlohmann::json root = JsonHelper::Load(path);
    if (!root.is_object()) {
        JsonFieldInfo::Warn(std::string(path) + " が読めないので既定値を使います");
        return Data {};
    }
    jsonFieldDetail::WarnUnknownKeys(root, nullptr, fields, fileName);
    return ReadJsonFields(root, fields);
}

/** @brief 対応表のとおりにdataの値をrootへ書き出す（ReadJsonFieldsと対になる） */
template <class Data, std::size_t N>
void WriteJsonFields(nlohmann::json& root, const JsonField<Data> (&fields)[N], const Data& data) {
    if (!root.is_object()) {
        root = nlohmann::json::object();
    }
    for (const JsonField<Data>& field : fields) {
        nlohmann::json& scope = field.section != nullptr ? root[field.section] : root;
        std::visit([&](const auto& member) {
            scope[field.key] = jsonFieldDetail::ToJson(data.*member);
        }, field.member);
    }
}

} // namespace engine::game
