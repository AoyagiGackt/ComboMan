/**
 * @file Cylinder.h
 * @brief 円柱メッシュ（Cylinder）の宣言
 */
#pragma once
#include "RevolvedMeshBase.h"

namespace engine::graphics {

/** @brief 上下の半径と高さから円柱メッシュを構築する */
class Cylinder : public RevolvedMeshBase {
public:
    /** @brief 円柱のメッシュとパイプラインを用意する */
    void Initialize(engine::DirectXCommon* dxCommon,
        const std::string& textureFilePath = "Resources/Effects/gradationLine.png",
        int divisions = kDefaultDivisions);

    /** @brief 描画時に転送するマテリアルの RGBA を指定する */
    void SetColor(const Vector4& color) {
        materialData_->color = color;
    }
    /** @brief 上面の半径を設定する（頂点を作り直す） */
    void SetTopRadius(float radius) {
        topRadius_ = radius;
        RebuildVertices();
    }
    /** @brief 底面の半径を設定する（頂点を作り直す） */
    void SetBottomRadius(float radius) {
        bottomRadius_ = radius;
        RebuildVertices();
    }
    /** @brief 高さを設定する（頂点を作り直す） */
    void SetHeight(float height) {
        height_ = height;
        RebuildVertices();
    }
    /** @brief アルファテストのしきい値を設定する */
    void SetAlphaReference(float reference) {
        materialData_->alphaReference = reference;
    }

protected:
    /** @brief 頂点のクリップ空間変換に使う合成行列を描画用の定数に記録する */
    void SetWVP(const Matrix4x4& wvp) override {
        materialData_->wvp = wvp;
    }

private:
    static constexpr int kDefaultDivisions = 32;
    /** @brief 円柱用のパイプラインを生成する */
    void CreatePipeline();
    /** @brief 今の形の設定から頂点を作り直す */
    void RebuildVertices();

    /**
     * @brief Cylinder描画PS/VS用の定数バッファに1:1で対応するパラメータ構造体
     */
    struct MaterialCB {
        Matrix4x4 wvp;
        Vector4 color;
        float alphaReference;
        float pad[3];
    };

    /** @brief 描画ごとに転送するCPU側のマテリアル */
    MaterialCB material_ {};
    /** @brief 質感設定の編集先 */
    MaterialCB* materialData_ = &material_;

    float topRadius_ = 1.0f;
    float bottomRadius_ = 1.0f;
    float height_ = 3.0f;
};

} // namespace engine::graphics
