/**
 * @file JsonFieldInfo.h
 * @brief 設定JSONの項目の範囲を調整値エディタへ伝え読み込みの問題を知らせる仕組みの宣言
 */
#pragma once
#include <string>
#include <unordered_map>

namespace engine {

/** @brief 数値の項目が取ってよい範囲（minとmaxが同じなら範囲なし） */
struct JsonRange {
    float min = 0.0f; ///< 下限
    float max = 0.0f; ///< 上限
    /** @brief 範囲が決めてあるか */
    constexpr bool IsSet() const {
        return min < max;
    }
};

/**
 * @brief ゲーム側の対応表に書いた範囲をゲームを知らない調整値エディタから引けるように覚えておく
 * @note メインのスレッドから使う
 */
class JsonFieldInfo {
public:
    /**
     * @brief 項目の範囲を覚える
     * @param fileName フォルダを除いたファイル名
     * @param fieldPath 節と項目を点でつないだ名前（例: collide.minSpeed）
     */
    static void SetRange(const std::string& fileName, const std::string& fieldPath, const JsonRange& range);
    /** @brief 項目の範囲を引く（覚えていなければ範囲なし） */
    static JsonRange FindRange(const std::string& fileName, const std::string& fieldPath);
    /** @brief 設定ファイルの書き間違いをログで知らせる */
    static void Warn(const std::string& message);

private:
    /** @brief ファイル名と項目の名前をつないだ鍵ごとの範囲 */
    static inline std::unordered_map<std::string, JsonRange> sRanges;
};

} // namespace engine
