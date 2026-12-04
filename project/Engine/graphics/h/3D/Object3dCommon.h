/**
 * @file Object3dCommon.h
 * @brief 3Dオブジェクト共通のライティング設定を管理するファイル
 *
 * - DirectionalLight の動的更新（時刻に応じたライト方向・色・アンビエント）
 * - PointLight の追加・管理（最大 kMaxPointLights 個）
 * - シャドウマップは ShadowManager クラスが担当
 */
#pragma once
#include "DirectXCommon.h"
#include "MakeAffine.h"
#include <cstdint>
#include <wrl/client.h>
namespace engine::graphics {

/**
 * @brief 各オブジェクトが同じ照明で描かれるよう、平行光源と点光源群を共通のルート引数に割り当てる
 */
class Object3dCommon {
public:
    // ポイントライト定義

    /// シェーダー側の PointLight[8] と合わせること
    static constexpr UINT kMaxPointLights = 8;

    /**
     * @brief ポイントライト 1 個分のデータ
     * HLSL の PointLight 構造体と完全一致させること（48 バイト）
     */
    struct PointLight {
        Vector3 position; ///< ライトのワールド座標
        float radius; ///< 減衰距離（radius を超えると完全に暗くなる）
        Vector4 color; ///< ライトの色（RGB のみ使用、A は未使用）
        float intensity; ///< 明るさの倍率
        float pad[3]; ///< HLSL 16 バイトアライン用パディング
    };
    // HLSL側の PointLight 構造体とレイアウトがずれていないかをコンパイル時に検査する
    static_assert(sizeof(PointLight) == 48, "PointLight must be 48 bytes for HLSL alignment");

    // 初期化・ライティング更新

    /** @brief 描画時に転送する光源データの編集先を設定し点光源が空の状態から始める */
    void Initialize(engine::DirectXCommon* dxCommon);

    /**
     * @brief 平行光源をスロット 3 に、ポイントライト群をスロット 6 にセットする
     * @note CommonDrawSettings() の後、描画前に毎フレーム呼ぶ
     * @param commandList 描画コマンドリスト
     */
    void SetDefaultLight(ID3D12GraphicsCommandList* commandList);

    /**
     * @brief ポイントライトを指定スロットにセットする
     * @param commandList 描画コマンドリスト
     * @param rootParamSlot ルートシグネチャのスロット番号
     *        ModelCommon パイプライン → 6
     *        SkinCommon  パイプライン → 7
     */
    void SetPointLights(ID3D12GraphicsCommandList* commandList, UINT rootParamSlot);

    /**
     * @brief 時刻に合わせてライト方向・色・アンビエントを更新する
     * @param timeRatio ゲーム内時刻の進行率（0.0=18:00 〜 1.0=翌6:00）
     */
    void UpdateLight(float timeRatio);

    /** @brief 現在のライト方向を取得（ShadowManager に渡す用） */
    Vector3 GetLightDirection() const;

    // 手動ライトオーバーライド（ImGui デバッグ用）

    /**
     * @brief 手動オーバーライドを有効/無効にする
     * @note true にすると UpdateLight() が内部処理をスキップするため、
     *       Set*** で設定した値が固定される
     */
    void SetManualLightOverride(bool enable) {
        manualLightOverride_ = enable;
    }
    /** @brief ライトを手動の設定で上書きしているかを返す */
    bool GetManualLightOverride() const {
        return manualLightOverride_;
    }

    /** @brief ライト方向を手動設定（正規化済みベクトルを渡すこと） */
    void SetLightDirection(const Vector3& dir) {
        if (lightData_) {
            lightData_->direction = dir;
        }
    }

    /** @brief 平行光源の色を設定 */
    void SetLightColor(const Vector4& color) {
        if (lightData_) {
            lightData_->color = color;
        }
    }

    /** @brief 平行光源の強度を設定 */
    void SetLightIntensity(float intensity) {
        if (lightData_) {
            lightData_->intensity = intensity;
        }
    }

    /** @brief アンビエント光の色を設定 */
    void SetAmbientColor(const Vector3& color) {
        if (lightData_) {
            lightData_->ambientColor = color;
        }
    }

    /** @brief アンビエント光の強度を設定 */
    void SetAmbientIntensity(float intensity) {
        if (lightData_) {
            lightData_->ambientIntensity = intensity;
        }
    }

    /** @brief 平行光源の方向を返す、初期化前は下向きの単位ベクトルを返す */
    Vector3 GetLightDirectionRaw() const {
        return lightData_ ? lightData_->direction : Vector3 { 0, -1, 0 };
    }
    /** @brief 平行光源の RGBA を返す、初期化前は白 */
    Vector4 GetLightColor() const {
        return lightData_ ? lightData_->color : Vector4 { 1, 1, 1, 1 };
    }
    /** @brief ライトの強さを返す、初期化前は 1.0 を使う */
    float GetLightIntensity() const {
        return lightData_ ? lightData_->intensity : 1.0f;
    }
    /** @brief 環境光の RGB を返す、初期化前は白 */
    Vector3 GetAmbientColor() const {
        return lightData_ ? lightData_->ambientColor : Vector3 { 1, 1, 1 };
    }
    /** @brief 環境光の強さを返す、初期化前は既定値を使う */
    float GetAmbientIntensity() const {
        return lightData_ ? lightData_->ambientIntensity : kDefaultAmbientIntensity;
    }

    // ポイントライト管理

    /**
     * @brief 全ポイントライトをクリアする
     * @note フレーム先頭で呼び、その後 AddPointLight で必要分を追加するのが基本パターン
     */
    void ClearPointLights() {
        pointLightCount_ = 0;
        // 数はここで書いておく（描画のたびに書くと、複数のスレッドで描く時に同じ所へ同時に書くことになる）
        if (pointLightData_) {
            pointLightData_->count = pointLightCount_;
        }
    }

    /**
     * @brief ポイントライトを追加する
     * @param light 追加するポイントライトデータ
     * @note 上限（kMaxPointLights = 8）を超えると無視されます
     */
    void AddPointLight(const PointLight& light) {
        if (pointLightCount_ < kMaxPointLights && pointLightData_) {
            pointLightData_->lights[pointLightCount_++] = light;
            pointLightData_->count = pointLightCount_;
        }
    }

    /** @brief 現在登録されているポイントライト数を返す */
    UINT GetPointLightCount() const {
        return pointLightCount_;
    }

private:
    static constexpr float kDefaultAmbientIntensity = 0.3f;
    engine::DirectXCommon* dxCommon_ = nullptr;

    // 平行光源
    struct DirectionalLight {
        Vector4 color;
        Vector3 direction;
        float intensity;
        Vector3 ambientColor;
        float ambientIntensity;
    };
    // ライトの値は CPU 側に持ち、束縛するたびにこのフレーム用のアップロード領域へ写す
    // （Map したままの1本を書き換えると、GPU が前のフレームを読んでいる間に上書きする恐れがあるため）
    DirectionalLight light_ { }; ///< 平行光源の今の値
    DirectionalLight* lightData_ = nullptr; ///< light_ を指す（初期化前は nullptr）

    // ポイントライト群
    /**
     * @brief ポイントライト用定数バッファに1:1で対応する構造体（count + 最大kMaxPointLights個分の配列）
     */
    struct PointLightBuffer {
        uint32_t count;
        float pad[3];
        PointLight lights[kMaxPointLights];
    };
    static_assert(sizeof(PointLightBuffer) == 16 + 48 * 8,
        "PointLightBuffer size mismatch with HLSL");

    PointLightBuffer pointLights_ { }; ///< ポイントライト群の今の値
    PointLightBuffer* pointLightData_ = nullptr; ///< pointLights_ を指す（初期化前は nullptr）

    bool manualLightOverride_ = false; ///< true のとき UpdateLight() をスキップする
    UINT pointLightCount_ = 0; ///< AddPointLight で増える現在のライト数
};

} // namespace engine::graphics
