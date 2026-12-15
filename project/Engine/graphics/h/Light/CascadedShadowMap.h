/**
 * @file CascadedShadowMap.h
 * @brief 3段のカスケードシャドウマップ（CascadedShadowMap）の宣言
 */
#pragma once
#include "DirectXCommon.h"
#include "MakeAffine.h"
#include "SrvManager.h"
#include <wrl/client.h>
namespace engine::graphics {

// Cascaded Shadow Maps (CSM) - 3カスケード深度シャドウ
// 使い方
//   csm->Initialize(dxCommon, srvManager);
//   // 毎フレーム
//   csm->Update(lightDir);                        // 3カスケードのVP行列を更新
//   Object3d::SetLightViewProjection(csm->GetCascadeVP(0)); // VSのLightVPをカスケード0に統一
//   for (uint32_t i = 0; i < CascadedShadowMap::kNumCascades; ++i) {
//       csm->BeginCascade(cmd, i);
//       /* 全オブジェクトのDrawShadow() */
//       csm->EndCascade(cmd);
//   }
//   csm->SetShadowMapSRV(cmd, srvManager);        // スロット4にTexture2DArrayをバインド
//   csm->SetCascadeDataCBV(cmd, slotIdx);          // スロット8(or 9)にカスケード定数をバインド
/**
 * @brief 3カスケードの深度シャドウマップ（Texture2DArray）を生成・更新・バインドするシングルトン
 */
class CascadedShadowMap {
public:
    /** @brief 初回の呼び出しで共有インスタンスを生成し以降は同じポインタを返す */
    static CascadedShadowMap* GetInstance() {
        static CascadedShadowMap sInst;
        return &sInst;
    }

    static const uint32_t kNumCascades = 3;
    static const uint32_t kShadowMapSize = 2048;

    /**
     * @brief Texture2DArrayシャドウマップ・DSV/SRV・カスケード定数バッファを確保する
     * @param dxCommon   デバイス取得に使うDirectX基盤
     * @param srvManager シャドウマップSRVの確保に使うSrvManager
     */
    void Initialize(engine::DirectXCommon* dxCommon, SrvManager* srvManager);

    // ライト方向からすべてのカスケードVP行列を更新
    /**
     * @brief 各カスケードの固定フラスタムパラメータからライト視点のVP行列を再計算する
     * @param lightDir ライトの進行方向（正規化済みでなくてもよい、シーン中心からの逆方向に光源を置く）
     */
    void Update(const Vector3& lightDir);

    // カスケードiのシャドウパス開始（DSVセット・クリア・バリア）
    /**
     * @brief 指定カスケードのDSVを深度書き込み用にセットしてクリアしてビューポートを設定する
     * @param cmd        コマンドを記録するコマンドリスト
     * @param cascadeIdx 対象カスケード番号（0=近距離 ～kNumCascades-1=遠距離）
     */
    void BeginCascade(ID3D12GraphicsCommandList* cmd, uint32_t cascadeIdx);

    // カスケードiのシャドウパス終了（バリア遷移）
    /**
     * @brief BeginCascadeで書き込み状態にした全カスケードをPIXEL_SHADER_RESOURCE状態へ遷移する
     * @param cmd コマンドを記録するコマンドリスト
     */
    void EndCascade(ID3D12GraphicsCommandList* cmd);

    // スロット4 (t1)にTexture2DArray SRVをバインド
    /**
     * @brief シャドウマップのTexture2DArray SRVをルートパラメータスロット4 (t1)にバインドする
     * @param cmd        コマンドを記録するコマンドリスト
     * @param srvManager GPUディスクリプタハンドル取得に使うSrvManager
     */
    void SetShadowMapSRV(ID3D12GraphicsCommandList* cmd, SrvManager* srvManager);

    // 指定スロットにカスケード定数バッファをバインド（ModelCommon=8, SkinCommon=9）
    /**
     * @brief カスケードVP行列・スプリット距離を格納した定数バッファを指定スロットへバインドする
     * @param cmd  コマンドを記録するコマンドリスト
     * @param slot バインド先のルートパラメータスロット（ModelCommon=8, SkinCommon=9）
     */
    void SetCascadeDataCBV(ID3D12GraphicsCommandList* cmd, uint32_t slot);

    /** @brief 指定したカスケードのビュー・プロジェクション行列を返す */
    Matrix4x4 GetCascadeVP(uint32_t i) const {
        return cascadeVP_[i];
    }

    /** @brief ダミーバッファアドレス（SpriteCommon等のスロットバインド用） */
    D3D12_GPU_VIRTUAL_ADDRESS GetDummyCBVAddress() const {
        return dummyCBRes_ ? dummyCBRes_->GetGPUVirtualAddress() : 0;
    }

private:
    /** @brief 各段の投影範囲を調整値から読む（不正な値は既定設定に戻す） */
    void LoadCascadeConfigs();
    /** @brief 全段ぶんのシャドウマップとDSVとSRVを作る */
    void CreateShadowTexture(ID3D12Device* device, SrvManager* srvManager);
    /** @brief カスケードの既定設定と未確保の描画資源を作る */
    CascadedShadowMap() = default;
    /** @brief 所有する資源はメンバのデストラクタで解放する */
    ~CascadedShadowMap() = default;
    CascadedShadowMap(const CascadedShadowMap&) = delete;
    CascadedShadowMap& operator=(const CascadedShadowMap&) = delete;

    /** @brief カスケードiのVP行列を計算（固定フラスタムfitting） */
    Matrix4x4 ComputeCascadeVP(const Vector3& lightDir, uint32_t cascadeIdx);

    /**
     * @brief シェーダーに渡すカスケード定数バッファのレイアウト（256バイトアライン）
     */
    struct CascadeDataLayout {
        Matrix4x4 cascadeVP[kNumCascades];
        float splitDist[kNumCascades]; // カメラ距離スプリット(m)
        float numCascades; // 有効カスケード数（floatのため16バイトアライン）
        float pad[3];
    };

    engine::DirectXCommon* dxCommon_ = nullptr;
    SrvManager* srvManager_ = nullptr;

    // Texture2DArray[3] (R32_TYPELESS)  DSV=D32_FLOAT, SRV=R32_FLOAT
    Microsoft::WRL::ComPtr<ID3D12Resource> shadowTex_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_; // 3 DSV descriptors
    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandles_[kNumCascades] = { };
    uint32_t shadowSrvIndex_ = UINT32_MAX;
    bool cascadeInDepthWrite_[kNumCascades] = { };

    // 定数バッファ
    Microsoft::WRL::ComPtr<ID3D12Resource> cascadeCBRes_;
    CascadeDataLayout* cascadeCBData_ = nullptr;

    // ダミー定数バッファ（SpriteCommon等がb3を使わない場合のスロット埋め用）
    Microsoft::WRL::ComPtr<ID3D12Resource> dummyCBRes_;

    Matrix4x4 cascadeVP_[kNumCascades] = { };

    // 各カスケードの正射影パラメータ（JSONで初期化）
    /**
     * @brief 1カスケード分の正射影パラメータ（幅・高さ・near/far）とカメラ距離スプリット値
     */
    struct CascadeConfig {
        float orthoWidth;
        float orthoHeight;
        float nearZ;
        float farZ;
        float splitDist;
    };
    CascadeConfig cascadeConfigs_[kNumCascades] = {
        { 14.0f, 10.0f, 0.1f, 30.0f, 12.0f }, // near cascade
        { 28.0f, 18.0f, 0.1f, 55.0f, 30.0f }, // mid cascade
        { 42.0f, 27.0f, 0.1f, 85.0f, 80.0f }, // far cascade
    };
};

} // namespace engine::graphics
