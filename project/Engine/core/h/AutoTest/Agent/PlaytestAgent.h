/**
 * @file PlaytestAgent.h
 * @brief AIプレイテストのまとめ役（報酬の計算、ランダムに選ぶ割合、学んだ中身の保存、記録に出す値）
 * @note 流れは判断のたびに次のとおり
 *       1. ゲームから今の状態の数の並びと、先へ進んだ度合い・試した物の数・不具合の数を受け取る
 *       2. 前の判断から今までにもらった報酬を計算する（初めての状態・新しく試せた物・新しい不具合・初めて進めた所）
 *       3. 前の判断の体験として学び方へ渡して学ぶ
 *       4. ある割合でランダムに、それ以外は学び方が一番良いと言う操作を選ぶ（割合は学ぶほど下げる）
 *       学び方はPlaytestLearnerの形で差し替える（表・ネット・常にランダム）
 */
#pragma once
#include "PlaytestLearner.h"
#include <chrono>
#include <filesystem>
#include <memory>

namespace engine::playtestAgent {

/** @brief 判断の時にゲームと自動テストから受け取る値（報酬の元） */
struct AgentSignals {
    float progress = 0.0f; ///< ステージの中で先へ進んだ度合い（0〜1）
    size_t coveredCount = 0; ///< これまでに試した物の数
    size_t issueCount = 0; ///< これまでに見つけた不具合の数
    size_t hotspotCount = 0; ///< 不具合の出やすい場所を初めて試した回数
};

/** @brief AIプレイテストのまとめ役 */
class PlaytestAgent {
public:
    /** @brief 学び方を破棄する */
    ~PlaytestAgent();
    /**
     * @brief 決め事と保存先を受け取る（まだ学び方は作らない、状態の数が分かる最初の判断で作る）
     * @param settings 手順の表のagent
     * @param modelPath 学んだ中身を続けて使うファイル（空なら保存しない）
     * @param startModelPath 始めに読むファイル（再生の時は記録した時の写してふだんはmodelPathと同じ）
     * @param saveOnFinish 終わった時にmodelPathへ書くか（再生の時は書かない）
     * @param seed AIが使う乱数の種
     */
    void Configure(const nlohmann::json& settings, const std::filesystem::path& modelPath,
        const std::filesystem::path& startModelPath, bool saveOnFinish, uint32_t seed);
    /** @brief 使える状態か（Configure済み） */
    bool IsConfigured() const {
        return configured_;
    }
    /**
     * @brief 次の操作を選ぶ
     * @param state 今の状態（空ならステージで遊んでいないので、学ばずにランダムに選ぶ）
     * @param actionCount 選べる操作の数
     * @param signals 報酬の元の値
     */
    size_t Decide(const std::vector<float>& state, size_t actionCount, const AgentSignals& signals);
    /** @brief 前の判断の体験を学ばずに捨てる（手順が変わった時、次の判断へ報酬がつながらないように） */
    void Cut();
    /** @brief 新しいステージに入った（初めて進んだ所の目安を戻す） */
    void NewEpisode();
    /**
     * @brief 終える（学んだ中身を保存して記録に出す値を足す）
     * @param metrics 比べる記録に足す値
     */
    void Finish(std::map<std::string, double>& metrics);
    /** @brief 記録に出す学び方の名前（AI（Q学習（表））など） */
    std::string MethodLabel() const;
    /** @brief 記録の 手法の設定 に出す説明 */
    std::string MethodNote() const;

private:
    /** @brief 状態の数に合わせて学び方を作り、続きのファイルがあれば読む */
    void CreateLearner(size_t stateSize, size_t actionCount);
    /** @brief 今のランダムに選ぶ割合 */
    float Exploration() const;

    AgentSettings settings_; ///< 決め事
    std::unique_ptr<PlaytestLearner> learner_; ///< 学び方（常にランダムの時は空）
    std::filesystem::path modelPath_; ///< 学んだ中身を続けて使うファイル
    std::filesystem::path startModelPath_; ///< 始めに読むファイル
    bool saveOnFinish_ = false; ///< 終わった時に保存するか
    bool configured_ = false; ///< Configure済みか
    bool loadedModel_ = false; ///< 続きのファイルを読めたか
    std::mt19937 rng_; ///< AIが使う乱数
    size_t stateSize_ = 0; ///< 状態の数（学び方を作った時の物）
    size_t actionCount_ = 0; ///< 操作の数（学び方を作った時の物）
    uint64_t startExperience_ = 0; ///< 始めた時までの判断の回数（前の回からの続き）
    uint64_t experience_ = 0; ///< 今までの判断の回数（前の回からの続き、ランダムに選ぶ割合を決める）
    bool hasPending_ = false; ///< 前の判断の体験を持っているか
    std::vector<float> pendingState_; ///< 前の判断の状態
    size_t pendingAction_ = 0; ///< 前の判断で選んだ操作
    AgentSignals pendingSignals_; ///< 前の判断の時の報酬の元の値
    float bestProgress_ = 0.0f; ///< このステージで一番進んだ度合い
    uint64_t decisions_ = 0; ///< この回の判断の回数
    uint64_t learnedDecisions_ = 0; ///< この回で学んだ回数
    uint64_t randomDecisions_ = 0; ///< この回でランダムに選んだ回数
    double decideSeconds_ = 0.0; ///< この回の判断にかかった時間の合計
    double learnSeconds_ = 0.0; ///< この回の学びにかかった時間の合計
    double rewardTotal_ = 0.0; ///< この回の報酬の合計
    double noveltyRewardTotal_ = 0.0; ///< 初めての状態の報酬の合計
    double coverageRewardTotal_ = 0.0; ///< 新しく試せた物の報酬の合計
    double hotspotRewardTotal_ = 0.0; ///< 不具合の出やすい場所を試して得た報酬の合計
    double issueRewardTotal_ = 0.0; ///< 新しい不具合の報酬の合計
    double progressRewardTotal_ = 0.0; ///< 初めて進めた所の報酬の合計
};

} // namespace engine::playtestAgent
