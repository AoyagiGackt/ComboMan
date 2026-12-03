/**
 * @file QTableLearner.h
 * @brief 表で覚える Q 学習（段階1）
 * @note 状態の数1つずつを決まった段に分け、段の組み合わせを1つの行として、行ごとに操作の数だけ Q 値を持つ
 *       好奇心はその行に来た回数で決める（来た回数が少ないほど大きい）
 *       弱い所は、少しでも違う状態は別の行になり、似た状態で学んだ事を使い回せない事（段階2のネットで補う）
 */
#pragma once
#include "PlaytestLearner.h"
#include <unordered_map>

namespace engine::playtestAgent {

/** @brief 表で覚える Q 学習 */
class QTableLearner : public PlaytestLearner {
public:
    /** @brief 決め事を受け取る */
    explicit QTableLearner(const AgentSettings& settings) : settings_(settings) {}
    /** @brief 記録に出す名前 */
    std::string Label() const override {
        return "Q学習（表）";
    }
    /** @brief 空の表で作る */
    void Reset(size_t stateSize, size_t actionCount, std::mt19937& rng) override;
    /** @brief 表で一番 Q 値が大きい操作を返す */
    size_t BestAction(const std::vector<float>& state, std::mt19937& rng) override;
    /** @brief 来た回数から初めてらしさを返す */
    float Novelty(const std::vector<float>& state) override;
    /** @brief Q 値を、もらった報酬と次の状態の一番良い Q 値に少し寄せる */
    void Learn(const AgentTransition& transition, std::mt19937& rng) override;
    /** @brief 表を書き出す */
    void Save(std::ostream& out) const override;
    /** @brief 表を読む */
    bool Load(std::istream& in) override;
    /** @brief 表の大きさを記録に足す */
    void AddMetrics(std::map<std::string, double>& metrics) const override;

private:
    /** @brief 表の1行 */
    struct Row {
        std::vector<float> values; ///< 操作ごとの Q 値
        uint32_t visits = 0; ///< この行に来た回数
    };
    /** @brief 状態を段に分けて1つの番号にする */
    uint64_t KeyOf(const std::vector<float>& state) const;
    /** @brief 行を返す（無ければ0で作る） */
    Row& RowOf(uint64_t key);

    AgentSettings settings_; ///< 決め事
    size_t stateSize_ = 0; ///< 状態の数
    size_t actionCount_ = 0; ///< 操作の数
    std::unordered_map<uint64_t, Row> table_; ///< 状態の番号ごとの行
};

} // namespace engine::playtestAgent
