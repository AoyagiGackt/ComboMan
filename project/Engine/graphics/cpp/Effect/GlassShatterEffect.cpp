/**
 * @file GlassShatterEffect.cpp
 * @brief 画面がガラスのように割れる演出（GlassShatterEffect）の実装
 */
#include "GlassShatterEffect.h"
#include "FrameUploadAllocator.h"
#include "PipelineHelper.h"
#include "GraphicsTuning.h"
#include "EngineAssert.h"
#include "SrvManager.h"
#include "WinApp.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

namespace engine::graphics {
namespace {

// 演出時間の下限
constexpr float kMinDuration = 0.01f;
// 斬線で割る時の、分離が終わる時刻と破片ごとの落下の遅れの上限（どちらも演出全体に対する割合）
constexpr float kMaxPhaseEnd = 0.99f;
constexpr float kMaxFallDelay = 0.95f;
// 破片の中心を求める時に画面を区切る細かさと、シェーダーと同じ画面の縦横比
constexpr int kPieceGridX = 192;
constexpr int kPieceGridY = 108;
constexpr float kShaderAspect = 16.0f / 9.0f;
constexpr float kHalf = 0.5f;

/** @brief 斬線の破片1つぶんの集計（区切った点の数と位置の合計） */
struct PieceAccumulator {
    int count = 0;
    float sumU = 0.0f;
    float sumV = 0.0f;
};

}

using namespace Microsoft::WRL;

/** @brief PSO・定数バッファ等を初期化する */
void GlassShatterEffect::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager) {
    dxCommon_ = dxCommon;
    srvManager_ = srvManager;
    ID3D12Device* device = dxCommon_->GetDevice();

    // 演出の見た目の調整値
    params_ = ShatterParams { };
    params_.crackWidth = GraphicsTuning::Float("glassShatter.crackWidth", params_.crackWidth);
    params_.impactU = GraphicsTuning::Float("glassShatter.impactU", params_.impactU, 0.0f, 1.0f);
    params_.impactV = GraphicsTuning::Float("glassShatter.impactV", params_.impactV, 0.0f, 1.0f);
    params_.shardSpeed = GraphicsTuning::Float("glassShatter.shardSpeed", params_.shardSpeed);
    duration_ = GraphicsTuning::Float("glassShatter.duration", kDefaultDuration, kMinDuration);

    // 斬線で割る時の分離と落下の見た目を読み、初期化前に設定された斬線も反映し直す
    params_.cutSeparateEnd = GraphicsTuning::Float("glassShatter.cutSeparateEnd", params_.cutSeparateEnd, kMinDuration, kMaxPhaseEnd);
    params_.cutSlide = GraphicsTuning::Float("glassShatter.cutSlide", params_.cutSlide);
    params_.cutGlowWidth = GraphicsTuning::Positive("glassShatter.cutGlowWidth", params_.cutGlowWidth);
    params_.cutGlowStrength = GraphicsTuning::Float("glassShatter.cutGlowStrength", params_.cutGlowStrength);
    params_.cutFallDelay = GraphicsTuning::Float("glassShatter.cutFallDelay", params_.cutFallDelay, 0.0f, kMaxFallDelay);
    params_.cutSpread = GraphicsTuning::Float("glassShatter.cutSpread", params_.cutSpread);
    SetCutLines(cutLines_);

    // フリーズテクスチャ（バックバッファと同フォーマット）
    freezeTexture_ = pipelineHelper::CreateBackBufferCopyTexture(dxCommon_, srvManager_, freezeSrvIndex_);

    rootSignature_ = pipelineHelper::CreateCapturedFullscreenSignature(device);
    ENGINE_ASSERT(rootSignature_);
    pipelineState_ = pipelineHelper::CreateFullscreenPipeline(dxCommon_, rootSignature_.Get(),
        L"Resources/shaders/postprocess/GlassShatterPS.hlsl", BlendMode::kAlpha);
}

/** @brief GPUリソースを解放する */
void GlassShatterEffect::Finalize() {
    pipelineState_.Reset();
    rootSignature_.Reset();
    freezeTexture_.Reset();
    // 場面を開き直すたびにSRVの空きが減らないよう番号を返す
    if (freezeSrvIndex_ != UINT32_MAX) {
        srvManager_->Free(freezeSrvIndex_);
        freezeSrvIndex_ = UINT32_MAX;
    }
}

/** @brief 内部タイマーを進める（毎フレーム呼ぶ） */
void GlassShatterEffect::Update(float dt) {
    if (!active_ || finished_) {
        return;
    }

    timer_ += dt;
    float t = timer_ / duration_;

    if (t >= 1.0f) {
        t = 1.0f;
        finished_ = true;
        active_ = false;
    }

    params_.time = t;
}

/** @brief ゲーム画面をキャプチャする（全シーン描画直後、Apply()の前に一度だけ呼ぶ） */
void GlassShatterEffect::CaptureFrame() {
    if (!freezeTexture_ || !captureNeeded_) {
        return;
    }

    MatchFreezeTextureToSource();
    auto* cmd = dxCommon_->GetCommandList();

    // 写す元 → COPY_SOURCE、フリーズテクスチャ → COPY_DEST（写した後はどちらも元の状態へ戻る）
    pipelineHelper::CaptureRenderTarget(cmd, CaptureSource(), freezeTexture_.Get());

    captureNeeded_ = false;
}

/** @brief 画面を写す元（オフスクリーンへ描いていればそのテクスチャ、無ければバックバッファ） */
ID3D12Resource* GlassShatterEffect::CaptureSource() const {
    return sceneTexture_ != nullptr ? sceneTexture_ : dxCommon_->GetCurrentBackBufferResource();
}

/** @brief 画面を撮る写し先を写す元と同じ大きさにして絵がある範囲を覚える */
void GlassShatterEffect::MatchFreezeTextureToSource() {
    // 写し先の形式はいつもバックバッファに合わせる（オフスクリーンもシーンの色バッファと同じ形式なのでそのまま写せる）
    const D3D12_RESOURCE_DESC backDesc = dxCommon_->GetCurrentBackBufferResource()->GetDesc();
    const D3D12_RESOURCE_DESC sourceDesc = CaptureSource()->GetDesc();
    const D3D12_RESOURCE_DESC freezeDesc = freezeTexture_->GetDesc();
    if (sourceDesc.Width != freezeDesc.Width || sourceDesc.Height != freezeDesc.Height) {
        // 前のフレームの描画が古い写し先を読み終えてから作り直す（同じSRVの番号を使い回す）
        dxCommon_->WaitForGpu();
        D3D12_RESOURCE_DESC desc = pipelineHelper::MakeRenderTextureDesc(
            static_cast<UINT>(sourceDesc.Width), sourceDesc.Height, backDesc.Format);
        desc.Flags = D3D12_RESOURCE_FLAG_NONE; // コピー先なので描画先にはしない
        D3D12_HEAP_PROPERTIES heap { };
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        const HRESULT hr = dxCommon_->GetDevice()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&texture));
        ENGINE_ASSERT(SUCCEEDED(hr));
        freezeTexture_ = texture;
        srvManager_->CreateSrvForTexture2D(freezeSrvIndex_, freezeTexture_.Get(), backDesc.Format, 1);
    }

    if (sceneTexture_ != nullptr) {
        // オフスクリーンは内部解像度の絵で全面が埋まっている
        params_.captureRect = { 0.0f, 0.0f, 1.0f, 1.0f };
        return;
    }
    // 絵は内部解像度の縦横比のまま、バックバッファの中に余白を付けて描かれている
    const D3D12_VIEWPORT viewport = dxCommon_->GetBackBufferViewport();
    const float width = static_cast<float>(backDesc.Width);
    const float height = static_cast<float>(backDesc.Height);
    params_.captureRect = { viewport.TopLeftX / width, viewport.TopLeftY / height,
        viewport.Width / width, viewport.Height / height };
}

/** @brief バックバッファ上にエフェクトを重ねて描画する（シーン描画後に呼ぶ） */
void GlassShatterEffect::Apply() {
    if (!active_ || captureNeeded_) {
        return;
    }

    auto* cmd = dxCommon_->GetCommandList();

    // 割れた破片は絵を描き込んでいる先へ深度なしで描く（色の加工中はオフスクリーンへ描き、加工も破片に掛かる）
    if (sceneTexture_ != nullptr) {
        cmd->OMSetRenderTargets(1, &sceneRtv_, FALSE, nullptr);
        pipelineHelper::SetClientViewportAndScissor(cmd);
    } else {
        pipelineHelper::BindBackBufferTarget(dxCommon_, cmd);
    }

    // SrvManagerのヒープをバインド（他の描画が上書きしている可能性があるため再セット）
    if (srvManager_) {
        ID3D12DescriptorHeap* heaps[] = { srvManager_->GetSrvDescriptorHeap() };
        cmd->SetDescriptorHeaps(1, heaps);
    }

    cmd->SetGraphicsRootSignature(rootSignature_.Get());
    cmd->SetPipelineState(PipelineCache::Resolve(pipelineState_.Get()));
    // 前のフレームの描画が読んでいる値を書き換えないよう、描くたびにフレームごとの領域へ写す
    cmd->SetGraphicsRootConstantBufferView(pipelineHelper::fullscreenRootSlot::kConstants,
        dxCommon_->GetFrameUploadAllocator().Allocate(&params_, sizeof(params_)));

    if (srvManager_ && freezeSrvIndex_ != UINT32_MAX) {
        cmd->SetGraphicsRootDescriptorTable(
            pipelineHelper::fullscreenRootSlot::kTexture, srvManager_->GetGPUDescriptorHandle(freezeSrvIndex_));
    }

    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    pipelineHelper::DrawFullscreenTriangle(cmd);
}

/** @brief エフェクトを最初から再生する */
void GlassShatterEffect::Start() {
    timer_ = 0.0f;
    active_ = true;
    finished_ = false;
    captureNeeded_ = true;
    params_.time = 0.0f;
}

/** @brief タイマーをリセットして非アクティブ状態に戻す */
void GlassShatterEffect::Reset() {
    timer_ = 0.0f;
    active_ = false;
    finished_ = false;
    captureNeeded_ = false;
    params_.time = 0.0f;
}

/** @brief ガラスが割れる中心の位置（UV）を設定する */
void GlassShatterEffect::SetImpactUV(float u, float v) {
    params_.impactU = u;
    params_.impactV = v;
}

/** @brief ひび割れ線の太さを設定する */
void GlassShatterEffect::SetCrackWidth(float w) {
    params_.crackWidth = w;
}

/** @brief 破片が飛び散る速さを設定する */
void GlassShatterEffect::SetShardSpeed(float s) {
    params_.shardSpeed = s;
}

/** @brief 斬線の通過点と法線をシェーダーへ送る値にする */
void GlassShatterEffect::SetCutLines(const std::vector<CutLine>& lines) {
    // 線は初期化前でも保持する（Initializeが保持している配列自身を渡して送り直す場合は、写さずにそのまま使う）
    if (&lines != &cutLines_) {
        const size_t count = (std::min)(lines.size(), kMaxCutLines);
        cutLines_.assign(lines.begin(), lines.begin() + count);
    }
    // シェーダーは画面の高さを1とした座標で左右を判定するので、法線は傾きからそのまま作る（数値でない値は既定値にする）
    params_.cutLineCount = static_cast<uint32_t>(cutLines_.size());
    params_.cutLines = {};
    for (size_t index = 0; index < cutLines_.size(); ++index) {
        const auto& line = cutLines_[index];
        const float angle = std::isfinite(line.angleRadians) ? line.angleRadians : 0.0f;
        const float u = std::isfinite(line.u) ? line.u : 0.5f;
        const float v = std::isfinite(line.v) ? line.v : 0.5f;
        params_.cutLines[index] = { u, v, -std::sin(angle), std::cos(angle) };
    }
    BuildCutPieces();
}

/** @brief 斬線で分かれた破片ごとの中心と大きさを、画面を細かく区切って数えて求める */
void GlassShatterEffect::BuildCutPieces() {
    const uint32_t lineCount = params_.cutLineCount;
    const auto lines = params_.cutLines;
    auto masks = decltype(ShatterParams::cutPieceMasks) {};
    auto centers = decltype(ShatterParams::cutPieceCenters) {};
    if (lineCount == 0) {
        params_.cutPieceCount = 0;
        params_.cutPieceMasks = masks;
        params_.cutPieceCenters = centers;
        return;
    }

    // シェーダーのCutMaskと同じ判定で、点がどの破片に入るかを求める
    auto maskAt = [&](float u, float v) {
        uint32_t mask = 0;
        for (uint32_t index = 0; index < lineCount; ++index) {
            const auto& line = lines[index];
            const float signedDistance = (u - line[0]) * kShaderAspect * line[2] + (v - line[1]) * line[3];
            if (signedDistance >= 0.0f) {
                mask |= 1u << index;
            }
        }
        return mask;
    };
    auto forEachGridPoint = [](auto&& visit) {
        for (int y = 0; y < kPieceGridY; ++y) {
            for (int x = 0; x < kPieceGridX; ++x) {
                visit((static_cast<float>(x) + kHalf) / kPieceGridX, (static_cast<float>(y) + kHalf) / kPieceGridY);
            }
        }
    };

    // 区切った点を破片ごとに数え位置の平均を中心にする
    std::unordered_map<uint32_t, PieceAccumulator> pieces;
    forEachGridPoint([&](float u, float v) {
        PieceAccumulator& piece = pieces[maskAt(u, v)];
        ++piece.count;
        piece.sumU += u;
        piece.sumV += v;
    });

    // 大きい破片から上限まで載せる（載らない小さな破片は、シェーダーで回さずに戻す）
    std::vector<std::pair<uint32_t, PieceAccumulator>> sorted(pieces.begin(), pieces.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.second.count > b.second.count;
    });
    const size_t count = (std::min)(sorted.size(), kMaxCutPieces);
    std::unordered_map<uint32_t, size_t> slotOf;
    for (size_t slot = 0; slot < count; ++slot) {
        const auto& [mask, piece] = sorted[slot];
        const float inverseCount = 1.0f / static_cast<float>(piece.count);
        masks[slot / kMasksPerVector][slot % kMasksPerVector] = mask;
        centers[slot] = { piece.sumU * inverseCount, piece.sumV * inverseCount, 0.0f, 0.0f };
        slotOf[mask] = slot;
    }

    // 半径は中心から一番遠い点まで（画面の高さ単位）、区切りの大きさぶんの余裕を足して端が欠けないようにする
    forEachGridPoint([&](float u, float v) {
        const auto it = slotOf.find(maskAt(u, v));
        if (it == slotOf.end()) {
            return;
        }
        auto& center = centers[it->second];
        const float du = (u - center[0]) * kShaderAspect;
        const float dv = v - center[1];
        center[2] = (std::max)(center[2], std::sqrt(du * du + dv * dv));
    });
    const float cellWidth = kShaderAspect / kPieceGridX;
    const float cellHeight = 1.0f / kPieceGridY;
    const float cellDiagonal = std::sqrt(cellWidth * cellWidth + cellHeight * cellHeight);
    for (size_t slot = 0; slot < count; ++slot) {
        centers[slot][2] += cellDiagonal;
    }
    params_.cutPieceMasks = masks;
    params_.cutPieceCenters = centers;
    params_.cutPieceCount = static_cast<uint32_t>(count);
}

/** @brief 割れ始める点をシェーダーへ送る値にする */
void GlassShatterEffect::SetImpactPoints(const std::vector<ImpactPoint>& points) {
    const size_t count = (std::min)(points.size(), kMaxImpacts);
    params_.impactCount = static_cast<uint32_t>(count);
    params_.impacts = {};
    for (size_t index = 0; index < count; ++index) {
        params_.impacts[index] = { points[index].u, points[index].v, 0.0f, 0.0f };
    }
}

/** @brief 割れた後に集まり直すかを設定する */
void GlassShatterEffect::SetReassemble(bool reassemble) {
    params_.reassemble = reassemble ? 1u : 0u;
}

/** @brief 爆発で割るかを設定する */
void GlassShatterEffect::SetBlast(bool blast) {
    params_.blast = blast ? 1u : 0u;
}

/** @brief 演出の再生時間を設定する */
void GlassShatterEffect::SetDuration(float seconds) {
    duration_ = seconds > kMinDuration ? seconds : kMinDuration;
}

} // namespace engine::graphics
