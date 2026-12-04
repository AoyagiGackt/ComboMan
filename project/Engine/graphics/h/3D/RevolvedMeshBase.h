/**
 * @file RevolvedMeshBase.h
 * @brief 分割数指定で生成する回転体状メッシュ（Cylinder/Ring）に共通するGPUリソース管理・描画処理を定義するファイル
 */
#pragma once
#include "Camera.h"
#include "MakeAffine.h"
#include <d3d12.h>
#include <string>
#include <vector>
#include <wrl/client.h>
namespace engine {
class DirectXCommon;
}

namespace engine::graphics {

/**
 * @brief 分割数（divisions）指定で生成する回転体状メッシュの共通GPUリソース管理・描画処理を提供する抽象基底クラス
 * @note ジオメトリ生成（RebuildVertices相当）とマテリアル定数バッファの内容は派生クラス（Cylinder/Ring）が持つ
 *       このクラスはCPU側の頂点とマテリアルの保持、PSO生成の共通部分、Update/Drawの共通処理のみを担う
 */
class RevolvedMeshBase {
public:
    /** @brief 未初期化の回転体メッシュを作る（Initialize で中身を用意する） */
    RevolvedMeshBase() = default;
    /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
    virtual ~RevolvedMeshBase() = default;
    /** @brief 派生クラスのマテリアルを指すポインタを持つため、コピーを禁止する */
    RevolvedMeshBase(const RevolvedMeshBase&) = delete;
    /** @brief 派生クラスのマテリアルを指すポインタを持つため、コピー代入を禁止する */
    RevolvedMeshBase& operator=(const RevolvedMeshBase&) = delete;

    /** @brief カメラのビュー射影から求めたWVP行列を派生クラスのマテリアル定数バッファへ反映する */
    void Update(Camera* camera);
    /** @brief ルートシグネチャ・PSO・頂点バッファ・マテリアル定数バッファを使って描画する */
    void Draw();

    /** @brief 位置を設定する */
    void SetPosition(const Vector3& pos) {
        position_ = pos;
    }
    /** @brief 回転を設定する */
    void SetRotation(const Vector3& rot) {
        rotation_ = rot;
    }
    /** @brief 拡大率を設定する */
    void SetScale(float scale) {
        scale_ = scale;
    }
    /** @brief 位置を返す */
    const Vector3& GetPosition() const {
        return position_;
    }

protected:
    /** @brief 1区間の始まりと終わりの角度の sin / cos と、横方向の UV */
    struct SegmentAngles {
        float s; ///< 区間の始まりの角度の sin
        float c; ///< 区間の始まりの角度の cos
        float sNext; ///< 区間の終わりの角度の sin
        float cNext; ///< 区間の終わりの角度の cos
        float u; ///< 区間の始まりの横方向の UV（0〜1）
        float uNext; ///< 区間の終わりの横方向の UV（0〜1）
    };

    /** @brief 派生クラスが保持するマテリアル定数バッファへWVP行列を書き込む */
    virtual void SetWVP(const Matrix4x4& wvp) = 0;

    /**
     * @brief 円周を何区間に分けて頂点を作るか
     * @note 派生クラスはこの数だけ WriteSegmentQuad を呼んで形を作る
     */
    int GetDivisions() const {
        return divisions_;
    }
    /**
     * @brief 頂点を書き込む先が用意できているか
     * @note Initialize の前に形の設定を変えられた時、派生クラスは頂点の作り直しを見送る
     */
    bool HasVertexStorage() const {
        return vertexData_ != nullptr;
    }

    /** @brief index 番目の区間の角度と UV を返す（円周を divisions_ 等分する） */
    SegmentAngles SegmentAt(int index) const;

    /**
     * @brief index 番目の区間の四角形を、三角形2枚として頂点バッファへ書き込む
     * @param upperCur / upperNext UV の V=0 側の2点（区間の始まりと終わり）
     * @param lowerCur / lowerNext UV の V=1 側の2点
     * @param normalCur / normalNext 区間の始まりと終わりの法線
     */
    void WriteSegmentQuad(int index, const SegmentAngles& segment,
        const Vector4& upperCur, const Vector4& upperNext, const Vector4& lowerCur, const Vector4& lowerNext,
        const Vector3& normalCur, const Vector3& normalNext);

    /**
     * @brief 回転体のバッファを確保し共通のマテリアル初期値を設定する
     * @note Material は wvp と color を持つ派生クラスの定数の型、描画のたびに sizeof(Material) だけ転送する
     */
    template <typename Material>
    void SetupMaterialBuffers(engine::DirectXCommon* dxCommon, const std::string& textureFilePath,
        int divisions, Material*& material) {
        // 派生マテリアルのサイズを保って共通の行列と色を初期化する
        SetupCommonBuffers(dxCommon, textureFilePath, divisions, sizeof(Material),
            reinterpret_cast<void**>(&material));
        material->wvp = MakeIdentity4x4();
        material->color = { 1.0f, 1.0f, 1.0f, 1.0f };
    }

    /**
     * @brief ルートシグネチャ・PSOを生成する（シェーダーパスとサンプラーのV方向モードのみ派生クラスが指定）
     */
    void CreatePipelineCommon(const std::wstring& vsPath, const std::wstring& psPath,
        D3D12_TEXTURE_ADDRESS_MODE addressV);

private:
    /** @brief 回転体メッシュの頂点1個分のレイアウト（HLSLの入力レイアウトと一致させること） */
    struct VertexData {
        Vector4 position; ///< ローカル座標
        Vector2 texcoord; ///< テクスチャ座標
        Vector3 normal; ///< 法線
    };

    /** @brief 1区間（四角形1枚＝三角形2枚）に使う頂点の数 */
    static constexpr int kVerticesPerDivision = 6;
    /** @brief Initialize で分割数が決まる前の円周の分割数 */
    static constexpr int kDefaultDivisions = 32;

    /**
     * @brief テクスチャを読み込み、CPU側の頂点と定数データを用意する
     * @param materialCBSize     派生クラスのマテリアル定数バッファ構造体のサイズ
     * @param mappedMaterialOut  派生クラスが所有する、CPU側の質感データの参照先
     */
    void SetupCommonBuffers(engine::DirectXCommon* dxCommon, const std::string& textureFilePath,
        int divisions, size_t materialCBSize, void** mappedMaterialOut);

    int divisions_ = kDefaultDivisions; ///< 円周の分割数
    int vertexCount_ = 0; ///< 描画する頂点の数（分割数 × kVerticesPerDivision）

    engine::DirectXCommon* dxCommon_ = nullptr; ///< 描画と定数の転送に使う共通基盤（所有しない）
    std::string textureFilePath_; ///< 貼るテクスチャの場所

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_; ///< CreatePipelineCommon で作るルートシグネチャ
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_; ///< CreatePipelineCommon で作る PSO
    std::vector<VertexData> vertices_; ///< 形を変えた時に書き直す CPU 側の頂点配列
    D3D12_VERTEX_BUFFER_VIEW vbv_ { }; ///< vertices_ を指す頂点バッファビュー
    VertexData* vertexData_ = nullptr; ///< 頂点の書き込み先（SetupCommonBuffers の後だけ有効）

    const void* materialSource_ = nullptr; ///< 派生クラスが所有する CPU 側の定数データ（描画のたびにここから転送する）
    size_t materialBytes_ = 0; ///< 転送する定数データのバイト数

    Vector3 position_ = { }; ///< ワールド座標
    Vector3 rotation_ = { }; ///< 各軸の回転角（ラジアン）
    float scale_ = 1.0f; ///< 全軸共通の拡大率
};

} // namespace engine::graphics
