/**
 * @file Camera.h
 * @brief カメラの座標やビュー・プロジェクション行列を管理するファイル
 *
 * 使い方:
 *   camera->SetTranslate({0, 5, -10}); // 視点の位置を指定
 *   camera->SetRotate({0.1f, 0, 0});   // 各軸の回転角をラジアンで指定
 *   // Update() を呼ばなくても GetViewMatrix() は常に最新を返す
 */
#pragma once
#include "MakeAffine.h"
namespace engine::graphics {
/**
 * @brief カメラの姿勢と透視投影の条件を保持し描画側にビュー行列と投影行列を提供する
 *
 * 設定変更は行列を読み出すまで保留し複数の変更を一度の再計算にまとめる
 * Update を明示的に呼ぶとその場で両方の行列を更新する
 */
class Camera {
public:
    /** @brief 既定の視点とクライアント領域の縦横比で最初の行列取得に備える */
    Camera();

    /**
     * @brief 設定の変更有無にかかわらずその場で両方の行列を計算する
     * @note 行列の取得時にも保留中の変更が反映されるため
     *       通常は明示的に呼ぶ必要はありません
     */
    void Update() {
        RecalcMatrices();
    }

    // 姿勢と投影条件の変更は次の行列取得までまとめて保持する

    /** @brief 各軸の回転角をラジアンで指定し次の行列更新に反映する */
    void SetRotate(const Vector3& rotate) {
        transform_.rotate = rotate;
        isDirty_ = true;
    }
    /** @brief 視点のワールド座標を指定し次の行列更新に反映する */
    void SetTranslate(const Vector3& translate) {
        transform_.translate = translate;
        isDirty_ = true;
    }
    /** @brief 透視投影の垂直画角をラジアンで指定する */
    void SetFovY(float fovY) {
        fovY_ = fovY;
        isDirty_ = true;
    }
    /** @brief 投影先の幅を高さで割った比を次の透視投影に使う */
    void SetAspectRatio(float aspectRatio) {
        aspectRatio_ = aspectRatio;
        isDirty_ = true;
    }
    /** @brief 視点から近クリップ面までの距離を次の透視投影に使う */
    void SetNearClip(float nearClip) {
        nearClip_ = nearClip;
        isDirty_ = true;
    }
    /** @brief 視点から遠クリップ面までの距離を次の透視投影に使う */
    void SetFarClip(float farClip) {
        farClip_ = farClip;
        isDirty_ = true;
    }

    // ゲッター（常に最新の行列を返す）

    /** @brief 各軸の回転角をラジアンで参照する */
    const Vector3& GetRotate() const {
        return transform_.rotate;
    }
    /** @brief 視点のワールド座標を参照する */
    const Vector3& GetTranslate() const {
        return transform_.translate;
    }
    /** @brief カメラが保持する姿勢と位置を行列に変換する前の値で参照する */
    const Transform& GetTransform() const {
        return transform_;
    }

    /** @brief 最新のビュー行列を返す（必要なら自動再計算） */
    const Matrix4x4& GetViewMatrix() const {
        if (isDirty_) {
            RecalcMatrices();
        }
        return viewMatrix_;
    }

    /** @brief 最新のプロジェクション行列を返す（必要なら自動再計算） */
    const Matrix4x4& GetProjectionMatrix() const {
        if (isDirty_) {
            RecalcMatrices();
        }
        return projectionMatrix_;
    }

    /**
     * @brief View × Projection の合成行列を返す
     * @note DrawDiagnostics のワールド→スクリーン変換に使用します
     */
    Matrix4x4 GetViewProjectionMatrix() const {
        if (isDirty_) {
            RecalcMatrices();
        }
        return Multiply(viewMatrix_, projectionMatrix_);
    }

private:
    /** @brief カメラのワールド行列の逆行列をビュー行列とし同じ時点の投影条件でキャッシュを更新する */
    void RecalcMatrices() const;

    Transform transform_;

    mutable Matrix4x4 viewMatrix_;
    mutable Matrix4x4 projectionMatrix_;
    mutable bool isDirty_ = true; // true の間、次の Get で再計算される

    float fovY_;
    float aspectRatio_;
    float nearClip_;
    float farClip_;
};

} // namespace engine::graphics
