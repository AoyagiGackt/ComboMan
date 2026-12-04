/**
 * @file LoadTrace.cpp
 * @brief 更新中に行った読み込みの記録の実装、別のスレッドの読み込みも mutex で守って記録する
 */
#include "LoadTrace.h"
#include "StringUtility.h"
#include <atomic>
#include <cstddef>
#include <mutex>
#include <utility>

namespace engine {
namespace {
constexpr std::size_t kMaxEntries = 256; // 1回の更新で覚える記録の上限
constexpr std::uint64_t kEnabledBit = 1; // 記録している期間を表す一番下のビット
constexpr std::uint64_t kGenerationStep = 2; // 記録しているかを変えずに次の期間へ進める増分
} // namespace

/** @brief 記録の置き場を返す */
LoadTrace& LoadTrace::Instance() {
    static LoadTrace sInstance;
    return sInstance;
}

/** @brief 記録するかを決める */
void LoadTrace::SetEnabled(bool enabled) {
    LoadTrace& self = Instance();
    std::scoped_lock lock(self.mutex_);
    if (enabled == IsEnabled()) {
        return;
    }
    if (enabled) {
        self.entries_.reserve(kMaxEntries);
    }
    ++self.generation_;
}

/** @brief 記録しているか */
bool LoadTrace::IsEnabled() {
    return (Instance().generation_.load() & kEnabledBit) != 0;
}

/** @brief 覚えている記録を消し、測っている途中の区間はこの後の記録に入れない */
void LoadTrace::Clear() {
    LoadTrace& self = Instance();
    std::scoped_lock lock(self.mutex_);
    self.generation_ += kGenerationStep;
    self.entries_.clear();
}

/** @brief Clear してから覚えた記録の写し */
std::vector<LoadTrace::Entry> LoadTrace::Entries() {
    LoadTrace& self = Instance();
    std::scoped_lock lock(self.mutex_);
    return self.entries_;
}

/** @brief 種類と名前を受け取って測り始める */
LoadTrace::Scope::Scope(const char* kind, std::string_view name) : generation_(Instance().generation_.load()) {
    if ((generation_ & kEnabledBit) != 0) {
        entry_.emplace(Entry { kind, std::string(name), 0.0 });
        start_ = std::chrono::steady_clock::now();
    }
}

/** @brief 種類とワイド文字列の名前を受け取って測り始める（記録している時だけ名前を変換する） */
LoadTrace::Scope::Scope(const char* kind, const std::wstring& name) : generation_(Instance().generation_.load()) {
    if ((generation_ & kEnabledBit) != 0) {
        entry_.emplace(Entry { kind, StringUtility::ConvertString(name), 0.0 });
        start_ = std::chrono::steady_clock::now();
    }
}

/** @brief かかった時間を記録に足す（測っている間に期間が変わっていたら足さない） */
LoadTrace::Scope::~Scope() {
    if (!entry_) {
        return;
    }
    entry_->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
    LoadTrace& self = Instance();
    std::scoped_lock lock(self.mutex_);
    if (generation_ == self.generation_.load() && self.entries_.size() < kMaxEntries) {
        self.entries_.push_back(std::move(*entry_));
    }
}

} // namespace engine
