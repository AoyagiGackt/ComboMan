/**
 * @file TinyNetwork.cpp
 * @brief 自作の小さなニューラルネットの計算（順に計算、誤差逆伝播、Adam）
 */
#include "TinyNetwork.h"
#include "AgentBinaryIo.h"
#include <algorithm>
#include <cmath>

namespace engine::playtestAgent {
namespace {
constexpr float kHeGainNumerator = 2.0f; // ReLU の層で出力の大きさが層を重ねても変わらないようにする初期値の係数
constexpr float kAdamMomentDecay = 0.9f; // Adam の傾きの平均をどれだけ前の値に寄せるか
constexpr float kAdamSquareDecay = 0.999f; // Adam の傾きの2乗の平均をどれだけ前の値に寄せるか
constexpr float kAdamEpsilon = 1.0e-8f; // Adam で0で割らないための小さな数
constexpr float kGradientClip = 5.0f; // 1つの傾きの上限（大きなずれ1つで重みが壊れないように）
constexpr uint32_t kNetworkMagic = 0x4E4E5454u; // ネットの書き出しの始めの印

/** @brief Adam で値の並び1つを直す */
void AdamUpdate(std::vector<float>& values, std::vector<float>& grads, std::vector<float>& moment, std::vector<float>& square,
    float learningRate, float scale, float momentCorrection, float squareCorrection) {
    for (size_t i = 0; i < values.size(); ++i) {
        const float grad = std::clamp(grads[i] * scale, -kGradientClip, kGradientClip);
        moment[i] = kAdamMomentDecay * moment[i] + (1.0f - kAdamMomentDecay) * grad;
        square[i] = kAdamSquareDecay * square[i] + (1.0f - kAdamSquareDecay) * grad * grad;
        const float momentHat = moment[i] / momentCorrection;
        const float squareHat = square[i] / squareCorrection;
        values[i] -= learningRate * momentHat / (std::sqrt(squareHat) + kAdamEpsilon);
        grads[i] = 0.0f;
    }
}
} // namespace

/** @brief 層の大きさを決めて重みを乱数で作る */
void TinyNetwork::Build(const std::vector<int>& layerSizes, std::mt19937& rng) {
    layerSizes_ = layerSizes;
    layers_.clear();
    adamStep_ = 0;
    for (size_t i = 1; i < layerSizes.size(); ++i) {
        Layer layer;
        layer.inputs = layerSizes[i - 1];
        layer.outputs = layerSizes[i];
        layer.relu = i + 1 < layerSizes.size();
        const size_t weightCount = static_cast<size_t>(layer.inputs) * static_cast<size_t>(layer.outputs);
        // 入力の数に合わせて広がりを決めた正規分布で重みを作る（偏りは0から）
        std::normal_distribution<float> distribution(0.0f, std::sqrt(kHeGainNumerator / static_cast<float>((std::max)(1, layer.inputs))));
        layer.weights.resize(weightCount);
        for (float& weight : layer.weights) {
            weight = distribution(rng);
        }
        layer.biases.assign(static_cast<size_t>(layer.outputs), 0.0f);
        layer.weightGrad.assign(weightCount, 0.0f);
        layer.biasGrad.assign(layer.biases.size(), 0.0f);
        layer.weightMoment.assign(weightCount, 0.0f);
        layer.weightSquare.assign(weightCount, 0.0f);
        layer.biasMoment.assign(layer.biases.size(), 0.0f);
        layer.biasSquare.assign(layer.biases.size(), 0.0f);
        layers_.push_back(std::move(layer));
    }
}

/** @brief 入力から出力を計算する */
const std::vector<float>& TinyNetwork::Forward(const std::vector<float>& input) {
    if (layers_.empty()) {
        return emptyOutput_;
    }
    const std::vector<float>* current = &input;
    for (Layer& layer : layers_) {
        layer.input.assign(current->begin(), current->end());
        layer.input.resize(static_cast<size_t>(layer.inputs), 0.0f);
        layer.output.assign(static_cast<size_t>(layer.outputs), 0.0f);
        for (int o = 0; o < layer.outputs; ++o) {
            const float* row = layer.weights.data() + static_cast<size_t>(o) * static_cast<size_t>(layer.inputs);
            float sum = layer.biases[static_cast<size_t>(o)];
            for (int i = 0; i < layer.inputs; ++i) {
                sum += row[i] * layer.input[static_cast<size_t>(i)];
            }
            layer.output[static_cast<size_t>(o)] = layer.relu ? (std::max)(0.0f, sum) : sum;
        }
        current = &layer.output;
    }
    return layers_.back().output;
}

/** @brief 誤差の傾きを後ろへ伝え、重みの傾きを貯める */
void TinyNetwork::Backward(const std::vector<float>& outputGradient) {
    std::vector<float> gradient = outputGradient;
    for (size_t index = layers_.size(); index-- > 0;) {
        Layer& layer = layers_[index];
        gradient.resize(static_cast<size_t>(layer.outputs), 0.0f);
        // ReLU で0になった出力には傾きが流れない
        if (layer.relu) {
            for (int o = 0; o < layer.outputs; ++o) {
                if (layer.output[static_cast<size_t>(o)] <= 0.0f) {
                    gradient[static_cast<size_t>(o)] = 0.0f;
                }
            }
        }
        std::vector<float> previous(static_cast<size_t>(layer.inputs), 0.0f);
        for (int o = 0; o < layer.outputs; ++o) {
            const float g = gradient[static_cast<size_t>(o)];
            if (g == 0.0f) {
                continue;
            }
            const size_t rowStart = static_cast<size_t>(o) * static_cast<size_t>(layer.inputs);
            layer.biasGrad[static_cast<size_t>(o)] += g;
            for (int i = 0; i < layer.inputs; ++i) {
                layer.weightGrad[rowStart + static_cast<size_t>(i)] += g * layer.input[static_cast<size_t>(i)];
                previous[static_cast<size_t>(i)] += g * layer.weights[rowStart + static_cast<size_t>(i)];
            }
        }
        gradient = std::move(previous);
    }
}

/** @brief 貯めた傾きの平均で重みを直す */
void TinyNetwork::ApplyAdam(float learningRate, int sampleCount) {
    if (sampleCount <= 0) {
        return;
    }
    ++adamStep_;
    const float scale = 1.0f / static_cast<float>(sampleCount);
    const float momentCorrection = 1.0f - std::pow(kAdamMomentDecay, static_cast<float>(adamStep_));
    const float squareCorrection = 1.0f - std::pow(kAdamSquareDecay, static_cast<float>(adamStep_));
    for (Layer& layer : layers_) {
        AdamUpdate(layer.weights, layer.weightGrad, layer.weightMoment, layer.weightSquare, learningRate, scale, momentCorrection, squareCorrection);
        AdamUpdate(layer.biases, layer.biasGrad, layer.biasMoment, layer.biasSquare, learningRate, scale, momentCorrection, squareCorrection);
    }
}

/** @brief 別のネットの重みを写す */
void TinyNetwork::CopyWeightsFrom(const TinyNetwork& other) {
    if (other.layerSizes_ != layerSizes_) {
        return;
    }
    for (size_t i = 0; i < layers_.size(); ++i) {
        layers_[i].weights = other.layers_[i].weights;
        layers_[i].biases = other.layers_[i].biases;
    }
}

/** @brief 重みと偏りの数の合計 */
size_t TinyNetwork::ParameterCount() const {
    size_t count = 0;
    for (const Layer& layer : layers_) {
        count += layer.weights.size() + layer.biases.size();
    }
    return count;
}

/** @brief 重みと Adam の途中の値を書き出す */
void TinyNetwork::Save(std::ostream& out) const {
    WriteValue(out, kNetworkMagic);
    WriteValue(out, static_cast<uint32_t>(layerSizes_.size()));
    for (const int size : layerSizes_) {
        WriteValue(out, static_cast<int32_t>(size));
    }
    WriteValue(out, adamStep_);
    for (const Layer& layer : layers_) {
        WriteFloats(out, layer.weights);
        WriteFloats(out, layer.biases);
        WriteFloats(out, layer.weightMoment);
        WriteFloats(out, layer.weightSquare);
        WriteFloats(out, layer.biasMoment);
        WriteFloats(out, layer.biasSquare);
    }
}

/** @brief 書き出した物を読む */
bool TinyNetwork::Load(std::istream& in) {
    uint32_t magic = 0;
    uint32_t layerCount = 0;
    if (!ReadValue(in, magic) || magic != kNetworkMagic || !ReadValue(in, layerCount)) {
        return false;
    }
    std::vector<int> sizes;
    for (uint32_t i = 0; i < layerCount; ++i) {
        int32_t size = 0;
        if (!ReadValue(in, size)) {
            return false;
        }
        sizes.push_back(size);
    }
    // 今の形と違うネットは読まない（ゲームの状態や操作の数が変わった時）
    if (sizes != layerSizes_) {
        return false;
    }
    uint64_t step = 0;
    if (!ReadValue(in, step)) {
        return false;
    }
    for (Layer& layer : layers_) {
        const size_t weightCount = layer.weights.size();
        const size_t biasCount = layer.biases.size();
        if (!ReadFloats(in, layer.weights, weightCount) || !ReadFloats(in, layer.biases, biasCount)
            || !ReadFloats(in, layer.weightMoment, weightCount) || !ReadFloats(in, layer.weightSquare, weightCount)
            || !ReadFloats(in, layer.biasMoment, biasCount) || !ReadFloats(in, layer.biasSquare, biasCount)) {
            return false;
        }
    }
    adamStep_ = step;
    return true;
}

} // namespace engine::playtestAgent
