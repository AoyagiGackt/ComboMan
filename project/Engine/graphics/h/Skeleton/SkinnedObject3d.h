/**
 * @file SkinnedObject3d.h
 * @brief アニメーションするスキンメッシュのオブジェクト（SkinnedObject3d）の宣言
 */
#pragma once
#include "PipelineHelper.h"
#include "Animation.h"
#include "MakeAffine.h"
#include "ModelCommon.h"
#include "ObjectMaterialLayout.h"
#include "PoseLayer.h"
#include "Skeleton.h"
#include "SkinCS.h"
#include "SkinCommon.h"
#include "SkinnedModel.h"
#include <string>
#include <array>
#include <wrl/client.h>

#ifdef USE_IMGUI
#include "SkeletonOverlayRenderer.h"
#include <memory>
#endif

namespace engine::graphics {

class Camera;
class Object3dCommon;
class ShadowManager;
class OutlineEffect;

// スキニング（ボーンアニメーション）付き3Dオブジェクト
// SkinnedModel + Skeleton + Animationを組み合わせて毎フレーム描画する
/**
 * @brief GPUスキニングによるボーンアニメーション付き3Dオブジェクトの描画クラス
 * @details SkinnedModel（頂点・ボーン情報）とSkeleton（ジョイント階層）とAnimation（キーフレーム）を
 *          毎フレーム合成してCSでスキニングした頂点、またはフォールバックのVS内ボーン計算で描画する
 */
class SkinnedObject3d {
public:
    /**
     * @brief 全インスタンス共通で参照するカメラを設定する
     * @param camera Update()/Draw()でview/projection行列取得に使うカメラ
     */
    static void SetCommonCamera(Camera* camera);
    /** @brief 全インスタンス共通で参照しているカメラを返す（一時的に差し替えて戻す時に使う） */
    static Camera* GetCommonCamera() {
        return sCommonCamera;
    }
    /**
     * @brief 全インスタンス共通のObject3dCommon（ライト・共有描画設定）を設定する
     * @param objectCommon Draw()でライト設定の取得に使うObject3dCommonインスタンス
     */
    static void SetCommonObjectCommon(Object3dCommon* objectCommon);
    /**
     * @brief 全インスタンス共通のShadowManagerを設定する
     * @param shadowManager Draw()でシャドウマップSRVのバインドに使うShadowManagerインスタンス
     */
    static void SetCommonShadowManager(ShadowManager* shadowManager);
    /**
     * @brief 全インスタンス共通のModelCommon（CSスキニング済みパスのPSO）を設定する
     * @param modelCommon Draw()でCSスキニング結果を描画する際に使うModelCommonインスタンス
     */
    static void SetCommonModelCommon(ModelCommon* modelCommon);

    /**
     * @brief スキンモデルの描画共通設定を作り、全インスタンス共通のModelCommonとカメラ（通常モデルと同じもの）を設定する
     * @param modelCommon 通常モデルの描画共通設定（デバイスの取得とCSスキニング後の描画に使う）
     * @return 作ったSkinCommon（呼び出し側が持ち、SkinnedObject3d::Initializeに渡す）
     */
    static std::unique_ptr<SkinCommon> CreateSharedCommon(ModelCommon* modelCommon);

    /**
     * @brief 変換行列・マテリアル・スキニングパレットの定数バッファを確保し既定値で初期化する
     * @param skinCommon 描画に使うPSO・ルートシグネチャを保持するSkinCommonインスタンス
     */
    void Initialize(SkinCommon* skinCommon);

    /** @brief モデルを参照し共通描画設定も登録済みなら計算シェーダーのスキニングを準備する */
    void SetModel(SkinnedModel* model); // SkinCSの初期化も行う
    /**
     * @brief 再生クリップを受け取り再生時刻を先頭に戻す
     * @param anim 次に流すクリップ
     * @param blendSeconds 今の姿勢から次のクリップへなめらかに移る秒数（0ならすぐ切り替える）
     */
    void SetAnimation(Animation anim, float blendSeconds = 0.0f);
    /** @brief スケルトンを差し替える（値で受け取りstd::moveで持つ） */
    void SetSkeleton(Skeleton skeleton) {
        skeleton_ = std::move(skeleton);
        appliedLayerRotations_.clear(); // 添字が別のスケルトンを指さないよう巻き戻し情報を捨てる
        appliedLayerTranslations_.clear();
        hasEvaluatedPose_ = false; // 別の骨組みの姿勢からは混ぜられない
        StopAnimationBlend();
    }

    /**
     * @brief ベースアニメの上に重ねるポーズレイヤーを設定する（nullptrで解除）
     * @note レイヤーの寿命は呼び出し側が管理する（このオブジェクトより長く生存させること）
     */
    void SetPoseLayer(const IPoseLayer* layer) {
        poseLayer_ = layer;
    }
    /** @brief 環境マップのキューブマップのファイルパスを設定する */
    void SetEnvCubemapFilePath(const std::string& path) {
        envCubemapFilePath_ = path;
    }

    /** @brief 次のUpdateでワールド行列を組み立てる際の平行移動量を指定する */
    void SetPosition(const Vector3& pos) {
        transform_.translate = pos;
    }
    /** @brief 次のUpdateで使う各軸の回転角をラジアンで指定する */
    void SetRotation(const Vector3& rot) {
        transform_.rotate = rot;
    }
    /** @brief 次のUpdateで使う各軸の倍率を指定する、等倍は1 */
    void SetScale(const Vector3& scale) {
        transform_.scale = scale;
    }
    /** @brief 更新ごとの再生時間の進みに掛ける倍率を指定する */
    void SetAnimSpeed(float s) {
        animSpeed_ = s;
    }
    // スクラブ再生用  アニメーション時刻を直接指定する
    // （SetAnimation()は呼ぶ度に0へ戻すため、クリップ更新直後にこれで再生位置を復元する）
    /** @brief クリップを切り替えた後のスクラブ位置を再生時刻で指定する */
    void SetAnimTime(float t) {
        animTime_ = t;
        StopAnimationBlend(); // 指定した時刻の姿勢をそのまま見せる
    }

    /** @brief 色を設定する */
    void SetColor(const Vector4& color) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::color, color);
    }
    /** @brief ライティングを使うかを設定する */
    void SetEnableLighting(bool enable) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::enableLighting, enable ? 1 : 0);
    }

    /** @brief 照明が有効なときに輪郭に加える光の色を指定する */
    void SetRimColor(const Vector3& color) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::rimColor, color);
    }
    /** @brief 輪郭の明るさの集中度を描画用のマテリアルに記録する */
    void SetRimPower(float power) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::rimPower, power);
    }
    /** @brief 輪郭に加える光の強度を描画用のマテリアルに記録する */
    void SetRimIntensity(float intensity) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::rimIntensity, intensity);
    }
    /** @brief このオブジェクトの描画でリムライトを適用するかを指定する */
    void SetEnableRim(bool enable) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::enableRim, enable ? 1 : 0);
    }

    /** @brief 追加のワールド変換を掛ける前の平行移動量を返す */
    Vector3 GetPosition() const {
        return transform_.translate;
    }
    /** @brief 各軸の回転角をラジアンで返す */
    Vector3 GetRotation() const {
        return transform_.rotate;
    }
    /** @brief 各軸の倍率を返す、等倍は1 */
    Vector3 GetScale() const {
        return transform_.scale;
    }
    /** @brief 更新ごとの再生時間の倍率を返す、等速は1 */
    float GetAnimSpeed() const {
        return animSpeed_;
    }

    // 武器アタッチ等でジョイント行列を参照するためのゲッター
    // （skeletonSpaceMatrixはUpdate()後に最新になる）
    const Skeleton& GetSkeleton() const {
        return skeleton_;
    }
    /** @brief 直近のUpdateで計算した配置を参照する */
    const Matrix4x4& GetWorldMatrix() const {
        return worldMatrix_;
    }
    /** @brief 位置・回転・拡大率から作ったワールド行列の後に掛ける行列を設定する（ワールド空間の軸で回す時などに使う） */
    void SetWorldPostTransform(const Matrix4x4& matrix) {
        worldPostTransform_ = matrix;
        useWorldPostTransform_ = true;
    }
    /** @brief ワールド行列の後に掛ける行列を外して位置・回転・拡大率だけに戻す */
    void ClearWorldPostTransform() {
        useWorldPostTransform_ = false;
    }
    /** @brief ワールド行列の後に掛ける行列を設定しているか */
    bool HasWorldPostTransform() const {
        return useWorldPostTransform_;
    }

    /**
     * @brief アニメーションを適用してスケルトンとスキニングパレット、ワールド行列を更新する
     * @note カメラと影の行列は描く直前に計算するので止めている間に呼ばなくても画面に張り付かない
     */
    void Update();
    /**
     * @brief スキニング済み頂点を描画する（CSスキニング可ならCS結果を、不可ならVS内ボーン計算にフォールバックする）
     */
    void Draw();
    /**
     * @brief ImGui有効時にスケルトンのジョイント・ボーンをワールド空間へデバッグ描画する
     */
    void DiagnosticsDraw();

    /**
     * @brief アウトライン2パス描画（OutlineEffect::BeginOutlinePass()の後に呼ぶ）
     * @note CSスキニング（skinCSReady_）でのみ対応、Draw()より先に呼ばれる想定のため、
     *       スキニング結果を自前でDispatchし直す
     */
    void DrawOutline(OutlineEffect* effect);

private:
    /** @brief 今のカメラとライトから描画に使う行列を計算する */
    void RefreshViewMatrices();
    /** @brief 計算済みスキン頂点を三角形として描画する */
    void DrawSkinnedVertices(ID3D12GraphicsCommandList* cmd);

    /** @brief どちらの描画パスでも同じスロット（0: マテリアル、1: 変換行列、3: ライト、4: 影、5: 環境マップ）を設定する */
    void BindSharedSlots(ID3D12GraphicsCommandList* cmd) const;
    /** @brief シェーダーと共有する最大ジョイント数 */
    static constexpr int kMaxJoints = 128;
    /** @brief 定数バッファが参照できる最大バイト数 */
    static constexpr size_t kMaxConstantBufferBytes = 64 * 1024;
    static_assert(sizeof(Matrix4x4) * kMaxJoints <= kMaxConstantBufferBytes);

    /** @brief 描画時点の変換行列をフレーム領域へ転送する */
    D3D12_GPU_VIRTUAL_ADDRESS UploadTransform() const;
    /** @brief 描画時点の質感設定をフレーム領域へ転送する */
    D3D12_GPU_VIRTUAL_ADDRESS UploadMaterial() const;
    /** @brief 計算時点のスキニング行列をフレーム領域へ転送する */
    D3D12_GPU_VIRTUAL_ADDRESS UploadPalette() const;

    /**
     * @brief VSに渡す座標変換用定数バッファのレイアウト（SkinnedVS.hlsl / Object3dVS.hlslと一致させる）
     */
    struct TransformationMatrix {
        Matrix4x4 wvp;
        Matrix4x4 world;
        Matrix4x4 worldInverseTranspose; ///< Worldの逆転置行列（非均一スケール対応法線変換用）
        Matrix4x4 lightVP;
    };

    static Camera* sCommonCamera;
    static Object3dCommon* sCommonObjectCommon;
    static ShadowManager* sCommonShadowManager;
    static ModelCommon* sCommonModelCommon;

    SkinCommon* skinCommon_ = nullptr;
    SkinnedModel* model_ = nullptr;

    SkinCS skinCS_;
    bool skinCSReady_ = false;

    /**
     * @brief model_とskinCommon_が両方設定済みならSkinCSを初期化する（未設定時は何もしない）
     */
    void InitializeSkinCS();

    std::string envCubemapFilePath_;

    Skeleton skeleton_;
    Animation animation_;
    float animTime_ = 0.0f;
    float animSpeed_ = 1.0f;

    std::vector<QuaternionTransform> blendFromPose_; ///< クリップを切り替えた瞬間の各ボーンの姿勢（混ぜていない時は空）
    float blendSeconds_ = 0.0f; ///< 切り替えにかける秒数
    float blendElapsed_ = 0.0f; ///< 切り替えてからの秒数
    bool hasEvaluatedPose_ = false; ///< 今の骨組みで姿勢を一度でも作ったか

    /** @brief 前のクリップの姿勢と混ぜるのをやめる */
    void StopAnimationBlend() {
        blendFromPose_.clear();
    }
    /** @brief 切り替えの途中なら前のクリップの姿勢を今の姿勢に混ぜる */
    void ApplyAnimationBlend();

    /** @brief レイヤーを掛ける前のボーン回転 */
    struct SavedJointRotation {
        int32_t jointIndex;
        Quaternion rotate;
    };

    /** @brief レイヤーを掛ける前のボーン位置 */
    struct SavedJointTranslation {
        int32_t jointIndex; ///< 対象のジョイント番号
        Vector3 translate; ///< 親空間での元の位置
    };

    /// 次の評価で元に戻すボーン位置
    std::vector<SavedJointTranslation> appliedLayerTranslations_;
    /// レイヤーから集めた位置の差分の作業領域
    std::vector<PoseLayerTranslation> translationScratch_;

    /** @brief 指定したボーンのローカル位置だけを書き換える */
    void SetJointTranslation(int32_t jointIndex, const Vector3& translate);

    const IPoseLayer* poseLayer_ = nullptr;
    /// 前回の評価でレイヤーを掛ける前の回転（次の評価の頭で戻して差分が積み重ならないようにする）
    std::vector<SavedJointRotation> appliedLayerRotations_;
    /// レイヤーから集めた差分回転の作業領域（毎フレーム確保し直さないよう保持する）
    std::vector<PoseLayerRotation> layerScratch_;

    /** @brief 前回レイヤーで書き換えたボーンの回転と位置を元に戻す */
    void RestoreLayerTransforms();
    /** @brief レイヤーの回転と位置の差分をボーンへ掛け、元の値を記録する */
    void ApplyPoseLayer();

    Transform transform_ { { 1, 1, 1 }, { 0, 0, 0 }, { 0, 0, 0 } };
    Matrix4x4 worldMatrix_ = MakeIdentity4x4();
    Matrix4x4 worldPostTransform_ = MakeIdentity4x4(); ///< ワールド行列の後に掛ける行列
    bool useWorldPostTransform_ = false; ///< worldPostTransform_を掛けるか

#ifdef USE_IMGUI
    std::unique_ptr<SkeletonOverlayRenderer> skeletonDebugRenderer_;
#endif

    /** @brief CPU側で保持する変換行列 */
    TransformationMatrix transformationMatrix_ {};

    // Object3dPS.hlslのMaterial構造体と一致する共用レイアウト（Object3dと共通）
    /** @brief CPU側で保持する質感設定 */
    ObjectMaterialLayout material_ {};

    /** @brief CPU側で保持するスキニング行列の配列 */
    std::array<Matrix4x4, kMaxJoints> palette_ {};
};

} // namespace engine::graphics
