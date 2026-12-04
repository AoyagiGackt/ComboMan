/**
 * @file SpriteCommon.h
 * @brief 2Dスプライト描画のための共通グラフィックスパイプライン（PSO）やルートシグネチャを管理するファイル
 */
#pragma once
#include "DirectXCommon.h"
#include <d3d12.h>
#include <string>
#include <wrl.h>
namespace engine::graphics {

/**
 * @brief スプライト間でルートシグネチャと PSO を共有し個々のスプライトを描く前にコマンドリストへ設定する
 * @note 全てのスプライトで共有されるルートシグネチャ、パイプラインステート、
 * および正投影（プロジェクション）行列などの設定を管理
 */
class SpriteCommon {
public:
    /**
     * @brief 2D描画共通設定の初期化PSOの生成やルートシグネチャの作成を行う
     * @param dxCommon DirectX基盤のポインタ（デバイスやコマンドリストの取得用）
     */
    void Initialize(engine::DirectXCommon* dxCommon);

    /**
     * @brief 描画コマンドに2Dスプライト用の共通設定（PSO, ルートシグネチャ, プリミティブトポロジ）をセットする
     * @note 個々のスプライト（Sprite::Draw）を呼ぶ前に、毎フレーム必ず一度実行すること
     */
    void CommonDrawSettings();

    /** @brief 初期化時に渡された DirectX 基盤を参照する */
    engine::DirectXCommon* GetDxCommon() const {
        return dxCommon_;
    }

    /** @brief 初期化後にスプライト資源を生成するためのデバイスを参照する */
    ID3D12Device* GetDevice() const {
        return dxCommon_->GetDevice();
    }

    /** @brief 初期化後にスプライトの描画命令を記録するコマンドリストを参照する */
    ID3D12GraphicsCommandList* GetCommandList() const {
        return dxCommon_->GetCommandList();
    }

    /** @brief スプライトのルート引数を定義した共有シグネチャを所有権を移さずに返す */
    ID3D12RootSignature* GetRootSignature() const {
        return rootSignature_.Get();
    }

    /**
     * @brief テクスチャをバインドレスで渡すか（ルート定数の番号でシェーダーがヒープから直接引く）
     * @note GPU がシェーダーモデル 6.6 とリソースバインディングの段階3に対応している時だけ true
     *       false の時は今までどおり記述子テーブルで渡す
     */
    bool IsBindless() const {
        return bindless_;
    }

    /** @brief スプライト描画用の共有 PSO を所有権を移さずに返す */
    ID3D12PipelineState* GetPipelineState() const {
        return graphicsPipelineState_.Get();
    }

private:
    /** @brief DirectX基盤のポインタ */
    engine::DirectXCommon* dxCommon_ = nullptr;

    /** @brief 2D描画用のルートシグネチャ */
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;

    /** @brief 2D描画用のグラフィックスパイプラインステート（PSO） */
    Microsoft::WRL::ComPtr<ID3D12PipelineState> graphicsPipelineState_;

    /** @brief テクスチャをバインドレスで渡すか */
    bool bindless_ = false;
};

} // namespace engine::graphics
