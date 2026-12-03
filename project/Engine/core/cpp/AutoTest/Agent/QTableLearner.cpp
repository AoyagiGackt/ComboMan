/**
 * @file QTableLearner.cpp
 * @brief 表で覚える Q 学習の計算
 */
#include "QTableLearner.h"
#include "AgentBinaryIo.h"
#include <algorithm>
#include <cmath>

namespace engine::playtestAgent {
namespace {
constexpr uint64_t kHashOffset = 14695981039346656037ull; // 段の並びを番号にする計算の始めの値
constexpr uint64_t kHashPrime = 1099511628211ull; // 段の並びを番号にする計算で掛ける数
constexpr uint32_t kTableMagic = 0x42415451u; // 表の書き出しの始めの印
constexpr float kFeatureLow = -1.0f; // 状態の数の下端
constexpr float kFeatureSpan = 2.0f; // 状態の数の下端から上端までの幅
constexpr size_t kBytesPerKey = sizeof(uint64_t) + sizeof(uint32_t); // 1行の番号と来た回数の大きさ
} // namespace

/** @brief 空の表で作る */
void QTableLearner::Reset(size_t stateSize, size_t actionCount, std::mt19937&) {
    stateSize_ = stateSize;
    actionCount_ = actionCount;
    table_.clear();
}

/** @brief 状態を段に分けて1つの番号にする */
uint64_t QTableLearner::KeyOf(const std::vector<float>& state) const {
    const int bins = (std::max)(1, settings_.binsPerFeature);
    uint64_t hash = kHashOffset;
    for (const float value : state) {
        const float unit = (std::clamp(value, kFeatureLow, kFeatureLow + kFeatureSpan) - kFeatureLow) / kFeatureSpan;
        const int bin = (std::min)(bins - 1, static_cast<int>(unit * static_cast<float>(bins)));
        hash = (hash ^ static_cast<uint64_t>(bin)) * kHashPrime;
    }
    return hash;
}

/** @brief 行を返す */
QTableLearner::Row& QTableLearner::RowOf(uint64_t key) {
    Row& row = table_[key];
    if (row.values.size() != actionCount_) {
        row.values.assign(actionCount_, 0.0f);
    }
    return row;
}

/** @brief 表で一番 Q 値が大きい操作を返す */
size_t QTableLearner::BestAction(const std::vector<float>& state, std::mt19937& rng) {
    const auto found = table_.find(KeyOf(state));
    // 一度も来ていない状態は、どの操作も同じ良さとして選ぶ
    if (found == table_.end() || found->second.values.size() != actionCount_) {
        return std::uniform_int_distribution<size_t>(0, actionCount_ - 1)(rng);
    }
    const std::vector<float>& values = found->second.values;
    const float best = *std::max_element(values.begin(), values.end());
    std::vector<size_t> ties;
    for (size_t i = 0; i < values.size(); ++i) {
        if (values[i] == best) {
            ties.push_back(i);
        }
    }
    return ties[std::uniform_int_distribution<size_t>(0, ties.size() - 1)(rng)];
}

/** @brief 来た回数から初めてらしさを返す（1回目は1、4回目は半分、のように来るほど小さくなる） */
float QTableLearner::Novelty(const std::vector<float>& state) {
    Row& row = RowOf(KeyOf(state));
    ++row.visits;
    return 1.0f / std::sqrt(static_cast<float>(row.visits));
}

/** @brief Q 値を、もらった報酬と次の状態の一番良い Q 値に少し寄せる */
void QTableLearner::Learn(const AgentTransition& transition, std::mt19937&) {
    const Row& next = RowOf(KeyOf(transition.nextState));
    const float nextBest = *std::max_element(next.values.begin(), next.values.end());
    Row& row = RowOf(KeyOf(transition.state));
    float& value = row.values[transition.action];
    const float target = transition.reward + settings_.discount * nextBest;
    value += settings_.tableLearningRate * (target - value);
}

/** @brief 表を書き出す */
void QTableLearner::Save(std::ostream& out) const {
    WriteValue(out, kTableMagic);
    WriteValue(out, static_cast<uint64_t>(stateSize_));
    WriteValue(out, static_cast<uint64_t>(actionCount_));
    WriteValue(out, static_cast<int32_t>(settings_.binsPerFeature));
    WriteValue(out, static_cast<uint64_t>(table_.size()));
    for (const auto& [key, row] : table_) {
        WriteValue(out, key);
        WriteValue(out, row.visits);
        WriteFloats(out, row.values);
    }
}

/** @brief 表を読む */
bool QTableLearner::Load(std::istream& in) {
    uint32_t magic = 0;
    uint64_t stateSize = 0, actionCount = 0, rows = 0;
    int32_t bins = 0;
    if (!ReadValue(in, magic) || magic != kTableMagic || !ReadValue(in, stateSize) || !ReadValue(in, actionCount)
        || !ReadValue(in, bins) || !ReadValue(in, rows)) {
        return false;
    }
    // 状態や操作の数か段の分け方が変わったら、前の表は意味が違うので使わない
    if (stateSize != stateSize_ || actionCount != actionCount_ || bins != settings_.binsPerFeature) {
        return false;
    }
    std::unordered_map<uint64_t, Row> loaded;
    loaded.reserve(static_cast<size_t>(rows));
    for (uint64_t i = 0; i < rows; ++i) {
        uint64_t key = 0;
        Row row;
        if (!ReadValue(in, key) || !ReadValue(in, row.visits) || !ReadFloats(in, row.values, actionCount_)) {
            return false;
        }
        loaded.emplace(key, std::move(row));
    }
    table_ = std::move(loaded);
    return true;
}

/** @brief 表の大きさを記録に足す */
void QTableLearner::AddMetrics(std::map<std::string, double>& metrics) const {
    metrics["AI_表の行数"] = static_cast<double>(table_.size());
    metrics["AI_表のバイト数"] = static_cast<double>(table_.size() * (kBytesPerKey + actionCount_ * sizeof(float)));
}

} // namespace engine::playtestAgent
