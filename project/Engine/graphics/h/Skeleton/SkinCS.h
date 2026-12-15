/**
 * @file SkinCS.h
 * @brief スキニングをコンピュートシェーダーで計算する処理（SkinCS）の宣言
 */
#pragma once
#include "DirectXCommon.h"
#include <d3d12.h>
#include <wrl/client.h>
#include "DeferredReleaseQueue.h"
namespace engine::graphics {

// Compute ShaderによるGPUスキニングを管理するクラス
// データフロー
//   元の頂点バッファ(SRV, t0)
//   × スキニングパレット(CBV, b0)
//   → 計算済み頂点バッファ(UAV, u0)
//   → 描画パスでVBVの頂点バッファとして使用
// 使い方
//   1. Initialize()で初期化
//   2. 毎フレームUpdate()より後でDispatch()を呼ぶ
//   3. Draw()でGetOutputVBV()をIASetVertexBuffersに渡す
/**
 * @brief Compute Shaderでボーン変形を計算して結果を頂点バッファとして出力するクラス
 */
class SkinCS {
public:
    // 出力頂点レイアウトModelCommonの入力レイアウトと完全一致
    // POSITION + TEXCOORD + NORMAL + TANGENTの順に格納する
    /**
     * @brief SkinningCS.hlslが書き込む変形後頂点1個分のレイアウト（接線を含む48バイト）
     */
    struct OutputVertex {
        /** @brief 変形後の同次座標 */
        float position[4]; // 16バイト
        /** @brief 元の頂点から引き継ぐUV座標 */
        float texcoord[2]; //  8バイト
        /** @brief スキン行列で変換した法線 */
        float normal[3]; // 12バイト
        /** @brief 法線と直交する接線 */
        float tangent[3];
    };

    /** @brief 標準頂点を構成する浮動小数点要素数 */
    static constexpr size_t kOutputFloatCount = 12;
    static_assert(sizeof(OutputVertex) == sizeof(float) * kOutputFloatCount);

    // inputBuffer   SkinnedModel::GetVertexResource()を渡す(GENERIC_READ状態)
    // vertexCount   SkinnedModel::GetVertexCount()
    /** @brief スキニング計算用のコンピュートシェーダーの資源を用意する */
    void Initialize(engine::DirectXCommon* dxCommon,
        ID3D12Resource* inputBuffer,
        UINT vertexCount);

    // スキニング計算をDispatchする、Draw()より前に呼ぶこと
    // paletteCBAddressは、フレーム領域へ転送済みのパレットを指す
    /** @brief スキニング計算をコマンドリストに積む */
    void Dispatch(ID3D12GraphicsCommandList* cmd,
        D3D12_GPU_VIRTUAL_ADDRESS paletteCBAddress);

    // 計算済み頂点バッファのビューを返すIASetVertexBuffersに渡す
    const D3D12_VERTEX_BUFFER_VIEW& GetOutputVBV() const {
        return outputVBV_;
    }

private:
    /** @brief スキニング計算用のルートシグネチャを作る */
    void CreateComputeRootSignature(ID3D12Device* device);
    Microsoft::WRL::ComPtr<ID3D12RootSignature> csRootSig_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> csPSO_;

    // CS出力バッファ(DEFAULT heap, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)
    DeferredComPtr<ID3D12Resource> outputBuffer_;
    D3D12_VERTEX_BUFFER_VIEW outputVBV_ { };

    D3D12_GPU_VIRTUAL_ADDRESS inputGpuVA_ = 0; // 入力バッファのGPU VA
    UINT vertexCount_ = 0;

    // 2フレーム目以降、Dispatch前にVERTEX_AND_CONSTANT_BUFFER → UAVの遷移が必要
    bool needsPreTransition_ = false;
};

} // namespace engine::graphics
