/**
 * @file DirectXCommonInit.cpp
 * @brief DirectXCommonのデバイス・コマンド・スワップチェーン・深度バッファ・フェンス等の生成処理を実装するファイル
 * @note DirectXCommon の起動時の生成処理だけを DirectXCommon.cpp から分けて置いている（クラスは DirectXCommon のまま）
 */
#include "DirectXCommon.h"
#include "TextBufferCapacity.h"
#include "EngineAssert.h"
#include "EngineConstants.h"
#include "Input.h"
#include "Logger.h"
#include "StringUtility.h"
#include "WinApp.h"
#include <format>
#include <string>

using Microsoft::WRL::ComPtr;


// 内部関数

// ══════════════════════════════════════════════════════
// DirectXリソース生成
// ══════════════════════════════════════════════════════

namespace engine {
/** @brief DXGIファクトリーとD3D12デバイスを生成する */
void DirectXCommon::InitializeDevice() {
    HRESULT hr;
#ifdef _DEBUG
    // GPU停止時に直前のコマンド履歴とページフォルト情報を取得できるようにする
    // DREDはデバイス生成後には有効化できないため、デバッグレイヤーと同時に設定する
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings1> dredSettings;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dredSettings)))) {
        dredSettings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        dredSettings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
        dredSettings->SetBreadcrumbContextEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    }

    ComPtr<ID3D12Debug1> validationController = nullptr;

    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&validationController)))) {
        validationController->EnableDebugLayer();

        // GPU検証は負荷が大きいため通常のDebug実行では無効にする
        // 詳細なシェーダー検証が必要な場合だけENGINE_GPU_VALIDATIONを設定して有効にする
        wchar_t gpuValidationValue[textBufferCapacity::kCharacter] = { };
        const bool enableGpuValidation = GetEnvironmentVariableW(L"ENGINE_GPU_VALIDATION", gpuValidationValue, 2) > 0
            && gpuValidationValue[0] != L'0';
        validationController->SetEnableGPUBasedValidation(enableGpuValidation ? TRUE : FALSE);
        Logger::LogInfo(enableGpuValidation
                ? "D3D12 GPU-based validation: ON"
                : "D3D12 GPU-based validation: OFF");
    }
#endif

    hr = CreateDXGIFactory1(IID_PPV_ARGS(&dxgiFactory_));
    ENGINE_ASSERT(SUCCEEDED(hr));

    ComPtr<IDXGIAdapter4> useAdapter = nullptr;
    for (UINT i = 0; dxgiFactory_->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&useAdapter)) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC3 adapterDesc { };
        hr = useAdapter->GetDesc3(&adapterDesc);
        ENGINE_ASSERT(SUCCEEDED(hr));

        if (!(adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            Logger::Log(StringUtility::ConvertString(std::format(L"USE Adapter:{}", adapterDesc.Description)));
            break;
        }

        useAdapter = nullptr;
    }

    ENGINE_ASSERT(useAdapter != nullptr);
    adapter_ = useAdapter;

    D3D_FEATURE_LEVEL featureLevels[] = { D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0 };
    const char* featureLevelStrings[] = { "12.2", "12.1", "12.0" };
    for (size_t i = 0; i < _countof(featureLevels); ++i) {
        hr = D3D12CreateDevice(useAdapter.Get(), featureLevels[i], IID_PPV_ARGS(&device_));

        if (SUCCEEDED(hr)) {
            Logger::Log((std::format("Feature Level: {}", featureLevelStrings[i])));
            break;
        }
    }

    ENGINE_ASSERT(device_ != nullptr);

    // デバッグレイヤーの知らせを受け取り始める（Debug ビルドの時だけ）
    diagnostics_.Attach(device_.Get());
}

/** @brief コマンドキュー・コマンドアロケーター・コマンドリストを生成する */
void DirectXCommon::CreateCommand() {
    HRESULT hr;
    D3D12_COMMAND_QUEUE_DESC commandQueueDesc = { };
    hr = device_->CreateCommandQueue(&commandQueueDesc, IID_PPV_ARGS(&commandQueue_));
    ENGINE_ASSERT(SUCCEEDED(hr));

    for (UINT i = 0; i < kFrameCount; ++i) {
        hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&commandAllocators_[i]));
        ENGINE_ASSERT(SUCCEEDED(hr));
    }

    hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, commandAllocators_[0].Get(), nullptr, IID_PPV_ARGS(&commandList_));
    ENGINE_ASSERT(SUCCEEDED(hr));

    commandList_->Close();
}

/** @brief RTV・DSV用のディスクリプタヒープを生成する */
void DirectXCommon::CreateDescriptorHeaps() {
    rtvDescriptorHeap_ = CreateDescriptorHeap(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2, false);
}

/** @brief スワップチェーンを生成する */
void DirectXCommon::CreateSwapChain() {
    HRESULT hr;

    // VSyncオフ時にちぎれ表示（ティアリング）を許可できるかを確認する
    // （対応していない環境ではVSyncオフでもPresent間隔0のまま=実質VSyncオンと同じ挙動になる）
    BOOL allowTearing = FALSE;
    if (SUCCEEDED(dxgiFactory_->CheckFeatureSupport(
            DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing)))) {
        tearingSupported_ = (allowTearing != FALSE);
    }

    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = { };
    swapChainDesc.Width = winApp_->kClientWidth;
    swapChainDesc.Height = winApp_->kClientHeight;
    swapChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.BufferCount = kFrameCount; // 描くバッファと画面に出すバッファを交互に使う
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapChainDesc.Flags = tearingSupported_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

    hr = dxgiFactory_->CreateSwapChainForHwnd(
        commandQueue_.Get(),
        winApp_->GetHwnd(),
        &swapChainDesc,
        nullptr, nullptr,
        reinterpret_cast<IDXGISwapChain1**>(swapChain_.GetAddressOf()));
    ENGINE_ASSERT(SUCCEEDED(hr));
}

/** @brief オフスクリーン描画用の深度バッファを生成する */
void DirectXCommon::CreateDepthBuffer() {
    D3D12_RESOURCE_DESC resourceDesc = { };
    resourceDesc.Width = winApp_->kClientWidth;
    resourceDesc.Height = winApp_->kClientHeight;
    resourceDesc.MipLevels = 1;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.Format = DXGI_FORMAT_R24G8_TYPELESS; // SRV用にTYPELESSで作成
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_HEAP_PROPERTIES heapProperties = { };
    heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_CLEAR_VALUE depthClearValue { };
    depthClearValue.DepthStencil.Depth = 1.0f;
    depthClearValue.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;

    HRESULT hr = device_->CreateCommittedResource(
        &heapProperties,
        D3D12_HEAP_FLAG_NONE,
        &resourceDesc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        &depthClearValue,
        IID_PPV_ARGS(&depthStencilResource_)); // depthStencilResource_ に保存
    ENGINE_ASSERT(SUCCEEDED(hr));

    dsvDescriptorHeap_ = CreateDescriptorHeap(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false);

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = { };
    dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    device_->CreateDepthStencilView(
        depthStencilResource_.Get(),
        &dsvDesc,
        dsvDescriptorHeap_->GetCPUDescriptorHandleForHeapStart());
}

/** @brief バックバッファへ直接描く時に使う深度バッファを生成する */
void DirectXCommon::CreateBackBufferDepthBuffer() {
    // 直接描画は中央へオフセットするため、深度もバックバッファ全体を覆う
    // ポストエフェクト用の固定解像度深度は別に保持する
    DXGI_SWAP_CHAIN_DESC1 swapDesc = {};
    HRESULT hr = swapChain_->GetDesc1(&swapDesc);
    ENGINE_ASSERT(SUCCEEDED(hr));
    D3D12_RESOURCE_DESC desc = depthStencilResource_->GetDesc();
    desc.Width = swapDesc.Width;
    desc.Height = swapDesc.Height;
    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_CLEAR_VALUE clear = {};
    clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    clear.DepthStencil.Depth = 1.0f;
    backBufferDepthResource_.Reset();
    hr = device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(&backBufferDepthResource_));
    ENGINE_ASSERT(SUCCEEDED(hr));
    if (!backBufferDsvHeap_) {
        backBufferDsvHeap_ = CreateDescriptorHeap(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false);
    }
    D3D12_DEPTH_STENCIL_VIEW_DESC view = {};
    view.Format = clear.Format;
    view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    device_->CreateDepthStencilView(backBufferDepthResource_.Get(), &view, GetBackBufferDsvHandle());
}

/** @brief バックバッファのRTVを生成する */
void DirectXCommon::CreateRTV() {
    // スワップチェーンへ描くのは、フレームの最後に色バッファを写す時だけ
    D3D12_RENDER_TARGET_VIEW_DESC rtvDesc = { };
    rtvDesc.Format = kSwapChainRtvFormat;
    rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;

    // RTV はヒープの先頭からバッファの順に並べる（PreDraw がバッファの番号で引く）
    D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvDescriptorHeap_->GetCPUDescriptorHandleForHeapStart();
    const UINT handleStep = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (UINT i = 0; i < kFrameCount; ++i) {
        const HRESULT hr = swapChain_->GetBuffer(i, IID_PPV_ARGS(&swapChainResources_[i]));
        ENGINE_ASSERT(SUCCEEDED(hr));
        rtvHandles_[i] = handle;
        device_->CreateRenderTargetView(swapChainResources_[i].Get(), &rtvDesc, rtvHandles_[i]);
        handle.ptr += handleStep;
    }
}

/** @brief GPUとの同期に使うフェンスとイベントを生成する */
void DirectXCommon::CreateFence() {
    HRESULT hr;
    fenceValue_ = 0;
    hr = device_->CreateFence(fenceValue_, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
    ENGINE_ASSERT(SUCCEEDED(hr));

    fenceEvent_ = CreateEvent(NULL, FALSE, FALSE, NULL);
    ENGINE_ASSERT(fenceEvent_ != nullptr);
}

} // namespace engine
