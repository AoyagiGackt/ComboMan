/**
 * @file MaterialManager.cpp
 * @brief マテリアルの管理（MaterialManager）の実装
 */
#include "MaterialManager.h"

namespace engine::graphics {
/** @brief 4 色のプリセットを用意し最初は赤を選択する */
MaterialManager::MaterialManager()
    : currentMaterialIndex_(0) {
    InitMaterials();
}

/** @brief 次の取得で使用するプリセットを選ぶ、呼び出し側で有効な番号を渡す */
void MaterialManager::SetCurrentMaterialIndex(size_t index) {
    currentMaterialIndex_ = index;
}
/** @brief プリセットの選択番号を返す、初期値は赤を表す 0 */
size_t MaterialManager::GetCurrentMaterialIndex() const {
    return currentMaterialIndex_;
}
/** @brief 現在選択されているマテリアルのデータを値として取得する */
Material MaterialManager::GetCurrentMaterial() const {
    return materials_[currentMaterialIndex_];
}

/** @brief 各色とも照明を有効にし UV を変換しない状態で登録する */
void MaterialManager::InitMaterials() {
    materials_.push_back({ { 1, 0, 0, 1 }, 1, { 0, 0, 0 }, MakeIdentity4x4() });
    materials_.push_back({ { 0, 1, 0, 1 }, 1, { 0, 0, 0 }, MakeIdentity4x4() });
    materials_.push_back({ { 0, 0, 1, 1 }, 1, { 0, 0, 0 }, MakeIdentity4x4() });
    materials_.push_back({ { 1, 1, 1, 1 }, 1, { 0, 0, 0 }, MakeIdentity4x4() });
}

/** @brief 呼び出し間でプリセットの選択を共有する静的インスタンスを返す */
MaterialManager* MaterialManager::GetInstance() {
    static MaterialManager sInstance;
    return &sInstance;
}

/** @brief 終了時もプリセットと選択番号を保持する */
void MaterialManager::Finalize() {
}
} // namespace engine::graphics
