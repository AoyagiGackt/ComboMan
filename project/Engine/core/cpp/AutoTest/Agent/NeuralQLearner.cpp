/**
 * @file NeuralQLearner.cpp
 * @brief ニューラルネットで覚える Q 学習の計算
 */
#include "NeuralQLearner.h"
#include "AgentBinaryIo.h"
#include <algorithm>
#include <iterator>

namespace engine::playtestAgent {
namespace {
constexpr uint32_t kNeuralMagic = 0x4E515451u; // ネットの Q 学習の書き出しの始めの印
constexpr float kTdErrorClip = 1.0f; // 1つの体験の Q 値のずれの上限（大きく外れた体験1つに引っぱられないように）
constexpr float kCuriosityAverageRate = 0.01f; // 好奇心の当て外れのならし方（新しい値をどれだけ混ぜるか）
constexpr int kCuriositySampleCount = 1; // 好奇心のネットは状態1つずつ学ぶ
constexpr float kSquaredErrorSlope = 2.0f; // 2乗の誤差を微分した時に出る係数
constexpr float kMinCuriosityAverage = 1.0e-6f; // 好奇心の平均で割る時に0で割らないための下限

/** @brief 並びの一番大きな値 */
float MaxOf(const std::vector<float>& values) {
    return values.empty() ? 0.0f : *std::max_element(values.begin(), values.end());
}
} // namespace

/** @brief 重みを乱数で作り直す */
void NeuralQLearner::Reset(size_t stateSize, size_t actionCount, std::mt19937& rng) {
    stateSize_ = stateSize;
    actionCount_ = actionCount;
    const int inputs = static_cast<int>(stateSize);
    const int hidden = (std::max)(1, settings_.hiddenUnits);
    online_.Build({ inputs, hidden, hidden, static_cast<int>(actionCount) }, rng);
    target_.Build(online_.LayerSizes(), rng);
    target_.CopyWeightsFrom(online_);
    const int curiosityHidden = (std::max)(1, settings_.curiosityHidden);
    const int curiosityFeatures = (std::max)(1, settings_.curiosityFeatures);
    curiosityTarget_.Build({ inputs, curiosityHidden, curiosityFeatures }, rng);
    curiosityPredictor_.Build({ inputs, curiosityHidden, curiosityFeatures }, rng);
    memory_.clear();
    memoryNext_ = 0;
    updates_ = 0;
    curiosityAverage_ = 0.0f;
}

/** @brief ネットの出す Q 値が一番大きい操作を返す */
size_t NeuralQLearner::BestAction(const std::vector<float>& state, std::mt19937&) {
    const std::vector<float>& values = online_.Forward(state);
    return static_cast<size_t>(std::distance(values.begin(), std::max_element(values.begin(), values.end())));
}

/** @brief 好奇心のネットの当て外れの大きさから初めてらしさを返し、当てる練習をする */
float NeuralQLearner::Novelty(const std::vector<float>& state) {
    const std::vector<float> wanted = curiosityTarget_.Forward(state);
    const std::vector<float>& guessed = curiosityPredictor_.Forward(state);
    std::vector<float> gradient(guessed.size(), 0.0f);
    float error = 0.0f;
    for (size_t i = 0; i < guessed.size(); ++i) {
        const float diff = guessed[i] - wanted[i];
        error += diff * diff;
        gradient[i] = kSquaredErrorSlope * diff / static_cast<float>(guessed.size());
    }
    error /= static_cast<float>((std::max)(size_t { 1 }, guessed.size()));
    // 当てる練習をする（同じような状態に何度も来るほど当たるようになり、初めてらしさが下がる）
    curiosityPredictor_.Backward(gradient);
    curiosityPredictor_.ApplyAdam(settings_.curiosityLearningRate, kCuriositySampleCount);
    // 当て外れの大きさはネットの初期値しだいで変わるので、ならした大きさの何倍かで測る
    curiosityAverage_ = curiosityAverage_ <= 0.0f ? error : curiosityAverage_ + kCuriosityAverageRate * (error - curiosityAverage_);
    const float cap = (std::max)(1.0f, settings_.curiosityRatioCap);
    return (std::min)(error / (std::max)(curiosityAverage_, kMinCuriosityAverage), cap) / cap;
}

/** @brief 体験を覚え、覚えた中からばらばらに取り出して学ぶ */
void NeuralQLearner::Learn(const AgentTransition& transition, std::mt19937& rng) {
    const size_t capacity = static_cast<size_t>((std::max)(1, settings_.replayCapacity));
    if (memory_.size() < capacity) {
        memory_.push_back(transition);
    } else {
        memory_[memoryNext_] = transition;
    }
    memoryNext_ = (memoryNext_ + 1) % capacity;
    const size_t batch = static_cast<size_t>((std::max)(1, settings_.batchSize));
    if (memory_.size() < batch) {
        return;
    }
    std::uniform_int_distribution<size_t> pick(0, memory_.size() - 1);
    for (size_t n = 0; n < batch; ++n) {
        const AgentTransition& sample = memory_[pick(rng)];
        // 目指す値は、もらった報酬と、答え合わせ用のネットが出す次の状態の一番良い Q 値
        const float wanted = sample.reward + settings_.discount * MaxOf(target_.Forward(sample.nextState));
        const std::vector<float>& values = online_.Forward(sample.state);
        std::vector<float> gradient(values.size(), 0.0f);
        gradient[sample.action] = std::clamp(values[sample.action] - wanted, -kTdErrorClip, kTdErrorClip);
        online_.Backward(gradient);
    }
    online_.ApplyAdam(settings_.networkLearningRate, static_cast<int>(batch));
    ++updates_;
    if (updates_ % static_cast<uint64_t>((std::max)(1, settings_.targetSyncInterval)) == 0) {
        target_.CopyWeightsFrom(online_);
    }
}

/** @brief ネットを書き出す */
void NeuralQLearner::Save(std::ostream& out) const {
    WriteValue(out, kNeuralMagic);
    WriteValue(out, updates_);
    WriteValue(out, curiosityAverage_);
    online_.Save(out);
    target_.Save(out);
    curiosityTarget_.Save(out);
    curiosityPredictor_.Save(out);
}

/** @brief ネットを読む */
bool NeuralQLearner::Load(std::istream& in) {
    uint32_t magic = 0;
    uint64_t updates = 0;
    float average = 0.0f;
    if (!ReadValue(in, magic) || magic != kNeuralMagic || !ReadValue(in, updates) || !ReadValue(in, average)) {
        return false;
    }
    if (!online_.Load(in) || !target_.Load(in) || !curiosityTarget_.Load(in) || !curiosityPredictor_.Load(in)) {
        return false;
    }
    updates_ = updates;
    curiosityAverage_ = average;
    return true;
}

/** @brief ネットの大きさと学んだ回数を記録に足す */
void NeuralQLearner::AddMetrics(std::map<std::string, double>& metrics) const {
    metrics["AI_Q値のネットの重みの数"] = static_cast<double>(online_.ParameterCount());
    metrics["AI_好奇心のネットの重みの数"] = static_cast<double>(curiosityPredictor_.ParameterCount());
    metrics["AI_ネットを学んだ回数"] = static_cast<double>(updates_);
    metrics["AI_覚えている体験の数"] = static_cast<double>(memory_.size());
}

} // namespace engine::playtestAgent
