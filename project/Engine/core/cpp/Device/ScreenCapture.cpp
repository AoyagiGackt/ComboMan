/**
 * @file ScreenCapture.cpp
 * @brief 画面へ出す前のバックバッファの写し取り（PNG の保存・画素の受け渡し）の実装
 */
#include "ScreenCapture.h"
#include "DirectXTex.h"
#include "Logger.h"
#include "StringUtility.h"
#include <filesystem>

namespace engine {

/** @brief 頼まれていれば、描き終えたバックバッファを写し取って保存する・画素を渡す */
void ScreenCapture::CaptureIfRequested(ID3D12CommandQueue* queue, ID3D12Resource* backBuffer, const D3D12_VIEWPORT& gameViewport) {
    if (screenshotPath_.empty() && !frameSampleHandler_) {
        return;
    }
    const std::wstring path = std::move(screenshotPath_);
    screenshotPath_.clear();
    const FrameSampleHandler handler = std::move(frameSampleHandler_);
    frameSampleHandler_ = nullptr;
    // 描き終えたバックバッファは画面へ出す状態になっているので、その状態のまま写し取って戻す
    DirectX::ScratchImage image;
    HRESULT hr = DirectX::CaptureTexture(queue, backBuffer, false, image, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT);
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
    sample.gameViewport = gameViewport;
    handler(sample);
}

} // namespace engine
