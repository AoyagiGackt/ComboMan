/**
 * @file PlaytestLearner.h
 * @brief AIプレイテストの学び方の共通の形（表のQ学習とニューラルネットのQ学習を差し替えられるように）
 * @note 学び方はゲームの中身を知らない、渡されるのは状態の数の並びと操作の番号と報酬だけ
 */
#pragma once
#include "json.hpp"
#include <cstdint>
#include <istream>
#include <map>
#include <ostream>
#include <random>
#include <string>
#include <vector>

namespace engine::playtestAgent {

/** @brief 学び方と報酬の決め事（手順の表のagentで上書きできる） */
struct AgentSettings {
    std::string learner = "qtable"; ///< 学び方（qtable・network・random）
    float noveltyReward = 0.3f; ///< 初めての状態に来た時の報酬の最大
    float coverageReward = 1.0f; ///< 新しい技や部屋などを1つ試せた時の報酬
    float hotspotReward = 0.5f; ///< 不具合の出やすい場所を新しく1つ試せた時の報酬
    float issueReward = 3.0f; ///< 監視が新しい不具合を1件見つけた時の報酬
    float progressReward = 2.0f; ///< ステージの左端から右端まで進んだ時の報酬（初めて進んだ所だけ）
    float discount = 0.9f; ///< 先の報酬をどれだけ割り引くか（1回の判断ごと）
    float tableLearningRate = 0.2f; ///< 表のQ値を一度に直す割合
    float networkLearningRate = 0.001f; ///< ネットの重みを一度に直す大きさ
    float explorationStart = 1.0f; ///< 学び始めにランダムに選ぶ割合
    float explorationEnd = 0.1f; ///< 十分に学んだ後もランダムに選ぶ割合
    int explorationDecayDecisions = 20000; ///< ランダムに選ぶ割合を下げきるまでの判断の回数（前の回からの続き）
    int binsPerFeature = 6; ///< 表のQ学習で、状態の数1つを何段に分けるか（-1〜1を等分）
    int hiddenUnits = 64; ///< ネットの隠れ層の大きさ
    int batchSize = 32; ///< ネットを一度に学ぶ体験の数
    int replayCapacity = 20000; ///< ネットの学び直しに覚えておく体験の数
    int targetSyncInterval = 500; ///< 答え合わせ用のネットに写す間隔（学んだ回数）
    int curiosityHidden = 32; ///< 好奇心のネットの隠れ層の大きさ
    int curiosityFeatures = 16; ///< 好奇心のネットの出力の数
    float curiosityLearningRate = 0.001f; ///< 好奇心のネットを一度に直す大きさ
    float curiosityRatioCap = 3.0f; ///< 好奇心のずれを平均の何倍まで数えるか

    /** @brief 手順の表のagentから読む（書いていない物は今の値のまま） */
    void Load(const nlohmann::json& json);
};

/** @brief 1回の判断から次の判断までの体験 */
struct AgentTransition {
    std::vector<float> state; ///< 判断した時の状態
    size_t action = 0; ///< 選んだ操作
    float reward = 0.0f; ///< 次の判断までにもらった報酬
    std::vector<float> nextState; ///< 次の判断の時の状態
};

/** @brief 学び方の共通の形 */
class PlaytestLearner {
public:
    /** @brief 学び方を破棄する */
    virtual ~PlaytestLearner() = default;
    /** @brief 記録に出す名前 */
    virtual std::string Label() const = 0;
    /** @brief 状態の数と操作の数に合わせて、何も学んでいない状態で作る */
    virtual void Reset(size_t stateSize, size_t actionCount, std::mt19937& rng) = 0;
    /** @brief 一番良さそうな操作を返す（同じ良さなら乱数で選ぶ） */
    virtual size_t BestAction(const std::vector<float>& state, std::mt19937& rng) = 0;
    /**
     * @brief 状態がどれだけ初めてらしいかを0〜1で返して来たことを覚える
     * @note 判断のたびに1回だけ呼ぶ（呼ぶと覚えるので、同じ状態でも2回目は小さくなる）
     */
    virtual float Novelty(const std::vector<float>& state) = 0;
    /** @brief 体験1つから学ぶ */
    virtual void Learn(const AgentTransition& transition, std::mt19937& rng) = 0;
    /** @brief 学んだ中身を書き出す */
    virtual void Save(std::ostream& out) const = 0;
    /** @brief 学んだ中身を読む（形が違えばfalse） */
    virtual bool Load(std::istream& in) = 0;
    /** @brief 比べる記録に出す学び方ごとの値を足す */
    virtual void AddMetrics(std::map<std::string, double>& metrics) const = 0;
};

} // namespace engine::playtestAgent
