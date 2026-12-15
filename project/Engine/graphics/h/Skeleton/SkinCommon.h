/**
 * @file SkinCommon.h
 * @brief スキンメッシュ共通のルートシグネチャ・PSO（SkinCommon）の宣言
 */
#pragma once
#include "BlendMode.h"
#include "DirectXCommon.h"
#include <wrl/client.h>
namespace engine::graphics {

// スキニング（ボーンアニメーション）専用のPSO / Root Signatureを管理するクラス
// ModelCommonと同じスロット0-5を保ちつつ、スロット6 (VS b1)にスキニングパレットを追加
/**
 * @brief スキニング専用のルートシグネチャと、ブレンドモードごとのPSO一式を保持・管理するクラス
 */
class SkinCommon {
public:
    /**
     * @brief ルートシグネチャとSkinnedVS/Object3dPSを使ったPSO一式（各ブレンドモード分）を構築する
     * @param dxCommon デバイス取得・シェーダーコンパイルに使うDirectX基盤
     */
    void Initialize(engine::DirectXCommon* dxCommon);
    /**
     * @brief 指定ブレンドモードのルートシグネチャ・PSO・プリミティブトポロジをコマンドリストにセットする
     * @param blendMode 使用するブレンドモード（既定はアルファブレンド）
     */
    void CommonDrawSettings(BlendMode blendMode = BlendMode::kAlpha);

    /** @brief DirectXの共通処理を返す */
    engine::DirectXCommon* GetDxCommon() const {
        return dxCommon_;
    }

private:
    engine::DirectXCommon* dxCommon_ = nullptr;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> graphicsPipelineStates_[static_cast<size_t>(BlendMode::kCount)];
};

} // namespace engine::graphics
