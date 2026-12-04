/**
 * @file TextDrawLog.cpp
 * @brief 画面に描いた文字の位置と色の記録
 */
#include "TextDrawLog.h"

namespace engine::graphics::textDrawLog {
namespace {
constexpr size_t kMaxEntries = 512; // 1画面で覚える文字列の上限（文字の多い画面でも調べる時間が延びすぎないように）

/** @brief 記録の置き場 */
struct Store {
    bool enabled = false; ///< 記録しているか
    std::vector<Panel> panels; ///< 覚えた板
    std::vector<Entry> entries; ///< 覚えた文字列
};

/** @brief 記録の置き場（最初に使う時に作る） */
Store& Get() {
    static Store sStore;
    return sStore;
}
} // namespace

/** @brief 記録するかを決める */
void SetEnabled(bool enabled) {
    Get().enabled = enabled;
    if (!enabled) {
        Clear();
    }
}

/** @brief 記録しているか */
bool IsEnabled() {
    return Get().enabled;
}

/** @brief 覚えている文字と板を消す */
void Clear() {
    Get().entries.clear();
    Get().panels.clear();
}

/** @brief 描いた板を1枚覚える */
void RecordPanel(const Panel& panel) {
    if (Get().enabled) {
        Get().panels.push_back(panel);
    }
}

/** @brief Clear してから覚えた板の一覧 */
const std::vector<Panel>& Panels() {
    return Get().panels;
}

/** @brief 描いた文字列を1つ覚える */
void Record(Entry entry) {
    Store& store = Get();
    if (!store.enabled || store.entries.size() >= kMaxEntries || entry.text.empty()) {
        return;
    }
    store.entries.push_back(std::move(entry));
}

/** @brief Clear してから覚えた文字の一覧 */
const std::vector<Entry>& Entries() {
    return Get().entries;
}

} // namespace engine::graphics::textDrawLog
