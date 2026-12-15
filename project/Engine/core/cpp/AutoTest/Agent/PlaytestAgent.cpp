/**
 * @file PlaytestAgent.cpp
 * @brief AIプレイテストのまとめ役の処理
 */
#include "PlaytestAgent.h"
#include "AgentBinaryIo.h"
#include "Logger.h"
#include "NeuralQLearner.h"
#include "QTableLearner.h"
#include <algorithm>
#include <fstream>

namespace engine::playtestAgent {
namespace {
using Clock = std::chrono::steady_clock;
constexpr uint32_t kModelMagic = 0x47415450u; // 学んだ中身のファイルの始めの印
constexpr uint32_t kModelVersion = 1; // 学んだ中身のファイルの形の版
constexpr const char* kQTableName = "qtable"; // 表のQ学習の名前
constexpr const char* kNetworkName = "network"; // ネットのQ学習の名前
constexpr const char* kRandomName = "random"; // 常にランダムの名前
constexpr double kMillisecondsPerSecond = 1000.0; // 1秒のミリ秒
constexpr const char* kTemporarySuffix = ".tmp"; // 書き終えるまでの仮のファイルの後ろに付ける文字

/** @brief 経過した秒数 */
double SecondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}
} // namespace

/** @brief 手順の表のagentから読む */
void AgentSettings::Load(const nlohmann::json& json) {
    if (!json.is_object()) {
        return;
    }
    learner = json.value("learner", learner);
    noveltyReward = json.value("noveltyReward", noveltyReward);
    coverageReward = json.value("coverageReward", coverageReward);
    hotspotReward = json.value("hotspotReward", hotspotReward);
    issueReward = json.value("issueReward", issueReward);
    progressReward = json.value("progressReward", progressReward);
    discount = json.value("discount", discount);
    tableLearningRate = json.value("tableLearningRate", tableLearningRate);
    networkLearningRate = json.value("networkLearningRate", networkLearningRate);
    explorationStart = json.value("explorationStart", explorationStart);
    explorationEnd = json.value("explorationEnd", explorationEnd);
    explorationDecayDecisions = json.value("explorationDecayDecisions", explorationDecayDecisions);
    binsPerFeature = json.value("binsPerFeature", binsPerFeature);
    hiddenUnits = json.value("hiddenUnits", hiddenUnits);
    batchSize = json.value("batchSize", batchSize);
    replayCapacity = json.value("replayCapacity", replayCapacity);
    targetSyncInterval = json.value("targetSyncInterval", targetSyncInterval);
    curiosityHidden = json.value("curiosityHidden", curiosityHidden);
    curiosityFeatures = json.value("curiosityFeatures", curiosityFeatures);
    curiosityLearningRate = json.value("curiosityLearningRate", curiosityLearningRate);
    curiosityRatioCap = json.value("curiosityRatioCap", curiosityRatioCap);
}

/** @brief 学び方を破棄する */
PlaytestAgent::~PlaytestAgent() = default;

/** @brief 決め事と保存先を受け取る */
void PlaytestAgent::Configure(const nlohmann::json& settings, const std::filesystem::path& modelPath,
    const std::filesystem::path& startModelPath, bool saveOnFinish, uint32_t seed) {
    settings_ = AgentSettings {};
    settings_.Load(settings);
    modelPath_ = modelPath;
    startModelPath_ = startModelPath;
    saveOnFinish_ = saveOnFinish;
    rng_.seed(seed);
    learner_.reset();
    stateSize_ = 0;
    actionCount_ = 0;
    configured_ = true;
}

/** @brief 状態の数に合わせて学び方を作り、続きのファイルがあれば読む */
void PlaytestAgent::CreateLearner(size_t stateSize, size_t actionCount) {
    stateSize_ = stateSize;
    actionCount_ = actionCount;
    experience_ = 0;
    loadedModel_ = false;
    if (settings_.learner == kNetworkName) {
        learner_ = std::make_unique<NeuralQLearner>(settings_);
    } else if (settings_.learner == kRandomName) {
        learner_.reset();
        return;
    } else {
        learner_ = std::make_unique<QTableLearner>(settings_);
    }
    learner_->Reset(stateSize, actionCount, rng_);
    if (startModelPath_.empty()) {
        return;
    }
    std::ifstream in(startModelPath_, std::ios::binary);
    if (!in) {
        Logger::LogInfo("[AI] 前に学んだ中身が無いので、何も知らない所から始めます");
        return;
    }
    uint32_t magic = 0, version = 0;
    uint64_t savedStates = 0, savedActions = 0, experience = 0;
    const bool headerOk = ReadValue(in, magic) && magic == kModelMagic && ReadValue(in, version) && version == kModelVersion
        && ReadValue(in, savedStates) && ReadValue(in, savedActions) && ReadValue(in, experience)
        && savedStates == stateSize && savedActions == actionCount;
    if (headerOk && learner_->Load(in)) {
        experience_ = experience;
        loadedModel_ = true;
        Logger::LogInfo("[AI] 前に学んだ中身から続けます（これまでの判断 " + std::to_string(experience) + " 回）");
        return;
    }
    // 形が合わない時は、途中まで読んだ物が混ざらないよう作り直す
    learner_->Reset(stateSize, actionCount, rng_);
    Logger::LogWarning("[AI] 前に学んだ中身の形が今と合わないので、何も知らない所から始めます");
}

/** @brief 今のランダムに選ぶ割合 */
float PlaytestAgent::Exploration() const {
    if (!learner_) {
        return 1.0f;
    }
    const float decay = static_cast<float>((std::max)(1, settings_.explorationDecayDecisions));
    const float t = (std::min)(1.0f, static_cast<float>(experience_) / decay);
    return settings_.explorationStart + (settings_.explorationEnd - settings_.explorationStart) * t;
}

/** @brief 次の操作を選ぶ */
size_t PlaytestAgent::Decide(const std::vector<float>& state, size_t actionCount, const AgentSignals& signals) {
    const Clock::time_point start = Clock::now();
    ++decisions_;
    std::uniform_int_distribution<size_t> anyAction(0, actionCount - 1);
    // ステージで遊んでいない時は学ばない（状態が無いので体験にならない）
    if (state.empty()) {
        Cut();
        ++randomDecisions_;
        decideSeconds_ += SecondsSince(start);
        return anyAction(rng_);
    }
    if (stateSize_ == 0) {
        CreateLearner(state.size(), actionCount);
        startExperience_ = experience_;
    }
    // 状態や操作の数が途中で変わったら、その体験は使えないので学ばずにランダムに選ぶ
    if (state.size() != stateSize_ || actionCount != actionCount_) {
        Cut();
        ++randomDecisions_;
        decideSeconds_ += SecondsSince(start);
        return anyAction(rng_);
    }
    // 前の判断から今までの報酬を計算して学ぶ
    const float novelty = learner_ ? learner_->Novelty(state) : 0.0f;
    if (hasPending_) {
        const float noveltyPart = settings_.noveltyReward * novelty;
        const float coveragePart = settings_.coverageReward * static_cast<float>(signals.coveredCount - (std::min)(signals.coveredCount, pendingSignals_.coveredCount));
        const float hotspotPart = settings_.hotspotReward * static_cast<float>(signals.hotspotCount - (std::min)(signals.hotspotCount, pendingSignals_.hotspotCount));
        const float issuePart = settings_.issueReward * static_cast<float>(signals.issueCount - (std::min)(signals.issueCount, pendingSignals_.issueCount));
        const float progressPart = settings_.progressReward * (std::max)(0.0f, signals.progress - bestProgress_);
        const float reward = noveltyPart + coveragePart + hotspotPart + issuePart + progressPart;
        noveltyRewardTotal_ += noveltyPart;
        coverageRewardTotal_ += coveragePart;
        hotspotRewardTotal_ += hotspotPart;
        issueRewardTotal_ += issuePart;
        progressRewardTotal_ += progressPart;
        rewardTotal_ += reward;
        if (learner_) {
            const Clock::time_point learnStart = Clock::now();
            learner_->Learn({ pendingState_, pendingAction_, reward, state }, rng_);
            learnSeconds_ += SecondsSince(learnStart);
            ++learnedDecisions_;
        }
    }
    bestProgress_ = (std::max)(bestProgress_, signals.progress);
    // ある割合でランダムに選び、それ以外は学んだ中で一番良さそうな操作を選ぶ
    size_t action = 0;
    if (!learner_ || std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_) < Exploration()) {
        action = anyAction(rng_);
        ++randomDecisions_;
    } else {
        action = learner_->BestAction(state, rng_);
    }
    ++experience_;
    hasPending_ = true;
    pendingState_ = state;
    pendingAction_ = action;
    pendingSignals_ = signals;
    decideSeconds_ += SecondsSince(start);
    return action;
}

/** @brief 前の判断の体験を学ばずに捨てる */
void PlaytestAgent::Cut() {
    hasPending_ = false;
}

/** @brief 新しいステージに入った */
void PlaytestAgent::NewEpisode() {
    Cut();
    bestProgress_ = 0.0f;
}

/** @brief 終える */
void PlaytestAgent::Finish(std::map<std::string, double>& metrics) {
    if (!configured_) {
        return;
    }
    const double decisions = static_cast<double>((std::max)(uint64_t { 1 }, decisions_));
    const double learned = static_cast<double>((std::max)(uint64_t { 1 }, learnedDecisions_));
    metrics["AI_判断の回数"] = static_cast<double>(decisions_);
    metrics["AI_でたらめに選んだ割合"] = static_cast<double>(randomDecisions_) / decisions;
    metrics["AI_判断の平均ミリ秒"] = decideSeconds_ * kMillisecondsPerSecond / decisions;
    metrics["AI_学びの平均ミリ秒"] = learnSeconds_ * kMillisecondsPerSecond / learned;
    metrics["AI_始めた時の経験"] = static_cast<double>(startExperience_);
    metrics["AI_終えた時の経験"] = static_cast<double>(experience_);
    metrics["AI_終えた時のでたらめの割合"] = Exploration();
    metrics["AI_報酬の合計"] = rewardTotal_;
    metrics["AI_報酬_初めての状態"] = noveltyRewardTotal_;
    metrics["AI_報酬_新しく試せた物"] = coverageRewardTotal_;
    metrics["AI_報酬_危ない所"] = hotspotRewardTotal_;
    metrics["AI_報酬_おかしな所"] = issueRewardTotal_;
    metrics["AI_報酬_初めて進めた所"] = progressRewardTotal_;
    metrics["AI_状態の数"] = static_cast<double>(stateSize_);
    metrics["AI_操作の数"] = static_cast<double>(actionCount_);
    if (!learner_) {
        return;
    }
    learner_->AddMetrics(metrics);
    if (!saveOnFinish_ || modelPath_.empty()) {
        return;
    }
    // 書いている途中で止まっても前の中身が壊れないよう、仮のファイルに書いてから置き換える
    std::error_code error;
    std::filesystem::create_directories(modelPath_.parent_path(), error);
    std::filesystem::path temporary = modelPath_;
    temporary += kTemporarySuffix;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        WriteValue(out, kModelMagic);
        WriteValue(out, kModelVersion);
        WriteValue(out, static_cast<uint64_t>(stateSize_));
        WriteValue(out, static_cast<uint64_t>(actionCount_));
        WriteValue(out, experience_);
        learner_->Save(out);
        if (!out) {
            Logger::LogWarning("[AI] 学んだ中身を書けませんでした: " + temporary.string());
            return;
        }
    }
    std::filesystem::rename(temporary, modelPath_, error);
    if (error) {
        Logger::LogWarning("[AI] 学んだ中身を置き換えられませんでした: " + error.message());
        return;
    }
    metrics["AI_学んだ中身のバイト数"] = static_cast<double>(std::filesystem::file_size(modelPath_, error));
}

/** @brief 記録に出す学び方の名前 */
std::string PlaytestAgent::MethodLabel() const {
    if (settings_.learner == kRandomName) {
        return "AI の枠でいつもでたらめ";
    }
    return settings_.learner == kNetworkName ? "AI（Q学習・ニューラルネット）" : "AI（Q学習・表）";
}

/** @brief 記録の 手法の設定 に出す説明 */
std::string PlaytestAgent::MethodNote() const {
    std::string note = "自由に遊ぶ区間を AI に任せる";
    if (learner_) {
        note += loadedModel_ ? "、前の回の続きから" : "、何も知らない所から";
    }
    return note;
}

} // namespace engine::playtestAgent
