/**
 * @file SmokeTestPerf.h
 * @brief 自動テスト中に決まった場所で更新・描画・GPUの時間を測り場所ごとにまとめる部品
 * @note 起動役が前の回と比べられるよう結果はJSONにも書き出す
 */
#pragma once
#include "json.hpp"
#include <cstdint>
#include <map>
#include <ostream>
#include <string>
#include <vector>

namespace engine {

/** @brief 場所ごとの重さの計測 */
class SmokeTestPerf {
public:
    /** @brief 場所の名前を決めて測り始める */
    void Begin(const std::string& place);
    /** @brief 1回描くごとに呼び前のフレームの時間を足す（測っていなければ何もしない） */
    void Sample();
    /**
     * @brief 測り終えて場所の結果を残す
     * @return 測れた回数が足りずに捨てた時はfalse
     */
    bool End();
    /** @brief 途中でやめて測りかけの物を捨てる */
    void Cancel();
    /** @brief 測っている途中か（この間は1回描くごとに1回だけゲームを進める） */
    bool IsMeasuring() const {
        return measuring_;
    }
    /** @brief 測り終えた場所が1つも無いか */
    bool IsEmpty() const {
        return places_.empty();
    }
    /** @brief 報告に場所ごとの時間を書く */
    void WriteSummary(std::ostream& out) const;
    /** @brief 場所と区間ごとの中央値のJSONを返す */
    nlohmann::json ToJson() const;

private:
    /** @brief 1つの区間の結果 */
    struct Stat {
        float median = 0.0f; ///< 中央値（ミリ秒）
        float slow = 0.0f; ///< 遅い方から5%の所の時間（ミリ秒）
    };
    using PlaceStats = std::map<std::string, Stat>; ///< 区間の名前 → 結果

    std::string place_; ///< 今測っている場所
    bool measuring_ = false; ///< 測っている途中か
    int drawCount_ = 0; ///< 測り始めてから描いた回数
    uint64_t lastGpuFrame_ = 0; ///< 最後に足したGPUの結果のフレーム番号（同じ結果を2度足さないため）
    std::map<std::string, std::vector<float>> samples_; ///< 区間の名前 → 測った時間
    std::map<std::string, PlaceStats> places_; ///< 測り終えた場所の結果
};

} // namespace engine
