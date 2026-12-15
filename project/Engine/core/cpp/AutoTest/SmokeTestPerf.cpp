/**
 * @file SmokeTestPerf.cpp
 * @brief 決まった場所での重さの計測の実装
 */
#include "SmokeTestPerf.h"
#include "FrameProfiler.h"
#include "GpuProfiler.h"
#include <algorithm>
#include <cstdio>

namespace engine {
namespace {
constexpr int kWarmUpDraws = 30; // 速回しから等倍に落とした直後の重さが混ざらないよう始めに捨てる回数
constexpr size_t kMinSamples = 60; // これより少ない回数しか測れなければ捨てる
constexpr float kMedianRatio = 0.5f; // 中央値の位置
constexpr float kSlowRatio = 0.95f; // 遅い方から5%の位置
constexpr size_t kLineCapacity = 64; // 時間を文字にする置き場の大きさ
constexpr const char* kUpdateName = "更新"; // ゲームを1回進める時間
constexpr const char* kDrawName = "描画"; // 描く命令を作る時間（待ち時間は除く）
constexpr const char* kGpuName = "GPU"; // GPUが1フレームを描く時間

/** @brief 小さい順に並べた時間から割合の位置の値を取る */
float ValueAt(const std::vector<float>& sorted, float ratio) {
    const size_t last = sorted.size() - 1;
    return sorted[(std::min)(last, static_cast<size_t>(static_cast<float>(last) * ratio))];
}

/** @brief 区間の時間を報告の文にする */
std::string FormatStat(float median, float slow) {
    char text[kLineCapacity];
    std::snprintf(text, sizeof(text), "%.2f ミリ秒（遅い方から5%% は %.2f）", median, slow);
    return text;
}
} // namespace

/** @brief 測りかけの物を消して始める */
void SmokeTestPerf::Begin(const std::string& place) {
    Cancel();
    place_ = place;
    measuring_ = true;
}

/** @brief 前のフレームの段階と区間届いたGPUの結果を足す */
void SmokeTestPerf::Sample() {
    using engine::graphics::FramePhase;
    if (!measuring_) {
        return;
    }
    const auto* gpu = engine::graphics::GpuProfiler::GetInstance();
    if (++drawCount_ <= kWarmUpDraws) {
        lastGpuFrame_ = gpu->GetResultFrameNumber();
        return;
    }
    const auto* cpu = engine::graphics::FrameProfiler::GetInstance();
    samples_[kUpdateName].push_back(cpu->GetLastPhaseMs(FramePhase::kUpdate));
    // 描画の段階にはGPUを待つ時間と画面へ出す時間も入っているので引く
    samples_[kDrawName].push_back((std::max)(0.0f,
        cpu->GetLastPhaseMs(FramePhase::kDraw) - cpu->GetLastPhaseMs(FramePhase::kGpuWait) - cpu->GetLastPhaseMs(FramePhase::kPresent)));
    for (const auto& section : cpu->GetLastSections()) {
        samples_[std::string(kUpdateName) + " " + section.name].push_back(section.ms);
    }
    if (gpu->GetResultFrameNumber() == lastGpuFrame_) {
        return;
    }
    lastGpuFrame_ = gpu->GetResultFrameNumber();
    // 同じ名前の区間が1フレームに何度もあれば足し合わせる
    std::map<std::string, float> gpuTimes;
    for (const auto& section : gpu->GetSections()) {
        gpuTimes[section.depth == 0 ? std::string(kGpuName) : std::string(kGpuName) + " " + section.name] += section.ms;
    }
    for (const auto& [name, ms] : gpuTimes) {
        samples_[name].push_back(ms);
    }
}

/** @brief 区間ごとに中央値と遅い所の値を求める */
bool SmokeTestPerf::End() {
    const auto updates = samples_.find(kUpdateName);
    const bool enough = measuring_ && updates != samples_.end() && updates->second.size() >= kMinSamples;
    if (enough) {
        PlaceStats& stats = places_[place_];
        stats.clear();
        for (auto& [name, values] : samples_) {
            // たまにしか出ない区間は比べる相手にならないので残さない
            if (values.size() < kMinSamples) {
                continue;
            }
            std::sort(values.begin(), values.end());
            stats[name] = { ValueAt(values, kMedianRatio), ValueAt(values, kSlowRatio) };
        }
    }
    Cancel();
    return enough;
}

/** @brief 測りかけの物を消す */
void SmokeTestPerf::Cancel() {
    measuring_ = false;
    drawCount_ = 0;
    samples_.clear();
    place_.clear();
}

/** @brief 場所ごとに区間を並べる */
void SmokeTestPerf::WriteSummary(std::ostream& out) const {
    if (places_.empty()) {
        return;
    }
    out << "--- 決まった場所での重さ（中央値） ---\n";
    for (const auto& [place, stats] : places_) {
        out << place << '\n';
        for (const auto& [name, stat] : stats) {
            out << "    " << name << ": " << FormatStat(stat.median, stat.slow) << '\n';
        }
    }
}

/** @brief 場所 → 区間 → 中央値の形にする */
nlohmann::json SmokeTestPerf::ToJson() const {
    nlohmann::json json = nlohmann::json::object();
    for (const auto& [place, stats] : places_) {
        for (const auto& [name, stat] : stats) {
            json[place][name] = stat.median;
        }
    }
    return json;
}

} // namespace engine
