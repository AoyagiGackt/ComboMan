/**
 * @file LoadTrace.cpp
 * @brief 更新中に行った読み込みの記録（loadTrace）の実装、別のスレッドの読み込みも mutex で守って記録する
 */
#include "LoadTrace.h"
#include "StringUtility.h"
#include <atomic>
#include <cstddef>
#include <mutex>
#include <utility>

namespace engine::loadTrace {
namespace {
constexpr std::size_t kMaxEntries = 256; // 1回の更新で覚える記録の上限
constexpr std::uint64_t kEnabledBit = 1; // 記録している期間を表す一番下のビット
constexpr std::uint64_t kGenerationStep = 2; // 記録しているかを変えずに次の期間へ進める増分
std::atomic<std::uint64_t> sGeneration {}; // 記録の期間の番号（奇数の間は記録している）
std::mutex sMutex; // 期間の切り替えと記録の一覧を守る
std::vector<Entry> sEntries; // 今の期間に終わった読み込みの一覧
} // namespace

/** @brief 記録するかを決める */
void SetEnabled(bool enabled) {
    std::scoped_lock lock(sMutex);
    if (enabled == IsEnabled()) {
        return;
    }
    if (enabled) {
        sEntries.reserve(kMaxEntries);
    }
    ++sGeneration;
}

/** @brief 記録しているか */
bool IsEnabled() {
    return (sGeneration.load() & kEnabledBit) != 0;
}

/** @brief 覚えている記録を消し、測っている途中の区間はこの後の記録に入れない */
void Clear() {
    std::scoped_lock lock(sMutex);
    sGeneration += kGenerationStep;
    sEntries.clear();
}

/** @brief Clear してから覚えた記録の写し */
std::vector<Entry> Entries() {
    std::scoped_lock lock(sMutex);
    return sEntries;
}

/** @brief 種類と名前を受け取って測り始める */
Scope::Scope(const char* kind, std::string_view name) : generation_(sGeneration.load()) {
    if ((generation_ & kEnabledBit) != 0) {
        entry_.emplace(Entry { kind, std::string(name), 0.0 });
        start_ = std::chrono::steady_clock::now();
    }
}

/** @brief 種類とワイド文字列の名前を受け取って測り始める（記録している時だけ名前を変換する） */
Scope::Scope(const char* kind, const std::wstring& name) : generation_(sGeneration.load()) {
    if ((generation_ & kEnabledBit) != 0) {
        entry_.emplace(Entry { kind, StringUtility::ConvertString(name), 0.0 });
        start_ = std::chrono::steady_clock::now();
    }
}

/** @brief かかった時間を記録に足す（測っている間に期間が変わっていたら足さない） */
Scope::~Scope() {
    if (!entry_) {
        return;
    }
    entry_->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
    std::scoped_lock lock(sMutex);
    if (generation_ == sGeneration.load() && sEntries.size() < kMaxEntries) {
        sEntries.push_back(std::move(*entry_));
    }
}

} // namespace engine::loadTrace
