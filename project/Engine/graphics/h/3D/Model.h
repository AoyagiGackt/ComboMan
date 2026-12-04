/**
 * @file Model.h
 * @brief 3Dモデル（OBJファイル等）の頂点データやテクスチャ情報を保持し、描画を行うファイル
 */
#pragma once
#include "DirectXCommon.h"
#include "MakeAffine.h"
#include <string>
#include <vector>
#include "DeferredReleaseQueue.h"
namespace engine::graphics {

class ModelCommon;

/**
 * @brief 1 モデル分の頂点・インデックスバッファとテクスチャ情報を保持し通常描画と影描画で同じ形状を使う
 * @note 初期化時にOBJまたはAssimp対応モデルを読み込み、描画用バッファを作成する
 */
class Model {
public:
    /**
     * @brief モデルを構成する1つの頂点データ
     */
    struct VertexData {

        /** @brief 頂点座標（ローカル空間の X, Y, Z, W） */
        Vector4 position;

        /** @brief UV座標（テクスチャマッピング用の U, V） */
        Vector2 texcoord;

        /** @brief 頂点法線ベクトル（ライティングの陰影計算に使用） */
        Vector3 normal;

        /** @brief 頂点タンジェントベクトル（法線マップのTBN計算に使用） */
        Vector3 tangent;
    };

    /**
     * @brief モデルとテクスチャを読み込み、描画用バッファを生成する
     * @param modelCommon モデル描画の共通設定を持つオブジェクトのポインタ
     * @param modelFilePath 読み込むモデルファイルのパス（例: "Resources/model.obj"）
     * @param textureFilePath 貼り付けるテクスチャ画像のパス（例: "Resources/texture.png"）
     */
    void Initialize(ModelCommon* modelCommon, const std::string& modelFilePath, const std::string& textureFilePath);
    /**
     * @brief プログラムで作った三角形の頂点列から描画用バッファを生成する
     * @param vertices 3つずつで1枚の三角形になる頂点列（添字は頂点の順に振る）
     * @param textureFilePath 貼り付けるテクスチャ画像のパス
     * @note ファイルを持たないので pak には記録しない、法線マップを使わない前提で接線は 0 のまま
     */
    void InitializeFromVertices(ModelCommon* modelCommon, const std::vector<VertexData>& vertices, const std::string& textureFilePath);

    /**
     * @brief モデルの描画コマンド（DrawIndexedInstanced）を積む
     * @param modelCommon モデル描画の共通設定を持つオブジェクトのポインタ
     */
    void Draw(ModelCommon* modelCommon);

    /**
     * @brief 頂点・添字のバッファとテクスチャを設定する（DrawIndexed の前に1回）
     * @param modelCommon モデル描画の共通設定を持つオブジェクトのポインタ
     * @note 同じモデルを続けて描く時は、最初の1回だけ設定して DrawIndexed を繰り返せる
     */
    void BindForDraw(ModelCommon* modelCommon);

    /**
     * @brief 設定済みのバッファで描画の命令（DrawIndexedInstanced）だけを積む
     * @param modelCommon モデル描画の共通設定を持つオブジェクトのポインタ
     * @param instanceCount 何体分を1回で描くか（まとめ描きの時だけ 2 以上）
     */
    void DrawIndexed(ModelCommon* modelCommon, UINT instanceCount = 1);

    /**
     * @brief シャドウパス用の描画（テクスチャバインドなし、頂点バッファのみ）
     * @param modelCommon モデル描画の共通設定を持つオブジェクトのポインタ
     */
    void DrawGeometryOnly(ModelCommon* modelCommon);

    /**
     * @brief このモデルの頂点バッファビューを取得する
     * @return D3D12_VERTEX_BUFFER_VIEW 描画に使用する頂点バッファビュー
     */
    D3D12_VERTEX_BUFFER_VIEW GetVertexBufferView() const {
        return vertexBufferView_;
    }

    /**
     * @brief このモデルのインデックスバッファビューを取得する
     * @return D3D12_INDEX_BUFFER_VIEW 描画に使用するインデックスバッファビュー
     */
    D3D12_INDEX_BUFFER_VIEW GetIndexBufferView() const {
        return indexBufferView_;
    }

    /**
     * @brief モデルが持つ総頂点数を取得する
     * @return size_t 頂点の総数
     */
    size_t GetVertexCount() const {
        return vertices_.size();
    }

    /**
     * @brief モデルが持つ総インデックス数を取得する
     * @return size_t インデックスの総数
     */
    size_t GetIndexCount() const {
        return indices_.size();
    }

    /**
     * @brief CPU側で保持している頂点データ配列を取得する（切断エフェクト等で使用）
     * @return const std::vector<VertexData>& 全頂点データ
     */
    const std::vector<VertexData>& GetVertices() const {
        return vertices_;
    }

    /**
     * @brief CPU側で保持しているインデックス配列を取得する
     * @return const std::vector<uint32_t>& 全インデックス
     */
    const std::vector<uint32_t>& GetIndices() const {
        return indices_;
    }

    /** @brief 全頂点を囲む箱の最小の角（ローカル空間、画面外の物を描かない判定に使う） */
    const Vector3& GetLocalBoundsMin() const {
        return localBoundsMin_;
    }
    /** @brief 全頂点を囲む箱の最大の角（ローカル空間） */
    const Vector3& GetLocalBoundsMax() const {
        return localBoundsMax_;
    }

    /**
     * @brief 環境マップ用キューブマップを設定する（事前にLoadTextureが呼ばれている必要あり）
     * @param filePath キューブマップの DDS ファイルパス
     */
    void SetEnvCubemap(const std::string& filePath) {
        envCubemapFilePath_ = filePath;
    }

    /** @brief テクスチャのファイルパスを返す */
    const std::string& GetTextureFilePath() const {
        return textureFilePath_;
    }

private:
    /** @brief pakの頂点と付随データを復元して有効性を確認する */
    bool LoadPackedGeometry(const std::vector<uint8_t>& packed);
    /** @brief pak作成中に頂点と付随データを保存する */
    void RecordPackedGeometry(const std::string& packKey) const;

    /**
     * @brief OBJファイルを解析し、頂点座標・UV・法線を読み込む内部関数
     * @param filePath 読み込むOBJファイルのパス
     */
    void LoadObjFile(const std::string& filePath);

    /**
     * @brief OBJファイルのテキストを解析し vertices_/indices_ を構築する
     * @param filePath 読み込むOBJファイルのパス
     */
    void ParseObjFile(const std::string& filePath);

    /** @brief vertices_/indices_ から三角形ごとにタンジェントを計算し格納する */
    void ComputeTangents();

    /** @brief vertices_ の全頂点を囲む箱を計算する（頂点が無ければ原点の点にする） */
    void ComputeLocalBounds();

    /** @brief テクスチャを読み込み、キューブマップかどうかを覚える（どの作り方でも最初に呼ぶ） */
    void LoadTextureForDraw(ModelCommon* modelCommon, const std::string& textureFilePath);
    /** @brief vertices_ と indices_ から囲む箱を求めアップロードヒープに頂点と添字のバッファを作る */
    void CreateGpuBuffers();

    /**
     * @brief Assimpを使ってGLTF/FBX等のメッシュを読み込む内部関数
     * @param filePath 読み込むファイルのパス
     */
    void LoadGltfFile(const std::string& filePath);

    /** @brief 共通描画設定のポインタ（デバイスやコマンドリストの取得に使用） */
    ModelCommon* modelCommon_ = nullptr;

    /** @brief GPU側の頂点バッファリソース */
    DeferredComPtr<ID3D12Resource> vertexResource_;

    /** @brief 頂点バッファビュー（GPUに頂点データの位置とサイズを伝えるための構造体） */
    D3D12_VERTEX_BUFFER_VIEW vertexBufferView_ { };

    /** @brief GPU側のインデックスバッファリソース */
    DeferredComPtr<ID3D12Resource> indexResource_;

    /** @brief インデックスバッファビュー */
    D3D12_INDEX_BUFFER_VIEW indexBufferView_ { };

    /** @brief 使用するテクスチャのファイルパス */
    std::string textureFilePath_;

    /** @brief CPU側で保持するモデルの全頂点データの配列 */
    std::vector<VertexData> vertices_;

    /** @brief CPU側で保持するインデックスデータの配列 */
    std::vector<uint32_t> indices_;

    /** @brief 全頂点を囲む箱の最小の角と最大の角（ローカル空間） */
    Vector3 localBoundsMin_ = { 0.0f, 0.0f, 0.0f };
    Vector3 localBoundsMax_ = { 0.0f, 0.0f, 0.0f };

    /** @brief テクスチャがキューブマップかどうか（スロット選択に使用） */
    bool isCubemap_ = false;

    /** @brief 環境マップ用キューブマップのファイルパス（空なら通常テクスチャをスロット5に流用） */
    std::string envCubemapFilePath_;
};

} // namespace engine::graphics
