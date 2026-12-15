/**
 * @file ImageFilter.cpp
 * @brief ぼかし・輪郭・ディゾルブ・ノイズなどの画像フィルター（ImageFilter）の実装
 */
#include "ImageFilter.h"
#include "PipelineHelper.h"
#include "ResourceAlignment.h"
#include "GraphicsTuning.h"
#include "EngineAssert.h"
#include "TextureManager.h"
#include "WinApp.h"
#include <algorithm>
#include <cmath>
#include <iterator>

namespace engine::graphics {
namespace {

// ブラーのカーネル範囲
constexpr int kMaxBlurRadius = 8;
constexpr int kBlurKernelSize = 17;
constexpr float kMinGaussianSigma = 0.01f;
constexpr float kGaussianRadiusScale = 3.0f;
constexpr int kMaxRadialSamples = 128;
constexpr int kMaxNoiseOctaves = 8;
constexpr float kDefaultNoiseLacunarity = 2.0f;
constexpr engine::Vector4 kDefaultOutlineColor = { 0.0f, 0.0f, 0.0f, 1.0f };
constexpr engine::Vector4 kDefaultDissolveColor = { 1.0f, 0.5f, 0.0f, 1.0f };

}

using namespace Microsoft::WRL;

/** @brief SRGBで描いて読むオフスクリーンの描画先テクスチャを作る（RTVとSRVを1つずつ） */
static void CreateOffscreenTexture(
    ID3D12Device* device,
    SrvManager* srvManager,
    uint32_t width, uint32_t height,
    Microsoft::WRL::ComPtr<ID3D12Resource>& outTexture,
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>& outRtvHeap,
    D3D12_CPU_DESCRIPTOR_HANDLE& outRtvHandle,
    uint32_t& outSrvIndex) {
    // シーンをそのまま描き込むので、描画先のPSOと同じシーンの色バッファの形式にする
    pipelineHelper::CreateRenderTarget(device, srvManager, width, height, pipelineHelper::kSceneColorTargetFormats, pipelineHelper::kOffscreenClearColor,
        { outTexture, outRtvHeap, outRtvHandle, outSrvIndex });
}

// Initialize（分割ヘルパーを呼び出すだけ）

// ══════════════════════════════════════════════════════
// 初期化とリソース生成
// ══════════════════════════════════════════════════════

/** @brief オフスクリーンテクスチャ・定数バッファ・PSOを作成して初期化する */
void ImageFilter::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager) {
    dxCommon_ = dxCommon;
    ID3D12Device* device = dxCommon->GetDevice();
    const uint32_t width = WinApp::kClientWidth;
    const uint32_t height = WinApp::kClientHeight;

    CreateOffscreenTexture(device, srvManager, width, height,
        sceneTexture_, sceneRtvHeap_, sceneRtvHandle_, sceneSrvIndex_);
    // シーンの描き込み先の状態は、描画パスの宣言からRenderPassGraphが切り替える（作った直後は描画先の状態）
    dxCommon->GetResourceStateTracker().Register(sceneTexture_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET);
    CreateOffscreenTexture(device, srvManager, width, height,
        intermediateTexture_, intermediateRtvHeap_, intermediateRtvHandle_, intermediateSrvIndex_);

    depthSrvIndex_ = srvManager->Allocate();
    srvManager->CreateSrvForDepthTexture(depthSrvIndex_, dxCommon->GetDepthStencilResource());

    InitConstantBuffers(dxCommon, width, height);
    InitRootSignatures(dxCommon);
    InitPipelineStates(dxCommon);

    RebuildKernel();
}

// InitConstantBuffers各エフェクト用CBの作成とマップ

/** @brief 輪郭線の定数バッファを作り、1テクセルの大きさと調整値を入れる */
void ImageFilter::InitOutlineConstants(engine::DirectXCommon* dxCommon, float rw, float rh) {
    // アウトライン用CB（1スロット × 256バイト）
    outlineCbResource_ = dxCommon->CreateBufferResource(kConstantBufferAlignment);
    void* outlineMapped = nullptr;
    outlineCbResource_->Map(0, nullptr, &outlineMapped);
    outlineCb_ = reinterpret_cast<OutlineParams*>(outlineMapped);
    outlineCb_->texelSizeX = rw;
    outlineCb_->texelSizeY = rh;
    // 輪郭とみなす差のしきい値・線の強さ・色・深度差の効き方は調整値から読む
    outlineCb_->threshold = GraphicsTuning::Float("outline.threshold", kDefaultOutlineThreshold);
    outlineCb_->edgeStrength = GraphicsTuning::Float("outline.strength", kDefaultOutlineStrength);
    const Vector4 outlineColor = GraphicsTuning::Color("outline.color", kDefaultOutlineColor);
    outlineCb_->outlineR = outlineColor.x;
    outlineCb_->outlineG = outlineColor.y;
    outlineCb_->outlineB = outlineColor.z;
    outlineCb_->outlineA = outlineColor.w;
    outlineCb_->depthScale = GraphicsTuning::Float("outline.depthScale", kDefaultDepthScale);
}

/** @brief ディゾルブの定数バッファを作り、調整値を入れる */
void ImageFilter::InitDissolveConstants(engine::DirectXCommon* dxCommon) {
    // ディゾルブ用CB（1スロット × 256バイト）
    // ノイズマスクはApply()の初回Dissolve呼び出し時に遅延ロードする
    dissolveCbResource_ = dxCommon->CreateBufferResource(kConstantBufferAlignment);
    void* dissolveMapped = nullptr;
    dissolveCbResource_->Map(0, nullptr, &dissolveMapped);
    dissolveCb_ = reinterpret_cast<DissolveParams*>(dissolveMapped);
    // しきい値0は何も消えていない状態、消える境目に付ける縁の幅と色も読む
    dissolveCb_->threshold = GraphicsTuning::Float("dissolve.threshold", 0.0f, 0.0f, 1.0f);
    dissolveCb_->edgeWidth = GraphicsTuning::Positive("dissolve.edgeWidth", kDefaultDissolveEdgeWidth);
    const Vector4 dissolveColor = GraphicsTuning::Color("dissolve.edgeColor", kDefaultDissolveColor);
    dissolveCb_->edgeR = dissolveColor.x;
    dissolveCb_->edgeG = dissolveColor.y;
    dissolveCb_->edgeB = dissolveColor.z;
    dissolveCb_->edgeA = dissolveColor.w;
}

/** @brief ノイズの定数バッファを作り、調整値を入れる */
void ImageFilter::InitNoiseConstants(engine::DirectXCommon* dxCommon) {
    // プロシージャルノイズ用CB（1スロット × 256バイト）
    noiseGenCbResource_ = dxCommon->CreateBufferResource(kConstantBufferAlignment);
    void* noiseGenMapped = nullptr;
    noiseGenCbResource_->Map(0, nullptr, &noiseGenMapped);
    noiseGenCb_ = reinterpret_cast<NoiseGenParams*>(noiseGenMapped);
    // 模様の細かさ・重ねる回数・重ねるごとの弱め方と細かくし方を調整値から読む
    noiseGenCb_->scaleX = GraphicsTuning::Positive("noise.scaleX", kDefaultNoiseScale);
    noiseGenCb_->scaleY = GraphicsTuning::Positive("noise.scaleY", kDefaultNoiseScale);
    noiseGenCb_->seed = 0.0f;
    noiseGenCb_->octaves = GraphicsTuning::Int("noise.octaves", kDefaultNoiseOctaves, 1, kMaxNoiseOctaves);
    noiseGenCb_->persistence = GraphicsTuning::Float("noise.persistence", 0.5f, 0.0f, 1.0f);
    noiseGenCb_->lacunarity = GraphicsTuning::Positive("noise.lacunarity", kDefaultNoiseLacunarity);
    // 色の付け方と不透明度の初期値
    noiseGenCb_->colorMode = 0;
    noiseGenCb_->opacity = GraphicsTuning::Float("noise.opacity", 1.0f, 0.0f, 1.0f);
}

/** @brief 調整値を読み込み、ブラーやノイズなど各フィルタの定数バッファを作る */
void ImageFilter::InitConstantBuffers(DirectXCommon* dxCommon, uint32_t width, uint32_t height) {
    // ぼかし半径・ノイズの速さを調整値から読み、1テクセルの大きさを求める
    boxRadius_ = GraphicsTuning::Int("imageFilter.boxRadius", boxRadius_, 0, kMaxBlurRadius);
    gaussianSigma_ = GraphicsTuning::Float("imageFilter.gaussianSigma", gaussianSigma_, kMinGaussianSigma);
    noiseSpeed_ = GraphicsTuning::Float("noise.speed", noiseSpeed_);
    const float rw = 1.0f / float(width);
    const float rh = 1.0f / float(height);

    // ブラー用CB（HとVの2スロット × 256バイト = 512バイト）
    cbResource_ = dxCommon->CreateBufferResource(2 * kConstantBufferAlignment);
    // 毎フレーム書き換えられるよう、作ったバッファはずっとMapしたままにする
    void* mapped = nullptr;
    cbResource_->Map(0, nullptr, &mapped);
    // 前半を横方向、256バイト先の後半を縦方向のスロットとして使う
    cbH_ = reinterpret_cast<FilterParams*>(mapped);
    cbV_ = reinterpret_cast<FilterParams*>(reinterpret_cast<uint8_t*>(mapped) + kConstantBufferAlignment);
    // 横方向: 1テクセルの大きさと、x方向へずらす向き
    cbH_->texelSizeX = rw;
    cbH_->texelSizeY = rh;
    cbH_->dirX = 1.0f;
    cbH_->dirY = 0.0f;
    // 縦方向: 同じ大きさでy方向へずらす向き
    cbV_->texelSizeX = rw;
    cbV_->texelSizeY = rh;
    cbV_->dirX = 0.0f;
    cbV_->dirY = 1.0f;

    InitOutlineConstants(dxCommon, rw, rh);

    // ラジアルブラー用CB（1スロット × 256バイト）
    radialBlurCbResource_ = dxCommon->CreateBufferResource(kConstantBufferAlignment);
    void* radialMapped = nullptr;
    radialBlurCbResource_->Map(0, nullptr, &radialMapped);
    radialBlurCb_ = reinterpret_cast<RadialBlurParams*>(radialMapped);
    // 中心は画面の割合（0.5で画面中央）、サンプル数は多いほど滑らかで重い
    radialBlurCb_->centerX = GraphicsTuning::Float("radialBlur.centerX", 0.5f, 0.0f, 1.0f);
    radialBlurCb_->centerY = GraphicsTuning::Float("radialBlur.centerY", 0.5f, 0.0f, 1.0f);
    radialBlurCb_->strength = GraphicsTuning::Float("radialBlur.strength", kDefaultRadialStrength);
    radialBlurCb_->sampleCount = GraphicsTuning::Int("radialBlur.sampleCount", kDefaultRadialSampleCount, 1, kMaxRadialSamples);

    InitDissolveConstants(dxCommon);

    InitNoiseConstants(dxCommon);
}

// InitRootSignaturesブラー用・アウトライン用Root Signature作成

/** @brief 各フィルタで使うルートシグネチャを作る */
void ImageFilter::InitRootSignatures(DirectXCommon* dxCommon) {
    ID3D12Device* device = dxCommon->GetDevice();

    // 内部解像度の絵をバックバッファの大きさへ引き伸ばして描くので、点で拾うと粗くなる、線形で補間する
    D3D12_STATIC_SAMPLER_DESC sampler = pipelineHelper::MakePixelSampler(D3D12_FILTER_MIN_MAG_MIP_LINEAR,
        D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);

    // ブラー用Root Signature（b0 + t0）
    const D3D12_DESCRIPTOR_RANGE srvRange0 = pipelineHelper::MakeSrvRange(0); // t0

    D3D12_ROOT_PARAMETER blurParams[2] = { };
    blurParams[0] = pipelineHelper::MakeCbvParam(0, D3D12_SHADER_VISIBILITY_PIXEL);
    blurParams[1] = pipelineHelper::MakeSrvTableParam(&srvRange0, D3D12_SHADER_VISIBILITY_PIXEL);

    rootSignature_ = pipelineHelper::CreateRootSignature(device, blurParams, 2,
        &sampler, 1, D3D12_ROOT_SIGNATURE_FLAG_NONE);
    ENGINE_ASSERT(rootSignature_);

    // アウトライン / ディゾルブ用Root Signature（b0 + t0 + t1）
    const D3D12_DESCRIPTOR_RANGE srvRange1 = pipelineHelper::MakeSrvRange(1); // t1

    D3D12_ROOT_PARAMETER outlineParams[3] = { };
    outlineParams[0] = pipelineHelper::MakeCbvParam(0, D3D12_SHADER_VISIBILITY_PIXEL);
    outlineParams[1] = pipelineHelper::MakeSrvTableParam(&srvRange0, D3D12_SHADER_VISIBILITY_PIXEL);
    outlineParams[2] = pipelineHelper::MakeSrvTableParam(&srvRange1, D3D12_SHADER_VISIBILITY_PIXEL);

    outlineRootSignature_ = pipelineHelper::CreateRootSignature(device, outlineParams, _countof(outlineParams),
        &sampler, 1, D3D12_ROOT_SIGNATURE_FLAG_NONE);
    ENGINE_ASSERT(outlineRootSignature_);
}

// InitPipelineStatesシェーダーコンパイル + 全PSO作成

/** @brief 各フィルタのシェーダーをコンパイルしてパイプラインステートを作る */
void ImageFilter::InitPipelineStates(DirectXCommon* dxCommon) {
    ID3D12Device* device = dxCommon->GetDevice();

    Microsoft::WRL::ComPtr<IDxcBlob> vsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/FullscreenVS.hlsl", L"vs_6_0");
    Microsoft::WRL::ComPtr<IDxcBlob> boxPsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/KernelFilterPS.hlsl", L"ps_6_0");
    Microsoft::WRL::ComPtr<IDxcBlob> gaussianPsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/GaussianFilterPS.hlsl", L"ps_6_0");
    Microsoft::WRL::ComPtr<IDxcBlob> prewittPsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/PrewittEdgePS.hlsl", L"ps_6_0");
    Microsoft::WRL::ComPtr<IDxcBlob> depthOlPsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/DepthOutlinePS.hlsl", L"ps_6_0");
    Microsoft::WRL::ComPtr<IDxcBlob> radialBlurPsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/RadialBlurPS.hlsl", L"ps_6_0");
    Microsoft::WRL::ComPtr<IDxcBlob> dissolvePsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/DissolvePS.hlsl", L"ps_6_0");
    Microsoft::WRL::ComPtr<IDxcBlob> noiseGenPsBlob = dxCommon->GetShaderCompiler().CompileShader(L"Resources/shaders/postprocess/NoisePS.hlsl", L"ps_6_0");

    // 共通PSOベース（深度なし、カリングなし、フルスクリーントライアングル）
    D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = pipelineHelper::MakeFullscreenPsoDesc();
    psoDesc.VS = { vsBlob->GetBufferPointer(), vsBlob->GetBufferSize() };

    auto createPSO = [&](ID3D12RootSignature* sig, IDxcBlob* ps, ComPtr<ID3D12PipelineState>& out) {
        psoDesc.pRootSignature = sig;
        psoDesc.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
        out = pipelineHelper::CreateGraphicsPipeline(device, psoDesc);
    };

    // rootSignature_（b0 + t0）を使うPSO
    createPSO(rootSignature_.Get(), boxPsBlob.Get(), boxPso_);
    createPSO(rootSignature_.Get(), gaussianPsBlob.Get(), gaussianPso_);
    createPSO(rootSignature_.Get(), prewittPsBlob.Get(), prewittPso_);
    createPSO(rootSignature_.Get(), radialBlurPsBlob.Get(), radialBlurPso_);
    createPSO(rootSignature_.Get(), noiseGenPsBlob.Get(), noiseGenPso_);

    // outlineRootSignature_（b0 + t0 + t1）を使うPSO
    createPSO(outlineRootSignature_.Get(), depthOlPsBlob.Get(), depthOutlinePso_);
    createPSO(outlineRootSignature_.Get(), dissolvePsBlob.Get(), dissolvePso_);
}

// ══════════════════════════════════════════════════════
// 終了と共通描画
// ══════════════════════════════════════════════════════

/** @brief 定数バッファのマップを解除してGPUリソースをすべて解放する */
void ImageFilter::Finalize() {
    // 書き込み先を開いたままの定数バッファは閉じてから解放する
    auto releaseMapped = [](Microsoft::WRL::ComPtr<ID3D12Resource>& resource, auto*& mapped) {
        if (mapped) {
            resource->Unmap(0, nullptr);
            mapped = nullptr;
        }
        resource.Reset();
    };
    releaseMapped(noiseGenCbResource_, noiseGenCb_);
    releaseMapped(dissolveCbResource_, dissolveCb_);
    releaseMapped(radialBlurCbResource_, radialBlurCb_);
    releaseMapped(outlineCbResource_, outlineCb_);
    // 横と縦のぼかしは1つのバッファを2つに区切って使っている
    releaseMapped(cbResource_, cbH_);
    cbV_ = nullptr;

    // パイプライン・ルートシグネチャ・描画先を解放する
    noiseGenPso_.Reset();
    dissolvePso_.Reset();
    radialBlurPso_.Reset();
    depthOutlinePso_.Reset();
    outlineRootSignature_.Reset();
    prewittPso_.Reset();
    gaussianPso_.Reset();
    boxPso_.Reset();
    rootSignature_.Reset();
    intermediateRtvHeap_.Reset();
    intermediateTexture_.Reset();
    sceneRtvHeap_.Reset();
    if (dxCommon_ != nullptr) {
        dxCommon_->GetResourceStateTracker().Unregister(sceneTexture_.Get());
    }
    sceneTexture_.Reset();
}

/**
 * @brief オフスクリーンテクスチャをレンダーターゲットとしてバインドしてシーン描画を開始する
 * @note 描画先の状態への切り替えは、このパスの宣言からRenderPassGraphが入れる
 */
void ImageFilter::BeginScene() {
    pipelineHelper::BindSceneTarget(dxCommon_, sceneRtvHandle_);
}

/**
 * @brief シーン描画を終了する
 * @note 読む状態への切り替えは、合成するパスの宣言からRenderPassGraphが入れるので、ここでは何もしない
 */
void ImageFilter::EndScene() {
}

/** @brief 現在のモードに応じたフィルターをバックバッファに適用する */
void ImageFilter::Apply(SrvManager* srvManager) {
    auto* cmd = dxCommon_->GetCommandList();

    D3D12_VIEWPORT vp = dxCommon_->GetBackBufferViewport();
    D3D12_RECT scissor = dxCommon_->GetBackBufferScissorRect();
    D3D12_CPU_DESCRIPTOR_HANDLE backRtv = dxCommon_->GetCurrentBackBufferHandle();

    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    GetFilterMode(mode_).Apply(*this, cmd, srvManager, vp, scissor, backRtv);
}

// Filter Mode Strategy  ModeごとのApply実装

// ══════════════════════════════════════════════════════
// フィルタ方式別の描画
// ══════════════════════════════════════════════════════

/** @brief Prewittのエッジ検出（輝度ベース）を1パスでバックバッファへ描く */
void ImageFilter::PrewittEdgeFilterMode::Apply(ImageFilter& filter, ID3D12GraphicsCommandList* cmd, SrvManager* srvManager,
    const D3D12_VIEWPORT& vp, const D3D12_RECT& scissor, D3D12_CPU_DESCRIPTOR_HANDLE backRtv) const {
    // Prewittエッジ検出（輝度ベース）  シングルパス
    pipelineHelper::BindFullscreenPass(cmd, filter.rootSignature_.Get(), filter.prewittPso_.Get(),
        backRtv, vp, scissor, filter.outlineCbResource_->GetGPUVirtualAddress(),
        srvManager->GetGPUDescriptorHandle(filter.sceneSrvIndex_));
    pipelineHelper::DrawFullscreenTriangle(cmd);
}

/** @brief 深度バッファをSRV状態に一時遷移させ、シーンと深度の2テクスチャからアウトラインを描画する */
void ImageFilter::DepthOutlineFilterMode::Apply(ImageFilter& filter, ID3D12GraphicsCommandList* cmd, SrvManager* srvManager,
    const D3D12_VIEWPORT& vp, const D3D12_RECT& scissor, D3D12_CPU_DESCRIPTOR_HANDLE backRtv) const {
    // 深度ベースアウトライン  シングルパス、深度バリア付き
    auto* depthRes = filter.dxCommon_->GetDepthStencilResource();
    DirectXCommon::TransitionBarrier(cmd, depthRes,
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    pipelineHelper::BindFullscreenPass(cmd, filter.outlineRootSignature_.Get(), filter.depthOutlinePso_.Get(),
        backRtv, vp, scissor, filter.outlineCbResource_->GetGPUVirtualAddress(),
        srvManager->GetGPUDescriptorHandle(filter.sceneSrvIndex_));
    cmd->SetGraphicsRootDescriptorTable(pipelineHelper::fullscreenRootSlot::kAuxiliaryTexture, srvManager->GetGPUDescriptorHandle(filter.depthSrvIndex_));
    pipelineHelper::DrawFullscreenTriangle(cmd);

    DirectXCommon::TransitionBarrier(cmd, depthRes,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_DEPTH_WRITE);
}

/** @brief シーンテクスチャに対して放射状サンプリングでブラーをかけて描画する */
void ImageFilter::RadialBlurFilterMode::Apply(ImageFilter& filter, ID3D12GraphicsCommandList* cmd, SrvManager* srvManager,
    const D3D12_VIEWPORT& vp, const D3D12_RECT& scissor, D3D12_CPU_DESCRIPTOR_HANDLE backRtv) const {
    // ラジアルブラー  シングルパス
    pipelineHelper::BindFullscreenPass(cmd, filter.rootSignature_.Get(), filter.radialBlurPso_.Get(),
        backRtv, vp, scissor, filter.radialBlurCbResource_->GetGPUVirtualAddress(),
        srvManager->GetGPUDescriptorHandle(filter.sceneSrvIndex_));
    pipelineHelper::DrawFullscreenTriangle(cmd);
}

/** @brief ノイズマスクテクスチャ（初回使用時に遅延ロード）をt1にバインドして溶解境界を描画する */
void ImageFilter::DissolveFilterMode::Apply(ImageFilter& filter, ID3D12GraphicsCommandList* cmd, SrvManager* srvManager,
    const D3D12_VIEWPORT& vp, const D3D12_RECT& scissor, D3D12_CPU_DESCRIPTOR_HANDLE backRtv) const {
    // ディゾルブ  シングルパス、ノイズマスクをt1にバインド
    // TextureManagerが初期化済みになってから初回ロード
    if (filter.noiseSrvIndex_[0] == UINT32_MAX) {
        auto* texMgr = TextureManager::GetInstance();
        texMgr->LoadTexture("Resources/Effects/noise0.png");
        texMgr->LoadTexture("Resources/Effects/noise1.png");
        filter.noiseSrvIndex_[0] = texMgr->GetTextureIndexByFilePath("Resources/Effects/noise0.png");
        filter.noiseSrvIndex_[1] = texMgr->GetTextureIndexByFilePath("Resources/Effects/noise1.png");
    }
    uint32_t maskSrv = filter.noiseSrvIndex_[filter.dissolveMaskIndex_];
    pipelineHelper::BindFullscreenPass(cmd, filter.outlineRootSignature_.Get(), filter.dissolvePso_.Get(),
        backRtv, vp, scissor, filter.dissolveCbResource_->GetGPUVirtualAddress(),
        srvManager->GetGPUDescriptorHandle(filter.sceneSrvIndex_));
    cmd->SetGraphicsRootDescriptorTable(pipelineHelper::fullscreenRootSlot::kAuxiliaryTexture, srvManager->GetGPUDescriptorHandle(maskSrv));
    pipelineHelper::DrawFullscreenTriangle(cmd);
}

/** @brief アニメーション有効時はseedを毎フレーム加算してからノイズを描画する */
void ImageFilter::NoiseGenFilterMode::Apply(ImageFilter& filter, ID3D12GraphicsCommandList* cmd, SrvManager* srvManager,
    const D3D12_VIEWPORT& vp, const D3D12_RECT& scissor, D3D12_CPU_DESCRIPTOR_HANDLE backRtv) const {
    // プロシージャルノイズ  シングルパス（シーンに重ね合わせ）
    // アニメーション  毎フレームseedを加算して乱数パターンを変化させる
    if (filter.animateNoise_) {
        filter.noiseTime_ += filter.noiseSpeed_;
        filter.noiseGenCb_->seed = filter.noiseManualSeed_ + filter.noiseTime_;
    } else {
        filter.noiseGenCb_->seed = filter.noiseManualSeed_;
    }
    pipelineHelper::BindFullscreenPass(cmd, filter.rootSignature_.Get(), filter.noiseGenPso_.Get(),
        backRtv, vp, scissor, filter.noiseGenCbResource_->GetGPUVirtualAddress(),
        srvManager->GetGPUDescriptorHandle(filter.sceneSrvIndex_));
    pipelineHelper::DrawFullscreenTriangle(cmd);
}

/** @brief 水平パス（sceneTexture→intermediateTexture）→垂直パス（intermediateTexture→backbuffer）の順に描画する */
void ImageFilter::BoxGaussianFilterMode::Apply(ImageFilter& filter, ID3D12GraphicsCommandList* cmd, SrvManager* srvManager,
    const D3D12_VIEWPORT& vp, const D3D12_RECT& scissor, D3D12_CPU_DESCRIPTOR_HANDLE backRtv) const {
    // Box / Gaussian水平→垂直の2パス
    cmd->SetGraphicsRootSignature(filter.rootSignature_.Get());
    cmd->SetPipelineState(PipelineCache::Resolve(GetPipeline(filter)));

    // Pass 1: 水平（sceneTexture → intermediateTexture、内部解像度は固定のまま）
    if (!filter.isIntermediateFirstFrame_) {
        DirectXCommon::TransitionBarrier(cmd, filter.intermediateTexture_.Get(),
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
    filter.isIntermediateFirstFrame_ = false;

    cmd->OMSetRenderTargets(1, &filter.intermediateRtvHandle_, FALSE, nullptr);
    pipelineHelper::SetClientViewportAndScissor(cmd);
    cmd->SetGraphicsRootConstantBufferView(pipelineHelper::fullscreenRootSlot::kConstants, filter.cbResource_->GetGPUVirtualAddress());
    cmd->SetGraphicsRootDescriptorTable(pipelineHelper::fullscreenRootSlot::kTexture, srvManager->GetGPUDescriptorHandle(filter.sceneSrvIndex_));
    pipelineHelper::DrawFullscreenTriangle(cmd);

    DirectXCommon::TransitionBarrier(cmd, filter.intermediateTexture_.Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    // Pass 2: 垂直（intermediateTexture → backbuffer）
    cmd->OMSetRenderTargets(1, &backRtv, FALSE, nullptr);
    pipelineHelper::SetViewportAndScissor(cmd, vp, scissor);
    cmd->SetGraphicsRootConstantBufferView(pipelineHelper::fullscreenRootSlot::kConstants, filter.cbResource_->GetGPUVirtualAddress() + kConstantBufferAlignment);
    cmd->SetGraphicsRootDescriptorTable(pipelineHelper::fullscreenRootSlot::kTexture, srvManager->GetGPUDescriptorHandle(filter.intermediateSrvIndex_));
    pipelineHelper::DrawFullscreenTriangle(cmd);
}

// ══════════════════════════════════════════════════════
// フィルタ選択とカーネル更新
// ══════════════════════════════════════════════════════

/** @brief 指定モードに対応するフィルタ処理（IFilterModeの実装）を返す */
const ImageFilter::IFilterMode& ImageFilter::GetFilterMode(Mode mode) {
    static BoxFilterMode sBox;
    static GaussianFilterMode sGaussian;
    static PrewittEdgeFilterMode sPrewittEdge;
    static DepthOutlineFilterMode sDepthOutline;
    static RadialBlurFilterMode sRadialBlur;
    static DissolveFilterMode sDissolve;
    static NoiseGenFilterMode sNoiseGen;
    // Modeの並び順（BoxとGaussianはカーネルの重みが違うだけで同じ2パス処理）
    static const IFilterMode* const kModes[] = {
        &sBox, // Box
        &sGaussian, // Gaussian
        &sPrewittEdge, // PrewittEdge
        &sDepthOutline, // DepthOutline
        &sRadialBlur, // RadialBlur
        &sDissolve, // Dissolve
        &sNoiseGen, // NoiseGen
    };
    const size_t index = static_cast<size_t>(mode);
    return index < std::size(kModes) ? *kModes[index] : sBox;
}

// カーネル重みの計算（Box / Gaussianのみ）

/** @brief ブラーを使うモードのとき、半径とシグマからカーネルの重みを作り直す */
void ImageFilter::RebuildKernel() {
    if (!cbH_) {
        return;
    }
    if (!GetFilterMode(mode_).UsesBlurKernel()) {
        return;
    }

    // 選択した方式が半径と重みの生成を担当する
    float weights[kBlurKernelSize] = {};
    const int r = GetFilterMode(mode_).BuildKernel(*this, weights);

    // 横と縦の両方のぼかし用定数バッファへ同じ重みを書く
    cbH_->radius = r;
    cbV_->radius = r;
    for (int i = 0; i <= 2 * r; ++i) {
        cbH_->kernel[i] = weights[i];
        cbV_->kernel[i] = weights[i];
    }
}

/** @brief ボックスぼかしの片側のサンプル数を指定しぼかしモードなら重みを再計算する */
void ImageFilter::SetRadius(int r) {
    boxRadius_ = r;
    RebuildKernel();
}

/** @brief ガウス分布の広がりを指定しぼかしモードなら重みを再計算する */
void ImageFilter::SetSigma(float s) {
    gaussianSigma_ = s;
    RebuildKernel();
}

/** @brief 均等な重みを書き込み半径を返す */
int ImageFilter::BoxFilterMode::BuildKernel(const ImageFilter& filter, float* weights) const {
    // 中心と左右のサンプルへ均等に重みを配る
    const int radius = std::clamp(filter.boxRadius_, 0, kMaxBlurRadius);
    const float weight = 1.0f / float(2 * radius + 1);
    for (int index = 0; index <= 2 * radius; ++index) {
        weights[index] = weight;
    }
    return radius;
}

/** @brief 合計1の正規分布の重みを書き込み半径を返す */
int ImageFilter::GaussianFilterMode::BuildKernel(const ImageFilter& filter, float* weights) const {
    // 正規分布の重みを求め合計が1になるよう割る
    const float sigma = (std::max)(filter.gaussianSigma_, kMinGaussianSigma);
    const int radius = std::clamp(static_cast<int>(sigma * kGaussianRadiusScale), 1, kMaxBlurRadius);
    const float variance = 2.0f * sigma * sigma;
    float total = 0.0f;
    for (int index = 0; index <= 2 * radius; ++index) {
        const float distance = float(index - radius);
        weights[index] = std::exp(-(distance * distance) / variance);
        total += weights[index];
    }
    for (int index = 0; index <= 2 * radius; ++index) {
        weights[index] /= total;
    }
    return radius;
}

} // namespace engine::graphics
