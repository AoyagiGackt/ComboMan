/**
 * @file PrimitivePreview.h
 * @brief 操作パネルで選んだ基本図形と色をシーンに描く見本を定義するファイル
 */
#pragma once
#include "MeshManager.h"
#include "Vector3.h"
#include <array>
#include <memory>

namespace engine::graphics {

class Model;
class ModelCommon;
class Object3d;

/**
 * @brief MeshManagerで選んだ図形にMaterialManagerで選んだ色を当てシーンの中に1つだけ描く
 * @note モデルのファイルを用意せずにライトとマテリアルの効き方を確かめるための見本
 *       図形ごとのモデルはシーンを開いた時に一度だけ作り選び直しは描くモデルを差し替えるだけにする
 *       表示するかはMeshManager::IsPreviewVisibleに従うので操作パネルで出すまでは何も描かない
 */
class PrimitivePreview {
public:
    /** @brief 未初期化の見本を作る（Initializeで図形のモデルを用意する） */
    PrimitivePreview();
    /** @brief 図形のモデルと描画用の実体を破棄する（ModelとObject3dの定義はcpp側にある） */
    ~PrimitivePreview();
    /** @brief 図形ごとのモデルを持つのでコピーを禁止する */
    PrimitivePreview(const PrimitivePreview&) = delete;
    /** @brief 図形ごとのモデルを持つのでコピー代入を禁止する */
    PrimitivePreview& operator=(const PrimitivePreview&) = delete;

    /**
     * @brief 図形ごとのモデルをMeshManagerの頂点列から作る
     * @note シーンのInitializeから呼ぶ、MeshManager::Finalizeの後に呼んではいけない
     */
    void Initialize(ModelCommon* modelCommon);
    /**
     * @brief 選択中の図形・変換・色を反映し定数バッファを書く
     * @param anchor 見本を置く基準のワールド座標、MeshManagerの変換の位置はここからのずれとして足す
     * @note 表示しない間は何もしない、カメラはシーンがObject3d::SetCommonCameraで決めたものを使う
     */
    void Update(const Vector3& anchor);
    /** @brief 表示する時だけモデル描画のパスの中で描く */
    void Draw();

private:
    /** @brief 図形の種類の数（MeshType::kCount） */
    static constexpr size_t kMeshCount = static_cast<size_t>(MeshType::kCount);

    std::array<std::unique_ptr<Model>, kMeshCount> models_; ///< 図形ごとのモデル（MeshTypeの順）
    std::unique_ptr<Object3d> object_; ///< 選んだ図形のモデルを差し替えて描く実体
};

} // namespace engine::graphics
