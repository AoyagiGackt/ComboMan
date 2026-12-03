/**
 * @file NeuralQLearner.h
 * @brief ニューラルネットで覚える Q 学習（段階2）
 * @note 表の代わりに小さなネットで、状態から操作ごとの Q 値を出す（似た状態で学んだ事を使い回せる）
 *       学びを安定させるために2つの工夫を入れる
 *       - 昔の体験を覚えておき、ばらばらに取り出して学び直す（続けて起きた体験ばかりで学ぶと偏るため）
 *       - 答え合わせ用のネットを別に持ち、時々だけ写す（自分の答えを追いかけて学びが揺れるのを防ぐ）
 *       好奇心もネットで測る、重みを決めたまま変えない乱数のネットの出力を、もう1つのネットに当てさせ、
 *       当てるのが下手な状態ほど、まだあまり来ていない状態とみなす
 */
#pragma once
#include "PlaytestLearner.h"
#include "TinyNetwork.h"

namespace engine::playtestAgent {

/** @brief ニューラルネットで覚える Q 学習 */
class NeuralQLearner : public PlaytestLearner {
public:
    /** @brief 決め事を受け取る */
    explicit NeuralQLearner(const AgentSettings& settings) : settings_(settings) {}
    /** @brief 記録に出す名前 */
    std::string Label() const override {
        return "Q学習（ニューラルネット）";
    }
    /** @brief 重みを乱数で作り直す */
    void Reset(size_t stateSize, size_t actionCount, std::mt19937& rng) override;
    /** @brief ネットの出す Q 値が一番大きい操作を返す */
    size_t BestAction(const std::vector<float>& state, std::mt19937& rng) override;
    /** @brief 好奇心のネットの当て外れの大きさから初めてらしさを返し、当てる練習をする */
    float Novelty(const std::vector<float>& state) override;
    /** @brief 体験を覚え、覚えた中からばらばらに取り出して学ぶ */
    void Learn(const AgentTransition& transition, std::mt19937& rng) override;
    /** @brief ネットを書き出す（覚えた体験は書かない） */
    void Save(std::ostream& out) const override;
    /** @brief ネットを読む */
    bool Load(std::istream& in) override;
    /** @brief ネットの大きさと学んだ回数を記録に足す */
    void AddMetrics(std::map<std::string, double>& metrics) const override;

private:
    AgentSettings settings_; ///< 決め事
    size_t stateSize_ = 0; ///< 状態の数
    size_t actionCount_ = 0; ///< 操作の数
    TinyNetwork online_; ///< 学んでいる Q 値のネット
    TinyNetwork target_; ///< 答え合わせ用の Q 値のネット（時々だけ online_ を写す）
    TinyNetwork curiosityTarget_; ///< 好奇心の当てる相手（乱数の重みのまま変えない）
    TinyNetwork curiosityPredictor_; ///< 好奇心の当てる側（相手の出力を当てる練習をする）
    std::vector<AgentTransition> memory_; ///< 覚えている体験（いっぱいになったら古い物から上書き）
    size_t memoryNext_ = 0; ///< 次に上書きする場所
    uint64_t updates_ = 0; ///< 学んだ回数
    float curiosityAverage_ = 0.0f; ///< 好奇心の当て外れのならした大きさ（0ならまだ測っていない）
};

} // namespace engine::playtestAgent
