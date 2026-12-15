/**
 * @file JsonFieldInfo.cpp
 * @brief 設定JSONの項目の範囲を覚えておく仕組み（JsonFieldInfo）の実装
 */
#include "JsonFieldInfo.h"
#include "Logger.h"

namespace engine {
namespace {
/** @brief ファイルが違う同じ名前の項目と混ざらない鍵を作る */
std::string MakeKey(const std::string& fileName, const std::string& fieldPath) {
    return fileName + "|" + fieldPath;
}
} // namespace

/** @brief 同じ項目を覚え直した時は新しい範囲に置き換える */
void JsonFieldInfo::SetRange(const std::string& fileName, const std::string& fieldPath, const JsonRange& range) {
    sRanges[MakeKey(fileName, fieldPath)] = range;
}

/** @brief まだ読み込んでいないファイルの項目は範囲なしとして返す */
JsonRange JsonFieldInfo::FindRange(const std::string& fileName, const std::string& fieldPath) {
    const auto found = sRanges.find(MakeKey(fileName, fieldPath));
    return found != sRanges.end() ? found->second : JsonRange {};
}

/** @brief 対応表のヘッダーがログの仕組みを読み込まずに済むようここで受けて書く */
void JsonFieldInfo::Warn(const std::string& message) {
    Logger::LogWarning("[JSON] " + message);
}

} // namespace engine
