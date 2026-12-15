/**
 * @file ImpactRadialBlurEffect.cpp
 * @brief ImpactRadialBlurEffectのバックバッファのキャプチャと放射状ブラーの描き戻しを実装するファイル
 */
#include "ImpactRadialBlurEffect.h"
#include "FrameUploadAllocator.h"
#include "PipelineHelper.h"
#include "EngineAssert.h"
#include "WinApp.h"

namespace engine::graphics {
using namespace Microsoft::WRL;

/** @brief 放射ブラーの描画資源を用意する */
void ImpactRadialBlurEffect::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager) {
    ENGINE_ASSERT(dxCommon);
    ENGINE_ASSERT(srvManager);
    dxCommon_ = dxCommon;
    srvManager_ = srvManager;

    params_ = RadialBlurParams { };

    // キャプチャテクスチャ（バックバッファと同フォーマット・同サイズ）
    captureTexture_ = pipelineHelper::CreateBackBufferCopyTexture(dxCommon_, srvManager_, captureSrvIndex_);

    CreatePipeline();
}

/** @brief ブラーの中心（画面UV 0〜1）と強さを設定する（強さ0で描画しない） */
void ImpactRadialBlurEffect::SetParams(float centerU, float centerV, float strength, int sampleCount) {
    strength_ = strength;
    params_ = { centerU, centerV, strength, sampleCount };
}

/** @brief バックバッファをキャプチャしてブラーを掛けて描き戻す（3D描画の後、UIの前に呼ぶ） */
void ImpactRadialBlurEffect::CaptureAndApply() {
    if (!IsActive()) {
        return;
    }
    // 前のフレームの描画が読んでいる値を書き換えないよう、描くたびにフレームごとの領域へ写す
    const D3D12_GPU_VIRTUAL_ADDRESS constants = dxCommon_->GetFrameUploadAllocator().Allocate(&params_, sizeof(params_));
    pipelineHelper::CaptureAndDrawFullscreen(true, dxCommon_, srvManager_, captureTexture_,
        rootSignature_.Get(), pipelineState_.Get(), constants, captureSrvIndex_);
}

/** @brief 放射ブラー用のパイプラインを生成する */
void ImpactRadialBlurEffect::CreatePipeline() {
    rootSignature_ = pipelineHelper::CreateCapturedFullscreenSignature(dxCommon_->GetDevice());
    ENGINE_ASSERT(rootSignature_);
    pipelineState_ = pipelineHelper::CreateFullscreenPipeline(dxCommon_, rootSignature_.Get(),
        L"Resources/shaders/postprocess/RadialBlurPS.hlsl", BlendMode::kNone);
}

} // namespace engine::graphics
