/**
 * @file RandomSeed.cpp
 * @brief 乱数の種をまとめて配る仕組みを実装するファイル
 */
#include "RandomSeed.h"
#include <random>

namespace engine {

namespace {
constexpr uint64_t kGoldenGamma = 0x9E3779B97F4A7C15ull; // 番号ごとに種をばらけさせる足し幅（黄金比から作った奇数）
constexpr uint64_t kMixMultiplier1 = 0xBF58476D1CE4E5B9ull; // 混ぜる時の掛け数1
constexpr uint64_t kMixMultiplier2 = 0x94D049BB133111EBull; // 混ぜる時の掛け数2
constexpr int kMixShift1 = 30; // 混ぜる時のずらし幅1
constexpr int kMixShift2 = 27; // 混ぜる時のずらし幅2
constexpr int kMixShift3 = 31; // 混ぜる時のずらし幅3

/** @brief 64ビットの値をよく混ぜる（連番をそのまま種にすると隣どうしの乱数が似るので、近い番号から似ていない種を作る） */
uint64_t Mix(uint64_t value) {
    value = (value ^ (value >> kMixShift1)) * kMixMultiplier1;
    value = (value ^ (value >> kMixShift2)) * kMixMultiplier2;
    return value ^ (value >> kMixShift3);
}
} // namespace

/** @brief 種の状態の置き場を返す */
RandomSeed& RandomSeed::Instance() {
    static RandomSeed sInstance;
    return sInstance;
}

/** @brief 元の種を決め配った数を数え直す */
void RandomSeed::SetBase(uint32_t base) {
    Instance().base_ = base;
    Instance().counter_ = 0;
}

/** @brief 元の種が決まっているか */
bool RandomSeed::IsFixed() {
    return Instance().base_ != 0;
}

/** @brief 決めた元の種 */
uint32_t RandomSeed::GetBase() {
    return Instance().base_;
}

/** @brief 乱数1つぶんの種を返す */
uint32_t RandomSeed::Next() {
    const uint32_t base = Instance().base_;
    if (base == 0) {
        return std::random_device {}();
    }
    // 呼ばれた順番を種に混ぜるので、同じ順に作られた乱数は毎回同じ種になる
    const uint64_t index = Instance().counter_.fetch_add(1);
    return static_cast<uint32_t>(Mix(static_cast<uint64_t>(base) + (index + 1) * kGoldenGamma));
}

} // namespace engine
