/**
 * @file GpuProfiler.cpp
 * @brief タイムスタンプクエリでGPUの処理時間を測る（GpuProfiler）の実装
 */
#include "GpuProfiler.h"
#include "DirectXCommon.h"
#include "EngineAssert.h"
#include "FrameProfiler.h"
#include "PipelineHelper.h"
#ifdef USE_IMGUI
#include <imgui.h>
#endif

namespace engine::graphics {
namespace {
constexpr float kMillisecondsPerSecond = 1000.0f;
constexpr size_t kMaxSections = 64; // 1フレームに測れる区間の数
constexpr UINT kQueriesPerSection = 2; // 区間の始まりと終わり
constexpr UINT kQueryCount = static_cast<UINT>(kMaxSections) * kQueriesPerSection;
constexpr const char* kWholeFrameName = "全体";
} // namespace

/** @brief 共有インスタンスを返す */
GpuProfiler* GpuProfiler::GetInstance() {
    static GpuProfiler sInstance;
    return &sInstance;
}

/** @brief バックバッファごとにクエリヒープと読み戻しバッファを作る */
void GpuProfiler::Initialize(DirectXCommon* dxCommon) {
    ENGINE_ASSERT(dxCommon);
    dxCommon_ = dxCommon;
    ID3D12Device* device = dxCommon_->GetDevice();
    if (FAILED(dxCommon_->GetCommandQueue()->GetTimestampFrequency(&gpuFrequency_))) {
        gpuFrequency_ = 0;
    }

    D3D12_QUERY_HEAP_DESC heapDesc = { };
    heapDesc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    heapDesc.Count = kQueryCount;
    D3D12_HEAP_PROPERTIES readbackHeap = { };
    readbackHeap.Type = D3D12_HEAP_TYPE_READBACK;
    const D3D12_RESOURCE_DESC bufferDesc = pipelineHelper::MakeBufferDesc(static_cast<UINT64>(kQueryCount) * sizeof(UINT64));

    // GPUが書いている最中の場所を読まないようバックバッファごとに分ける
    slots_.clear();
    slots_.resize(dxCommon_->GetBufferCount());
    for (FrameSlot& slot : slots_) {
        HRESULT hr = device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(&slot.queryHeap));
        ENGINE_ASSERT(SUCCEEDED(hr));
        hr = device->CreateCommittedResource(&readbackHeap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&slot.readback));
        ENGINE_ASSERT(SUCCEEDED(hr));
        slot.sections.reserve(kMaxSections);
    }
}

/** @brief デバイスより先に資源を手放し以後の区間を測らないようにする */
void GpuProfiler::Finalize() {
    recording_ = false;
    slots_.clear();
    dxCommon_ = nullptr;
}

/** @brief 届いた結果を読んでからフレーム全体の区間を開く */
void GpuProfiler::BeginFrame(UINT frameIndex) {
    if (frameIndex >= slots_.size() || gpuFrequency_ == 0) {
        return;
    }
    current_ = frameIndex;
    FrameSlot& slot = slots_[current_];
    if (slot.resolved) {
        ReadResults(slot);
    }
    slot.sections.clear();
    slot.resolved = false;
    slot.frameNumber = ++frameNumber_;
    depth_ = 0;
    recording_ = true;
    // 先頭の区間はEndFrameで閉じる
    BeginSection(kWholeFrameName);
}

/** @brief フレーム全体の区間を閉じて時刻を読み戻しバッファへ写す */
void GpuProfiler::EndFrame() {
    if (!recording_) {
        return;
    }
    constexpr int kWholeFrameSection = 0;
    EndSection(kWholeFrameSection);
    recording_ = false;

    FrameSlot& slot = slots_[current_];
    const UINT used = static_cast<UINT>(slot.sections.size()) * kQueriesPerSection;
    dxCommon_->GetMainCommandList()->ResolveQueryData(slot.queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, used, slot.readback.Get(), 0);
    slot.resolved = true;
}

/** @brief 区間の始まりの時刻を書く命令を積む */
int GpuProfiler::BeginSection(const std::string& name) {
    // 並列の記録の中ではどのスレッドの区間か決められないので測らない
    if (!recording_ || ParallelBundleRecorder::ThreadCommandList() != nullptr) {
        return kInvalidSection;
    }
    FrameSlot& slot = slots_[current_];
    if (slot.sections.size() >= kMaxSections) {
        return kInvalidSection;
    }
    const int index = static_cast<int>(slot.sections.size());
    slot.sections.push_back({ name, depth_, 0.0f });
    ++depth_;
    dxCommon_->GetMainCommandList()->EndQuery(slot.queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(index) * kQueriesPerSection);
    return index;
}

/** @brief 区間の終わりの時刻を書く命令を積む */
void GpuProfiler::EndSection(int index) {
    if (!recording_ || index == kInvalidSection) {
        return;
    }
    --depth_;
    dxCommon_->GetMainCommandList()->EndQuery(slots_[current_].queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
        static_cast<UINT>(index) * kQueriesPerSection + 1);
}

/** @brief 時刻の差をミリ秒に直して結果に移す */
void GpuProfiler::ReadResults(FrameSlot& slot) {
    const D3D12_RANGE readRange = { 0, slot.sections.size() * kQueriesPerSection * sizeof(UINT64) };
    void* mapped = nullptr;
    if (FAILED(slot.readback->Map(0, &readRange, &mapped))) {
        return;
    }
    const UINT64* times = static_cast<const UINT64*>(mapped);
    for (size_t i = 0; i < slot.sections.size(); ++i) {
        const UINT64 begin = times[i * kQueriesPerSection];
        const UINT64 end = times[i * kQueriesPerSection + 1];
        // 省電力などで時刻が巻き戻った時は0として扱う
        slot.sections[i].ms = end > begin
            ? static_cast<float>(static_cast<double>(end - begin) / static_cast<double>(gpuFrequency_)) * kMillisecondsPerSecond
            : 0.0f;
    }
    const D3D12_RANGE writtenRange = { 0, 0 };
    slot.readback->Unmap(0, &writtenRange);

    results_ = slot.sections;
    resultFrameNumber_ = slot.frameNumber;
}

/** @brief CPUの段階と区間GPUの区間の順に並べる */
void GpuProfiler::DrawImGuiContents() const {
#ifdef USE_IMGUI
    constexpr float kIndentPerDepth = 12.0f;
    const FrameProfiler* cpu = FrameProfiler::GetInstance();
    ImGui::Text("1フレーム %.2f ms  %.1f FPS", cpu->GetMs(), cpu->GetFPS());
    ImGui::Text("CPU  更新 %.2f  描画 %.2f  GPU 待ち %.2f  画面へ出す %.2f",
        cpu->GetLastPhaseMs(FramePhase::kUpdate), cpu->GetLastPhaseMs(FramePhase::kDraw),
        cpu->GetLastPhaseMs(FramePhase::kGpuWait), cpu->GetLastPhaseMs(FramePhase::kPresent));
    for (const FrameProfiler::CpuSection& section : cpu->GetLastSections()) {
        ImGui::BulletText("%s  %.2f ms", section.name.c_str(), section.ms);
    }
    ImGui::TextUnformatted("GPU");
    const float left = ImGui::GetCursorPosX();
    for (const Section& section : results_) {
        ImGui::SetCursorPosX(left + static_cast<float>(section.depth) * kIndentPerDepth);
        ImGui::Text("%s  %.2f ms", section.name.c_str(), section.ms);
    }
#endif
}

} // namespace engine::graphics
