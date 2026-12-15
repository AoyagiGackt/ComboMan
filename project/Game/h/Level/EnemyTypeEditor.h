/**
 * @file EnemyTypeEditor.h
 * @brief ステージエディタの敵を作る画面（動き方・見た目・武器・強さを選んで敵の種類を作り、ステージに置く）
 */
#pragma once
#include "EnemyTypeLibrary.h"
#include "ModelThumbnailBaker.h"
#include <functional>
#include <string>
#include <vector>

namespace engine::game {

/**
 * @brief 敵の種類を作って直す画面
 * @note 種類はResources/Config/enemy_types.json、新しく作った見た目はenemy_params.jsonのvisualsに保存する
 *       モデルとテクスチャの候補はResourcesフォルダから自動で集めるので、ファイルを置くだけで選べる
 */
class EnemyTypeEditor {
public:
    /** @brief ステージに置くボタンを押した時に呼ぶ処理（今編集中の種類を渡す） */
    using PlaceCallback = std::function<void(const EnemyTypeDef&)>;

    /** @brief 開いている間だけ画面を描く（× で閉じたら *openをfalseにする） */
    void Draw(bool* open, const PlaceCallback& place);

private:
    /** @brief 新しく作る見た目の入力中の値 */
    struct NewLook {
        char name[64] = {};
        std::string model;
        std::string texture;
        float scale = 0.3f;
        float yawDegrees = 0.0f;
    };

    /** @brief 左側の種類の一覧と新規・複製・削除のボタンを描く */
    void DrawTypeList();
    /** @brief 選んだ種類の設定欄を描く */
    void DrawTypeFields(EnemyTypeDef& type, const PlaceCallback& place);
    /** @brief 見た目の選択欄（サムネイル付き）と新しい見た目を作る欄を描く */
    void DrawLookFields(EnemyTypeDef& type);
    /** @brief 新しい見た目を作る欄を描く（モデルとテクスチャはResourcesから自動で集めた候補から選ぶ） */
    void DrawNewLookFields(EnemyTypeDef& type);
    /** @brief 見た目のサムネイルを出す（まだ作っていなければ予約して何も出さない） */
    void DrawThumbnail(const std::string& model, const std::string& texture);
    /** @brief Resourcesからモデルとテクスチャの候補を集め直す */
    void ScanAssets();
    /** @brief 見た目をenemy_params.jsonに書き足して敵の調整値を読み直す */
    bool SaveNewLook(const NewLook& look, bool overwrite);
    /** @brief 一覧の中で使われていないidを作る */
    std::string MakeUniqueId() const;

    engine::graphics::ModelThumbnailBaker thumbnails_;
    std::vector<std::string> models_; ///< Resourcesにあるモデル（.obj / .gltf / .glb）
    std::vector<std::string> textures_; ///< Resourcesにある画像（.png / .jpg）
    bool assetsScanned_ = false; ///< 素材一覧を作ったか（以後は一覧を更新ボタンでだけ作り直す）
    NewLook newLook_;
    int selected_ = 0;
    bool dirty_ = false;
    std::string status_;
};

} // namespace engine::game
