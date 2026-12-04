/**
 * @file GpuDiagnostics.cpp
 * @brief D3D12 のデバッグレイヤーの知らせの受け口の実装
 */
#include "GpuDiagnostics.h"
#include "Logger.h"
#include <format>

namespace engine {

/** @brief デバイスのデバッグレイヤーへつなぐ */
void GpuDiagnostics::Attach(ID3D12Device* device) {
#ifdef _DEBUG
    // ERROR/CORRUPTIONメッセージが出た瞬間にその場でブレークさせる
    // （出力ウィンドウに流れるだけだと見逃し、原因のドローコールから離れた場所で気づくことになるため）
    if (device == nullptr || FAILED(device->QueryInterface(IID_PPV_ARGS(&infoQueue_)))) {
        return;
    }
    SetBreakOnErrors(true);
    // 保存したパイプラインを探して無かった時・ドライバが変わって読めない時の知らせは、想定どおりの動きなので受け取らない
    // （PipelineCache はその時に作り直して保存するだけで、エラーではない）
    D3D12_MESSAGE_ID expectedPipelineLibraryMessages[] = {
        D3D12_MESSAGE_ID_LOADPIPELINE_NAMENOTFOUND,
        D3D12_MESSAGE_ID_LOADPIPELINE_INVALIDDESC,
        D3D12_MESSAGE_ID_STOREPIPELINE_DUPLICATENAME,
        D3D12_MESSAGE_ID_CREATEPIPELINELIBRARY_DRIVERVERSIONMISMATCH,
        D3D12_MESSAGE_ID_CREATEPIPELINELIBRARY_ADAPTERVERSIONMISMATCH,
        D3D12_MESSAGE_ID_CREATEPIPELINELIBRARY_UNSUPPORTED,
    };
    D3D12_INFO_QUEUE_FILTER pipelineLibraryFilter = { };
    pipelineLibraryFilter.DenyList.NumIDs = _countof(expectedPipelineLibraryMessages);
    pipelineLibraryFilter.DenyList.pIDList = expectedPipelineLibraryMessages;
    infoQueue_->PushStorageFilter(&pipelineLibraryFilter);
    infoQueue_->RegisterMessageCallback(&GpuDiagnostics::OnMessage, D3D12_MESSAGE_CALLBACK_FLAG_NONE, this, &callbackCookie_);
#else
    (void)device;
#endif
}

/** @brief デバッグレイヤーから外す */
void GpuDiagnostics::Detach() {
#ifdef _DEBUG
    if (infoQueue_ && callbackCookie_ != 0) {
        infoQueue_->UnregisterMessageCallback(callbackCookie_);
        callbackCookie_ = 0;
    }
    infoQueue_.Reset();
#endif
}

/** @brief デバッグレイヤーのエラーで止めるかを決める（Debug ビルドの時だけ効く） */
void GpuDiagnostics::SetBreakOnErrors(bool enabled) {
#ifdef _DEBUG
    if (infoQueue_) {
        infoQueue_->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, enabled ? TRUE : FALSE);
        infoQueue_->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, enabled ? TRUE : FALSE);
    }
#else
    (void)enabled;
#endif
}

#ifdef _DEBUG
/** @brief デバッグレイヤーの知らせをログと受け取る関数へ流す */
void CALLBACK GpuDiagnostics::OnMessage(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
    D3D12_MESSAGE_ID id, LPCSTR description, void* context) {
    const auto* self = static_cast<const GpuDiagnostics*>(context);
    const std::string message = std::format("D3D12 message id={} context={} detail={}", static_cast<int>(id),
        self ? self->context_ : "unknown", description ? description : "no description");

    const bool isError = severity == D3D12_MESSAGE_SEVERITY_ERROR || severity == D3D12_MESSAGE_SEVERITY_CORRUPTION;
    if (isError) {
        Logger::LogError(message);
    } else if (severity == D3D12_MESSAGE_SEVERITY_WARNING) {
        Logger::LogWarning(message);
    }
    // 受け取る関数が登録されていれば、警告とエラーを渡す（自動テストが記録する）
    if (self != nullptr && self->debugMessageHandler_ && (isError || severity == D3D12_MESSAGE_SEVERITY_WARNING)) {
        self->debugMessageHandler_(isError, static_cast<int>(id), description != nullptr ? description : "");
    }
}
#endif

} // namespace engine
