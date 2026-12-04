/**
 * @file MeshManager.h
 * @brief 3D描画に使用する基本図形（メッシュ）の頂点データやトランスフォームを一元管理するファイル
 */
#pragma once
#include "MakeAffine.h"
#include <vector>
namespace engine::graphics {
/**
 * @brief エンジンに組み込み済みの基本図形の種類
 */
enum class MeshType {
    kSphere, /// 球体
    kCube, /// 立方体
    kPlane, /// 平面
    kCount /// メッシュの種類の総数
};

/**
 * @brief 3Dモデルを構成する1つの頂点が持つデータ
 */
struct VertexData {

    /** @brief 頂点のローカル座標（X, Y, Z, W） */
    Vector4 position;

    /** @brief テクスチャのUV座標（U, V） */
    Vector2 texcoord;

    /** @brief 頂点法線ベクトル（ライティングの陰影計算に使用） */
    Vector3 normal;
};

/**
 * @brief 1つのメッシュ（3D形状）の全データを保持する構造体
 */
struct MeshData {

    /** @brief メッシュを構成する全頂点のリスト */
    std::vector<VertexData> vertices;

    /** @brief メッシュ固有のトランスフォーム（座標・回転・スケール） */
    Transform transform;
};

/**
 * @brief 組み込み図形の頂点列と変換を種類別に保持し選択を切り替えても各図形の変換を維持する
 * @note 操作パネルで選んだ図形と変換をシーンの PrimitivePreview が読んで描く
 *       モデルのファイルを用意せずにライトやマテリアルの効き方を基本図形で確かめるために在る
 *       パネルとシーンは互いを知らないので選択と表示の有無はここを通して受け渡す
 */
class MeshManager {
public:
    /**
     * @brief 指定した図形の頂点列を返す
     * @note 3つずつで1枚の三角形になる並び、Finalize の後は空
     */
    const std::vector<VertexData>& GetMeshVertices(MeshType type) const {
        return meshes_[static_cast<size_t>(type)].vertices;
    }
    /** @brief シーンに図形の見本を出すかを決める（操作パネルから切り替える） */
    void SetPreviewVisible(bool visible) {
        previewVisible_ = visible;
    }
    /** @brief シーンに図形の見本を出すか、初期は出さない */
    bool IsPreviewVisible() const {
        return previewVisible_;
    }
    /** @brief 指定したメッシュの変換値をコピーして返す */
    Transform GetMeshTransform(MeshType type) const;
    /** @brief 選択状態に関係なく、指定した図形の変換だけを書き換える */
    void SetMeshTransform(MeshType type, const Transform& transform);

    /**
     * @brief 頂点列を再生成せずに選択中の図形を切り替える
     * @param type 変更先のメッシュタイプ（MeshType 列挙型の値）
     */
    void SetCurrentMeshType(MeshType type);

    /**
     * @brief 選択中の図形を返す、初期選択は球
     * @return MeshType 現在のメッシュタイプ
     */
    MeshType GetCurrentMeshType() const;

    /**
     * @brief 組み込み図形の変換と選択状態を共有する静的インスタンスを返す
     * @return MeshManager* シングルトンインスタンスへのポインタ
     */
    static MeshManager* GetInstance();

    /**
     * @brief 全図形の頂点列と変換を破棄する、以降は図形の変換にアクセスできない
     */
    void Finalize();

private:
    /** @brief コンストラクタ内部で基本的なメッシュ（球、立方体、平面など）を生成・初期化する */
    MeshManager();
    /** @brief 所有する資源はメンバのデストラクタで解放する */
    ~MeshManager() = default;
    MeshManager(const MeshManager&) = delete;
    MeshManager& operator=(const MeshManager&) = delete;

    /** @brief 現在選択されているメッシュのタイプ */
    MeshType currentMeshType_;
    /** @brief シーンに図形の見本を出すか */
    bool previewVisible_ = false;

    /** @brief マネージャーが保持している全メッシュのリスト（インデックスは MeshType に対応） */
    std::vector<MeshData> meshes_;

    /**
     * @brief 種類をそのまま添字に使えるよう、球・立方体・平面の順で格納する
     */
    void InitMeshes();
};

} // namespace engine::graphics
