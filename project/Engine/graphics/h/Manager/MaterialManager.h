/**
 * @file MaterialManager.h
 * @brief 3Dモデルに適用するマテリアル（質感や色）のデータを管理するファイル
 */
#pragma once
#include "MakeAffine.h"
#include <vector>
namespace engine::graphics {
/**
 * @brief 定数バッファとしてGPUに送るマテリアルのデータを保持する構造体
 */
struct Material {

    /** @brief マテリアルの基本色（RGBA） */
    Vector4 color;

    /** @brief ライティング計算を有効にするかどうかのフラグ（1: 有効, 0: 無効） */
    int enableLighting;

    /** * @brief HLSLの定数バッファにおける16バイトアライメント規則に合わせるためのパディング
     * @note int型(4バイト)のあとにMatrix4x4(64バイト)が続くため、float3つ分(12バイト)を空ける
     */
    float padding[3];

    /** @brief テクスチャのUV座標をスクロール・スケールさせるための変換行列 */
    Matrix4x4 uvTransform;
};

/**
 * @brief 赤・緑・青・白の描画用プリセットを CPU 側に保持し選択中の設定を値で渡す
 * @note 操作パネルで選んだ色をシーンの PrimitivePreview が基本図形に当てて描く
 *       色ごとのライトの当たり方をモデルの素材を変えずに見比べるために在る
 */
class MaterialManager {
public:
    /**
     * @brief 4 色のプリセットを用意し最初は赤を選択する
     */
    MaterialManager();

    /**
     * @brief 現在選択されているマテリアルのデータを値として取得する
     * @return 現在のマテリアルのスナップショット
     */
    Material GetCurrentMaterial() const;

    /**
     * @brief 次の取得で使用するプリセットを選ぶ、呼び出し側で有効な番号を渡す
     * @param index 赤・緑・青・白に順に対応する 0〜3 の番号
     */
    void SetCurrentMaterialIndex(size_t index);

    /**
     * @brief プリセットの選択番号を返す、初期値は赤を表す 0
     * @return size_t 現在のインデックス番号
     */
    size_t GetCurrentMaterialIndex() const;

    /**
     * @brief 呼び出し間でプリセットの選択を共有する静的インスタンスを返す
     * @return MaterialManager* シングルトンインスタンスへのポインタ
     */
    static MaterialManager* GetInstance();

    /**
     * @brief 終了時もプリセットと選択番号を保持する
     */
    void Finalize();

private:
    /** @brief 現在選択されているマテリアルのインデックス */
    size_t currentMaterialIndex_;

    /** @brief マネージャーが保持している全マテリアルのリスト */
    std::vector<Material> materials_;

    /**
     * @brief 各色とも照明を有効にし UV を変換しない状態で登録する
     */
    void InitMaterials();
};

} // namespace engine::graphics
