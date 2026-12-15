/**
 * @file HeavyFrameLog.cpp
 * @brief 重かったフレームの内訳をファイルに残す処理（HeavyFrameLog）の実装
 */
#include "HeavyFrameLog.h"
#include "FrameProfiler.h"
#include "GpuProfiler.h"
#include <filesystem>
#include <format>
#include <fstream>
#include <system_error>
#include <thread>
#include <utility>

namespace engine::graphics {
namespace {
constexpr const char* kLogPath = "log/heavy_frames.txt";
constexpr float kHeavyFrameMs = 25.0f; // 1フレームがこれ以上かかったら重いとみなす（1秒に40回より遅い）
constexpr std::chrono::seconds kRecordInterval { 1 }; // 続けて重い時に記録する間隔
constexpr int kMaxRecords = 300; // 1回の起動で記録する数の上限
} // namespace

/** @brief 記録の先頭に書くGPUの名前を受け取る */
HeavyFrameLog::HeavyFrameLog(std::string gpuName)
    : gpuName_(std::move(gpuName)) {
}

/** @brief GPUの結果は遅れて届くので重いフレームを覚えておき結果がそろってから書く */
void HeavyFrameLog::Update() {
    // 配布版ではlogフォルダを作らないよう記録しない
#ifndef ENGINE_RELEASE
    const GpuProfiler* gpu = GpuProfiler::GetInstance();
    if (!pendingText_.empty()) {
        if (gpu->GetResultFrameNumber() < pendingFrame_) {
            return;
        }
        WritePending();
    }
    const float frameMs = FrameProfiler::GetInstance()->GetLastFrameMs();
    const auto now = std::chrono::steady_clock::now();
    if (frameMs < kHeavyFrameMs || recordedCount_ >= kMaxRecords || now - lastRecorded_ < kRecordInterval) {
        return;
    }
    lastRecorded_ = now;
    ++recordedCount_;
    pendingText_ = DescribeCpu(frameMs);
    pendingFrame_ = gpu->GetFrameNumber();
#endif
}

/** @brief 今のフレームの段階と区間を並べる */
std::string HeavyFrameLog::DescribeCpu(float frameMs) const {
    const FrameProfiler* cpu = FrameProfiler::GetInstance();
    std::string text = std::format("場面 {}  1フレーム {:.1f} ms\n  CPU 更新 {:.1f}  描画 {:.1f}  GPU 待ち {:.1f}  画面へ出す {:.1f}  /",
        place_, frameMs, cpu->GetPhaseMs(FramePhase::kUpdate), cpu->GetPhaseMs(FramePhase::kDraw),
        cpu->GetPhaseMs(FramePhase::kGpuWait), cpu->GetPhaseMs(FramePhase::kPresent));
    for (const FrameProfiler::CpuSection& section : cpu->GetSections()) {
        text += std::format("  {} {:.1f}", section.name, section.ms);
    }
    return text;
}

/** @brief 測った区間を測り始めた順に並べる */
std::string HeavyFrameLog::DescribeGpu() {
    std::string text = "\n  GPU";
    for (const GpuProfiler::Section& section : GpuProfiler::GetInstance()->GetSections()) {
        text += std::format("  {} {:.1f}", section.name, section.ms);
    }
    return text;
}

/** @brief 前回の起動の記録と混ざらないよう最初の1回だけファイルを空にして書く */
void HeavyFrameLog::WritePending() {
    const std::string line = pendingText_ + DescribeGpu() + "\n";
    pendingText_.clear();

    const std::filesystem::path path(kLogPath);
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file(path, fileStarted_ ? std::ios::app : std::ios::trunc);
    if (!file) {
        return;
    }
    if (!fileStarted_) {
        file << std::format("GPU {}  CPU スレッド {}\n1フレームが {:.0f} ms 以上かかった時の内訳（時間はミリ秒、描画は GPU 待ちと画面へ出す時間を含む）\n",
            gpuName_, std::thread::hardware_concurrency(), kHeavyFrameMs);
        fileStarted_ = true;
    }
    file << line;
}

} // namespace engine::graphics
