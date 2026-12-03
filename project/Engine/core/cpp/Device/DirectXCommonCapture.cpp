/**
 * @file DirectXCommonCapture.cpp
 * @brief DirectXCommon の、確かめるための機能（デバッグレイヤーの知らせの受け口・画面の保存・GPU のメモリの量）を実装するファイル
 * @note 自動テストが不具合を見つけた時に使う、ふだんの描画では何もしない
 */
#include "DirectXCommon.h"
#include "DirectXTex.h"
#include "Logger.h"
#include "StringUtility.h"
#include <filesystem>

namespace engine {

/** @brief デバッグレイヤーの警告とエラーを受け取る関数を登録する */
void DirectXCommon::SetDebugMessageHandler(DebugMessageHandler handler) {
    debugMessageHandler_ = std::move(handler);
}

/** @brief デバッグレイヤーのエラーで止めるかを決める（Debug ビルドの時だけ効く） */
void DirectXCommon::SetBreakOnDebugErrors(bool enabled) {
#ifdef _DEBUG
    if (infoQueue_) {
        infoQueue_->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, enabled ? TRUE : FALSE);
        infoQueue_->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, enabled ? TRUE : FALSE);
    }
#else
    (void)enabled;
#endif
}

/** @brief 描画に使っているアダプターの名前を返す */
std::string DirectXCommon::GetGpuName() const {
    DXGI_ADAPTER_DESC desc {};
    return adapter_ && SUCCEEDED(adapter_->GetDesc(&desc)) ? StringUtility::ConvertString(std::wstring(desc.Description)) : std::string();
}

/** @brief このアプリが今使っている GPU のメモリの量 */
uint64_t DirectXCommon::GetGpuMemoryUsage() const {
    if (!adapter_) {
        return 0;
    }
    // GPU に載っている分（ローカル）だけを数える
    DXGI_QUERY_VIDEO_MEMORY_INFO info {};
    if (FAILED(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
        return 0;
    }
    return info.CurrentUsage;
}

/** @brief 頼まれていれば、今のバックバッファを写し取って PNG で保存する・画素を関数へ渡す */
void DirectXCommon::CaptureRequestedScreenshot(UINT backBufferIndex) {
    if (screenshotPath_.empty() && !frameSampleHandler_) {
        return;
    }
    const std::wstring path = std::move(screenshotPath_);
    screenshotPath_.clear();
    const FrameSampleHandler handler = std::move(frameSampleHandler_);
    frameSampleHandler_ = nullptr;
    // 描き終えたバックバッファは画面へ出す状態になっているので、その状態のまま写し取って戻す
    DirectX::ScratchImage image;
    HRESULT hr = DirectX::CaptureTexture(commandQueue_.Get(), swapChainResources_[backBufferIndex].Get(), false, image,
        D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT);
    if (FAILED(hr) || image.GetImageCount() == 0) {
        Logger::LogWarning("画面を写し取れませんでした: " + StringUtility::ConvertString(path));
        return;
    }
    if (!path.empty()) {
        // 保存先のフォルダが無ければ作ってから、PNG で書き出す
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
        hr = DirectX::SaveToWICFile(*image.GetImage(0, 0, 0), DirectX::WIC_FLAGS_FORCE_SRGB,
            DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str());
        if (FAILED(hr)) {
            Logger::LogWarning("画面を保存できませんでした: " + StringUtility::ConvertString(path));
        }
    }
    if (!handler) {
        return;
    }
    // 1画素4バイトの赤・緑・青の並びでなければ、その並びへ直してから渡す
    const DirectX::Image* source = image.GetImage(0, 0, 0);
    DirectX::ScratchImage converted;
    if (source->format != DXGI_FORMAT_R8G8B8A8_UNORM && source->format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) {
        hr = DirectX::Convert(*source, DXGI_FORMAT_R8G8B8A8_UNORM, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, converted);
        if (FAILED(hr) || converted.GetImageCount() == 0) {
            Logger::LogWarning("写し取った画面の色の並びを直せませんでした");
            return;
        }
        source = converted.GetImage(0, 0, 0);
    }
    FrameSample sample;
    sample.width = static_cast<uint32_t>(source->width);
    sample.height = static_cast<uint32_t>(source->height);
    sample.rowPitch = source->rowPitch;
    sample.pixels = source->pixels;
    sample.gameViewport = GetBackBufferViewport();
    handler(sample);
}

} // namespace engine
