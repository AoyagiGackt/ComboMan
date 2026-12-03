/**
 * @file LoadTrace.h
 * @brief 更新中に行った読み込みの名前とかかった時間を記録する（自動テストの重い更新の見張りが、何が重かったかを報告に書くのに使う）
 * @note ふだんは記録しない、SetEnabled(true) の間だけ Scope が書き足す
 */
#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace engine::loadTrace {

/** @brief 終わった読み込み1件の記録 */
struct Entry {
    const char* kind = ""; ///< 種類（文字列リテラル）
    std::string name; ///< 読み込んだ物の名前
    double milliseconds = 0.0; ///< かかったミリ秒
};

/** @brief 記録するかを決める */
void SetEnabled(bool enabled);
/** @brief 記録しているか */
bool IsEnabled();
/** @brief 覚えている記録を消し、測っている途中の区間はこの後の記録に入れない */
void Clear();
/** @brief Clear してから覚えた記録の写し */
std::vector<Entry> Entries();

/** @brief 作ってから壊れるまでの時間を、読み込み1件として記録する（記録していない時は何もしない） */
class Scope {
public:
    /** @brief 種類と名前を受け取って測り始める */
    Scope(const char* kind, std::string_view name);
    /** @brief 種類とワイド文字列の名前を受け取って測り始める（記録している時だけ名前を変換する） */
    Scope(const char* kind, const std::wstring& name);
    /** @brief かかった時間を記録に足す */
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

private:
    std::uint64_t generation_ = 0; ///< 測り始めた時の記録の期間の番号
    std::optional<Entry> entry_; ///< 記録している時だけ持つ記録
    std::chrono::steady_clock::time_point start_ {}; ///< 測り始めた時刻
};

} // namespace engine::loadTrace
