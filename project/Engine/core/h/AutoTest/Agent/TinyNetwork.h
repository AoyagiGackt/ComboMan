/**
 * @file TinyNetwork.h
 * @brief 自作の小さなニューラルネット（全結合の層を重ねただけの物、学習は誤差逆伝播と Adam）
 * @note 外部のライブラリを使わずに、AI プレイテストの Q 値と好奇心を学ぶために使う
 *       使い方は Forward で答えを出し、すぐ後に Backward で答えのずれを渡して傾きを貯め、何件か貯めたら ApplyAdam で重みを直す
 *       Backward は直前の Forward の途中の値を使うので、Forward と Backward の間に別の入力で Forward しない
 */
#pragma once
#include <cstdint>
#include <istream>
#include <ostream>
#include <random>
#include <vector>

namespace engine::playtestAgent {

/** @brief 全結合の層を重ねた小さなニューラルネット（隠れ層は ReLU、出力層は何もしない） */
class TinyNetwork {
public:
    /**
     * @brief 層の大きさを決めて重みを乱数で作る
     * @param layerSizes 入力の数、隠れ層の大きさ…、出力の数 の順
     * @param rng 重みの初期値に使う乱数
     */
    void Build(const std::vector<int>& layerSizes, std::mt19937& rng);
    /** @brief 入力から出力を計算する（途中の値は Backward のために残す） */
    const std::vector<float>& Forward(const std::vector<float>& input);
    /**
     * @brief 直前の Forward の出力に対する誤差の傾きを後ろへ伝え、重みの傾きを貯める
     * @param outputGradient 出力1つずつの、誤差をその出力で微分した値
     */
    void Backward(const std::vector<float>& outputGradient);
    /**
     * @brief 貯めた傾きの平均で重みを直し、貯めた傾きを消す
     * @param learningRate 一度に直す大きさ
     * @param sampleCount 傾きを貯めた件数（平均にするために割る）
     */
    void ApplyAdam(float learningRate, int sampleCount);
    /** @brief 別のネットの重みを写す（同じ形のネットどうしで使う） */
    void CopyWeightsFrom(const TinyNetwork& other);
    /** @brief 重みと偏りの数の合計 */
    size_t ParameterCount() const;
    /** @brief 層の大きさ（Build に渡した物） */
    const std::vector<int>& LayerSizes() const {
        return layerSizes_;
    }
    /** @brief 重みと Adam の途中の値を書き出す */
    void Save(std::ostream& out) const;
    /** @brief 書き出した物を読む（形が違えば false） */
    bool Load(std::istream& in);

private:
    /** @brief 層1つ */
    struct Layer {
        int inputs = 0; ///< 入力の数
        int outputs = 0; ///< 出力の数
        bool relu = false; ///< 出力に ReLU を掛けるか（最後の層だけ掛けない）
        std::vector<float> weights; ///< 重み（出力ごとに入力の数だけ並ぶ）
        std::vector<float> biases; ///< 偏り
        std::vector<float> weightGrad; ///< 貯めた重みの傾き
        std::vector<float> biasGrad; ///< 貯めた偏りの傾き
        std::vector<float> weightMoment; ///< Adam の傾きの平均
        std::vector<float> weightSquare; ///< Adam の傾きの2乗の平均
        std::vector<float> biasMoment; ///< Adam の偏りの傾きの平均
        std::vector<float> biasSquare; ///< Adam の偏りの傾きの2乗の平均
        std::vector<float> input; ///< 直前の Forward でこの層に入った値
        std::vector<float> output; ///< 直前の Forward でこの層が出した値
    };
    std::vector<int> layerSizes_; ///< 層の大きさ
    std::vector<Layer> layers_; ///< 入力に近い順の層
    std::vector<float> emptyOutput_; ///< 層が無い時に返す空の出力
    uint64_t adamStep_ = 0; ///< Adam で直した回数（始めの頃の偏りを補正するのに使う）
};

} // namespace engine::playtestAgent
