/**
 * @file PrimitivePreview.cpp
 * @brief 操作パネルで選んだ基本図形と色をシーンに描く見本の実装
 */
#include "PrimitivePreview.h"
#include "MaterialManager.h"
#include "Model.h"
#include "Object3d.h"

namespace engine::graphics {
namespace {
/** @brief 色だけで見比べられるよう、白一色の画像を貼る */
constexpr const char* kWhiteTexture = "Resources/white.png";

/** @brief MeshManager の頂点をモデルの頂点の形へ写す（接線は法線マップを使わないので 0 のまま） */
std::vector<Model::VertexData> ToModelVertices(const std::vector<VertexData>& source) {
    std::vector<Model::VertexData> vertices;
    vertices.reserve(source.size());
    for (const VertexData& vertex : source) {
        vertices.push_back({ vertex.position, vertex.texcoord, vertex.normal, {} });
    }
    return vertices;
}
} // namespace

/** @brief 図形のモデルは Initialize で作るのでここでは何も用意しない */
PrimitivePreview::PrimitivePreview() = default;
/** @brief Model と Object3d の定義が見えるこのファイルで破棄する */
PrimitivePreview::~PrimitivePreview() = default;

/** @brief 図形ごとのモデルを MeshManager の頂点列から作る */
void PrimitivePreview::Initialize(ModelCommon* modelCommon) {
    const MeshManager* meshes = MeshManager::GetInstance();
    for (size_t i = 0; i < kMeshCount; ++i) {
        models_[i] = std::make_unique<Model>();
        models_[i]->InitializeFromVertices(modelCommon,
            ToModelVertices(meshes->GetMeshVertices(static_cast<MeshType>(i))), kWhiteTexture);
    }
    object_ = std::make_unique<Object3d>();
    object_->Initialize(modelCommon);
}

/** @brief 選択中の図形・変換・色を反映し定数バッファを書く */
void PrimitivePreview::Update(const Vector3& anchor) {
    const MeshManager* meshes = MeshManager::GetInstance();
    if (!object_ || !meshes->IsPreviewVisible()) {
        return;
    }
    const MeshType type = meshes->GetCurrentMeshType();
    const Transform transform = meshes->GetMeshTransform(type);
    object_->SetModel(models_[static_cast<size_t>(type)].get());
    object_->SetPosition(anchor + transform.translate);
    object_->SetRotation(transform.rotate);
    object_->SetScale(transform.scale);

    const Material material = MaterialManager::GetInstance()->GetCurrentMaterial();
    object_->SetColor(material.color);
    object_->SetEnableLighting(material.enableLighting != 0);
    object_->SetUVTransform(material.uvTransform);
    object_->Update();
}

/** @brief 表示する時だけモデル描画のパスの中で描く */
void PrimitivePreview::Draw() {
    if (object_ && MeshManager::GetInstance()->IsPreviewVisible()) {
        object_->Draw();
    }
}

} // namespace engine::graphics
