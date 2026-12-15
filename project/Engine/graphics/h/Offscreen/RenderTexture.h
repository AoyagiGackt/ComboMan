/**
 * @file RenderTexture.h
 * @brief オフスクリーン描画用のレンダーテクスチャ（RenderTexture）の宣言
 */
#pragma once
#include "DirectXCommon.h"
#include "SrvManager.h"
#include <wrl/client.h>
#include "DeferredReleaseQueue.h"
namespace engine::graphics {

/** @brief オフスクリーン描画に使うテクスチャとビューを管理する */
class RenderTexture {
public:
    /**
     * @brief 指定サイズのRTV/SRV兼用テクスチャ（RGBA8_UNORM）を確保する
     * @param dxCommon   デバイス取得に使うDirectX基盤
     * @param srvManager SRV確保に使うSrvManager（Finalizeでも同じインスタンスを渡すこと）
     * @param width      テクスチャ幅（ピクセル）
     * @param height     テクスチャ高さ（ピクセル）
     */
    void Initialize(engine::DirectXCommon* dxCommon, SrvManager* srvManager, uint32_t width, uint32_t height);
    /**
     * @brief レンダーターゲットとして設定してビューポート/シザーを適用して赤でクリアする
     * @note 2回目以降はPIXEL_SHADER_RESOURCE → RENDER_TARGETのバリアを行う
     */
    void BeginRendering();
    /**
     * @brief 描画を終え、リソース状態をRENDER_TARGETからPIXEL_SHADER_RESOURCEへ遷移する
     */
    void EndRendering();

    /** @brief 確保したSRVインデックスをSrvManagerへ返却する（再生成前・破棄前に呼ぶこと） */
    void Finalize(SrvManager* srvManager);

    /** @brief SRVの番号を返す */
    uint32_t GetSrvIndex() const {
        return srvIndex_;
    }

private:
    engine::DirectXCommon* dxCommon_ = nullptr;
    DeferredComPtr<ID3D12Resource> resource_;
    DeferredComPtr<ID3D12DescriptorHeap> rtvHeap_;
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle_ = { };
    uint32_t srvIndex_ = 0;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    bool isFirstFrame_ = true;
};

} // namespace engine::graphics
