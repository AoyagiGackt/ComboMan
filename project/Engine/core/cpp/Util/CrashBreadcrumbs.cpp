/**
 * @file CrashBreadcrumbs.cpp
 * @brief 直前の出来事の記録（固定の箱を輪のように使い回す）を実装するファイル
 */
#include "CrashBreadcrumbs.h"
#include <algorithm>

namespace engine {
namespace {
/** @brief 終端付きで入る分だけ文字をコピーする */
template <size_t N>
void CopyTruncated(char (&destination)[N], std::string_view source) {
    const size_t length = (std::min)(source.size(), N - 1);
    std::copy_n(source.data(), length, destination);
    destination[length] = '\0';
}
} // namespace

/** @brief 記録の置き場を返す */
CrashBreadcrumbs& CrashBreadcrumbs::Instance() {
    static CrashBreadcrumbs sInstance;
    return sInstance;
}

/** @brief 出来事を1件記録する */
void CrashBreadcrumbs::Add(std::string_view category, std::string_view text) {
    CrashBreadcrumbs& self = Instance();
    // 通し番号を先に取り、その番号の箱へ書く（古い記録は輪のように上書きされる）
    const uint64_t index = self.count_.fetch_add(1, std::memory_order_relaxed);
    Entry& entry = self.entries_[index % kCapacity];
    entry.frame = self.frame_.load(std::memory_order_relaxed);
    CopyTruncated(entry.category, category);
    CopyTruncated(entry.text, text);
}

/** @brief フレームを1つ進める */
void CrashBreadcrumbs::NextFrame() {
    Instance().frame_.fetch_add(1, std::memory_order_relaxed);
}

/** @brief 今のフレーム番号を返す */
uint64_t CrashBreadcrumbs::Frame() {
    return Instance().frame_.load(std::memory_order_relaxed);
}

/** @brief これまでに記録した件数を返す */
uint64_t CrashBreadcrumbs::Count() {
    return Instance().count_.load(std::memory_order_relaxed);
}

/** @brief 通し番号 index の記録を返す */
const CrashBreadcrumbs::Entry& CrashBreadcrumbs::At(uint64_t index) {
    return Instance().entries_[index % kCapacity];
}

} // namespace engine
