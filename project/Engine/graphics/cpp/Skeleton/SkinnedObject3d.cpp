/**
 * @file SkinnedObject3d.cpp
 * @brief アニメーションするスキンメッシュのオブジェクト（SkinnedObject3d）の実装
 */
#include "SkinnedObject3d.h"
#include "FrameUploadAllocator.h"
#include "FrustumCulling.h"
#include "PipelineHelper.h"
#include "EngineConstants.h"
#include "ResourceAlignment.h"
#include "Camera.h"
#include "LightManager.h"
#include "Logger.h"
#include "ModelCommon.h"
#include "Object3d.h"
#include "Object3dCommon.h"
#include "OutlineEffect.h"
#include "ShadowManager.h"
#include "SrvManager.h"
#include "TextureManager.h"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace engine::graphics {
namespace {

// アニメーション更新のフレームレート
constexpr float kAnimationFramesPerSecond = engineConstants::kTargetFps;
/** @brief 画面外の判定で、構えの姿勢の箱を広げる割合（動きで手足や体が構えの箱から大きくはみ出すので、静止物より広く取る） */
constexpr float kSkinnedCullingBoundsPadding = 1.0f;
// 始めと終わりをゆるやかにする補間の式3t^2 - 2t^3の係数
constexpr float kSmoothStepA = 3.0f;
constexpr float kSmoothStepB = 2.0f;

}

using namespace Microsoft::WRL;

Camera* SkinnedObject3d::sCommonCamera = nullptr;
Object3dCommon* SkinnedObject3d::sCommonObjectCommon = nullptr;
ShadowManager* SkinnedObject3d::sCommonShadowManager = nullptr;
ModelCommon* SkinnedObject3d::sCommonModelCommon = nullptr;

/** @brief 全インスタンス共通で参照するカメラを設定する */
void SkinnedObject3d::SetCommonCamera(Camera* camera) {
    sCommonCamera = camera;
}
/** @brief 全インスタンス共通のObject3dCommon（ライト・共有描画設定）を設定する */
void SkinnedObject3d::SetCommonObjectCommon(Object3dCommon* oc) {
    sCommonObjectCommon = oc;
}
/** @brief 全インスタンス共通のShadowManagerを設定する */
void SkinnedObject3d::SetCommonShadowManager(ShadowManager* sm) {
    sCommonShadowManager = sm;
}
/** @brief 全インスタンス共通のModelCommon（CSスキニング済みパスのPSO）を設定する */
void SkinnedObject3d::SetCommonModelCommon(ModelCommon* mc) {
    sCommonModelCommon = mc;
}

/** @brief スキンモデルの描画共通設定を作り、全インスタンス共通のModelCommonとカメラ（通常モデルと同じもの）を設定する */
std::unique_ptr<SkinCommon> SkinnedObject3d::CreateSharedCommon(ModelCommon* modelCommon) {
    auto skinCommon = std::make_unique<SkinCommon>();
    skinCommon->Initialize(modelCommon->GetDxCommon());
    SetCommonModelCommon(modelCommon);
    SetCommonCamera(Object3d::GetCommonCamera());
    return skinCommon;
}

/** @brief 描画するモデルを設定する */
void SkinnedObject3d::SetModel(SkinnedModel* model) {
    model_ = model;
    InitializeSkinCS();
}

/** @brief model_とskinCommon_が両方設定済みならSkinCSを初期化する（未設定時は何もしない） */
void SkinnedObject3d::InitializeSkinCS() {
    if (!model_ || !skinCommon_) {
        return;
    }

    skinCS_.Initialize(skinCommon_->GetDxCommon(),
        model_->GetVertexResource(),
        model_->GetVertexCount());
    skinCSReady_ = true;
}

/** @brief 変換行列・マテリアル・スキニングパレットの定数バッファを確保し既定値で初期化する */
void SkinnedObject3d::Initialize(SkinCommon* skinCommon) {
    skinCommon_ = skinCommon;

    // 定数はCPU側で編集して各描画でフレーム専用領域へ転送する
    material_ = ObjectMaterialLayout { }; // 既定値（ライティング有効・リム無効など）
    material_.uvTransform = MakeIdentity4x4();

    // パレット: 256バイト境界に合わせる（128 * 64 = 8192はすでに倍数）
    for (int i = 0; i < kMaxJoints; ++i) {
        palette_[i] = MakeIdentity4x4();
    }

#ifdef USE_IMGUI
    skeletonDebugRenderer_ = std::make_unique<SkeletonOverlayRenderer>();
    skeletonDebugRenderer_->Initialize(skinCommon_->GetDxCommon());
#endif
}

/** @brief 指定したボーンのローカル位置だけを書き換える */
void SkinnedObject3d::SetJointTranslation(int32_t jointIndex, const Vector3& translate) {
    QuaternionTransform transform = skeleton_.GetJoint(jointIndex).transform;
    transform.translate = translate;
    skeleton_.SetJointTransform(jointIndex, transform);
}

/** @brief 前回レイヤーで書き換えたボーンの回転と位置を元に戻す */
void SkinnedObject3d::RestoreLayerTransforms() {
    for (auto it = appliedLayerTranslations_.rbegin(); it != appliedLayerTranslations_.rend(); ++it) {
        if (it->jointIndex >= 0 && it->jointIndex < static_cast<int32_t>(skeleton_.GetJointCount())) {
            SetJointTranslation(it->jointIndex, it->translate);
        }
    }
    appliedLayerTranslations_.clear();
    // 同じ骨に複数回掛けた場合でも最初の回転へ戻るよう、記録と逆順に戻す
    for (auto it = appliedLayerRotations_.rbegin(); it != appliedLayerRotations_.rend(); ++it) {
        if (it->jointIndex >= 0 && it->jointIndex < static_cast<int32_t>(skeleton_.GetJointCount())) {
            skeleton_.SetJointRotation(it->jointIndex, it->rotate);
        }
    }
    appliedLayerRotations_.clear();
}

/** @brief レイヤーの回転と位置の差分をボーンへ掛け、元の値を記録する */
void SkinnedObject3d::ApplyPoseLayer() {
    if (poseLayer_ == nullptr) {
        return;
    }
    layerScratch_.clear();
    poseLayer_->Collect(skeleton_, layerScratch_);

    for (const PoseLayerRotation& layer : layerScratch_) {
        if (layer.jointIndex < 0 || layer.jointIndex >= static_cast<int32_t>(skeleton_.GetJointCount())) {
            continue;
        }
        const Joint& joint = skeleton_.GetJoint(layer.jointIndex);
        appliedLayerRotations_.push_back({ layer.jointIndex, joint.transform.rotate });
        // 差分はボーンのローカル軸で先に掛ける（ベースの姿勢を保ったまま、その骨だけを捻る）
        skeleton_.SetJointRotation(layer.jointIndex, Normalize(Multiply(joint.transform.rotate, layer.delta)));
    }

    translationScratch_.clear();
    poseLayer_->CollectTranslations(skeleton_, translationScratch_);
    for (const PoseLayerTranslation& layer : translationScratch_) {
        if (layer.jointIndex < 0 || layer.jointIndex >= static_cast<int32_t>(skeleton_.GetJointCount())) {
            continue;
        }
        const Vector3 translate = skeleton_.GetJoint(layer.jointIndex).transform.translate;
        appliedLayerTranslations_.push_back({ layer.jointIndex, translate });
        SetJointTranslation(layer.jointIndex, translate + layer.offset);
    }
}

/** @brief 再生クリップを差し替え秒数があれば今の姿勢を覚えて混ぜ始める */
void SkinnedObject3d::SetAnimation(Animation anim, float blendSeconds) {
    StopAnimationBlend();
    if (blendSeconds > 0.0f && hasEvaluatedPose_) {
        // 重ねた差分は切り替えた後も毎回掛け直されるので差分を外した土台の姿勢だけを覚える
        RestoreLayerTransforms();
        const size_t jointCount = skeleton_.GetJointCount();
        blendFromPose_.reserve(jointCount);
        for (size_t i = 0; i < jointCount; ++i) {
            blendFromPose_.push_back(skeleton_.GetJoint(static_cast<int32_t>(i)).transform);
        }
        blendSeconds_ = blendSeconds;
        blendElapsed_ = 0.0f;
    }
    animation_ = std::move(anim);
    animTime_ = 0.0f;
}

/** @brief 切り替えた瞬間の姿勢から今のクリップの姿勢へ時間をかけて寄せる */
void SkinnedObject3d::ApplyAnimationBlend() {
    if (blendFromPose_.empty()) {
        return;
    }
    // 再生を止めたまま見た目だけ更新する呼び出しでは進めない
    if (animSpeed_ != 0.0f) {
        blendElapsed_ += 1.0f / kAnimationFramesPerSecond;
    }
    if (blendElapsed_ >= blendSeconds_ || blendFromPose_.size() != skeleton_.GetJointCount()) {
        StopAnimationBlend();
        return;
    }
    const float ratio = blendElapsed_ / blendSeconds_;
    const float weight = ratio * ratio * (kSmoothStepA - kSmoothStepB * ratio);
    for (size_t i = 0; i < blendFromPose_.size(); ++i) {
        const int32_t jointIndex = static_cast<int32_t>(i);
        const QuaternionTransform& from = blendFromPose_[i];
        QuaternionTransform pose = skeleton_.GetJoint(jointIndex).transform;
        pose.scale = Lerp(from.scale, pose.scale, weight);
        pose.rotate = Normalize(Slerp(from.rotate, pose.rotate, weight));
        pose.translate = Lerp(from.translate, pose.translate, weight);
        skeleton_.SetJointTransform(jointIndex, pose);
    }
}

/** @brief アニメーションを適用してスケルトンとスキニングパレット、ワールド行列を更新する */
void SkinnedObject3d::Update() {
    if (!model_) {
        return;
    }

    // 前回レイヤーで書き換えた回転と位置を戻してからベースを評価する
    // （ベースアニメにキーの無いボーンは上書きされないため、戻さないと差分が毎回積み重なる）
    RestoreLayerTransforms();

    // アニメーション時刻を進める
    if (animation_.duration > 0.0f) {
        animTime_ = std::fmod(animTime_ + animSpeed_ / kAnimationFramesPerSecond, animation_.duration);
    }

    // スケルトン各ジョイントにアニメーションを適用
    for (size_t jointIndex = 0; jointIndex < skeleton_.GetJointCount(); ++jointIndex) {
        const Joint& joint = skeleton_.GetJoint(jointIndex);
        auto it = animation_.nodeAnimations.find(joint.name);
        if (it != animation_.nodeAnimations.end()) {
            const NodeAnimation& na = it->second;
            QuaternionTransform transform = joint.transform;
            if (!na.translate.keyframes.empty()) {
                transform.translate = CalculateValue(na.translate, animTime_);
            }

            if (!na.rotate.keyframes.empty()) {
                transform.rotate = CalculateValue(na.rotate, animTime_);
            }

            if (!na.scale.keyframes.empty()) {
                transform.scale = CalculateValue(na.scale, animTime_);
            }
            skeleton_.SetJointTransform(joint.index, transform);
        }
    }

    ApplyAnimationBlend();
    ApplyPoseLayer();
    skeleton_.Update();
    hasEvaluatedPose_ = true;

    // スキニングパレット = inverseBindMatrix * skeletonSpaceMatrix
    const auto& boneNames = model_->GetBoneNames();
    const auto& ibms = model_->GetInverseBindMatrices();
    static std::unordered_set<std::string> sWarnedBones;
    for (uint32_t i = 0; i < static_cast<uint32_t>(boneNames.size()) && i < kMaxJoints; ++i) {
        const auto jointIndex = skeleton_.FindJointIndex(boneNames[i]);
        if (jointIndex) {
            palette_[i] = Multiply(ibms[i], skeleton_.GetJoint(*jointIndex).skeletonSpaceMatrix);
        } else {
            // ボーン名がスケルトンに存在しない場合、パレットは単位行列のまま（初期化済み）
            if (sWarnedBones.insert(boneNames[i]).second) {
                Logger::LogWarning("Bone '" + boneNames[i] + "' not found in skeleton. Palette index " + std::to_string(i) + " will remain identity.");
            }
        }
    }

    worldMatrix_ = MakeAffineMatrix(transform_.scale, transform_.rotate, transform_.translate);
    if (useWorldPostTransform_) {
        worldMatrix_ = Multiply(worldMatrix_, worldPostTransform_);
    }
    transformationMatrix_.world = worldMatrix_;
    transformationMatrix_.worldInverseTranspose = Transpose(Inverse(worldMatrix_));

    material_.shadingType = LightManager::GetInstance()->GetLightingMode();
}

/** @brief 更新が止まっていても古いカメラのまま描かれないよう描く直前の値で行列を作る */
void SkinnedObject3d::RefreshViewMatrices() {
    Matrix4x4 viewProjection = MakeIdentity4x4();
    if (sCommonCamera) {
        viewProjection = Multiply(sCommonCamera->GetViewMatrix(), sCommonCamera->GetProjectionMatrix());
        material_.cameraWorldPos = sCommonCamera->GetTranslate();
    }
    transformationMatrix_.wvp = Multiply(worldMatrix_, viewProjection);
    // シェーダーはモデル内の座標にそのまま掛けるので、ワールド行列を先に掛けておく
    // 場面ごとの渡し忘れで前の場面の影を拾わないよう通常モデルと同じ行列を使う
    transformationMatrix_.lightVP = Multiply(worldMatrix_, Object3d::GetLightViewProjection());
}

/** @brief ImGui有効時にスケルトンのジョイント・ボーンをワールド空間へデバッグ描画する */
void SkinnedObject3d::DiagnosticsDraw() {
#ifdef USE_IMGUI
    if (skeletonDebugRenderer_) {
        skeletonDebugRenderer_->Draw(skeleton_, worldMatrix_, sCommonCamera);
    }
#endif
}

/** @brief 変換行列のスナップショットをGPU用のフレーム領域へ書き込む */
D3D12_GPU_VIRTUAL_ADDRESS SkinnedObject3d::UploadTransform() const {
    return skinCommon_->GetDxCommon()->GetFrameUploadAllocator().Allocate(&transformationMatrix_, sizeof(transformationMatrix_));
}

/** @brief 質感設定のスナップショットをGPU用のフレーム領域へ書き込む */
D3D12_GPU_VIRTUAL_ADDRESS SkinnedObject3d::UploadMaterial() const {
    return skinCommon_->GetDxCommon()->GetFrameUploadAllocator().Allocate(&material_, sizeof(material_));
}

/** @brief スキニングパレットのスナップショットをGPU用のフレーム領域へ書き込む */
D3D12_GPU_VIRTUAL_ADDRESS SkinnedObject3d::UploadPalette() const {
    return skinCommon_->GetDxCommon()->GetFrameUploadAllocator().Allocate(palette_.data(), sizeof(palette_));
}

/** @brief どちらの描画パスでも同じスロット（0: マテリアル、1: 変換行列、3: ライト、4: 影、5: 環境マップ）を設定する */
void SkinnedObject3d::BindSharedSlots(ID3D12GraphicsCommandList* cmd) const {
    cmd->SetGraphicsRootConstantBufferView(pipelineHelper::modelRootSlot::kMaterial, UploadMaterial());
    cmd->SetGraphicsRootConstantBufferView(pipelineHelper::modelRootSlot::kTransform, UploadTransform());
    pipelineHelper::BindCommonLighting(cmd, sCommonObjectCommon, sCommonShadowManager);
    // 環境マップが未設定なら通常のテクスチャで代用する
    const std::string& envTexture = envCubemapFilePath_.empty() ? model_->GetTextureFilePath() : envCubemapFilePath_;
    cmd->SetGraphicsRootDescriptorTable(pipelineHelper::modelRootSlot::kEnvironment, TextureManager::GetInstance()->GetSrvHandleGPU(envTexture));
}

/** @brief スキニング済み頂点を描画する（CSスキニング可ならCS結果を、不可ならVS内ボーン計算にフォールバックする） */
void SkinnedObject3d::Draw() {
    if (!model_) {
        return;
    }
    RefreshViewMatrices();
    // 画面に映る範囲の外に完全に出ている時は、スキニングの計算ごと飛ばす（静止物と同じ切り替えに従う）
    if (Object3d::IsFrustumCullingEnabled()
        && IsPaddedBoxOutsideClipSpace(transformationMatrix_.wvp,
            model_->GetLocalBoundsMin(), model_->GetLocalBoundsMax(), kSkinnedCullingBoundsPadding)) {
        return;
    }

    ID3D12GraphicsCommandList* cmd = skinCommon_->GetDxCommon()->GetCommandList();

    if (skinCSReady_ && sCommonModelCommon) {
        // CSスキニング済みパス:
        // Draw()内でDispatchすることでコマンドリストが確実に開いている状態で実行される
        skinCS_.Dispatch(cmd, UploadPalette());

        // 計算済み頂点バッファ(position/texcoord/normal/tangent)を使い、
        // ModelCommonの標準PSO (Object3dVS + Object3dPS)で描画する
        sCommonModelCommon->CommonDrawSettings();

        // スロット0・1・3・4・5（マテリアル・変換行列・ライト・影・環境マップ）
        BindSharedSlots(cmd);
        // スロット2 (t0): テクスチャ
        const D3D12_GPU_DESCRIPTOR_HANDLE texHandle = TextureManager::GetInstance()->GetSrvHandleGPU(model_->GetTextureFilePath());
        cmd->SetGraphicsRootDescriptorTable(pipelineHelper::modelRootSlot::kTexture, texHandle);

        // CSが書き込んだ頂点バッファをセット(ボーンデータなし: pos/uv/normal/tangent)
        DrawSkinnedVertices(cmd);
    } else {
        // フォールバック: SkinCommonのPSO (SkinnedVS)でボーン計算をVS内で行う従来パス
        BindSharedSlots(cmd);

        // スロット6 (VS, b1): スキニングパレット
        cmd->SetGraphicsRootConstantBufferView(pipelineHelper::skinnedRootSlot::kPalette, UploadPalette());
        // スロット7 (PS, b2): ポイントライト
        if (sCommonObjectCommon) {
            sCommonObjectCommon->SetPointLights(cmd, pipelineHelper::skinnedRootSlot::kPointLights);
        }
        // スロット8 (PS, t3): 法線マップ（スキンドメッシュ未使用のためテクスチャで代替）
        {
            D3D12_GPU_DESCRIPTOR_HANDLE texHandle = TextureManager::GetInstance()->GetSrvHandleGPU(model_->GetTextureFilePath());
            cmd->SetGraphicsRootDescriptorTable(pipelineHelper::skinnedRootSlot::kNormalMap, texHandle);
        }
        model_->Draw(cmd);
    }
}

/** @brief アウトライン2パス描画（OutlineEffect::BeginOutlinePass()の後に呼ぶ） */
void SkinnedObject3d::DrawOutline(OutlineEffect* effect) {
    // フォールバックパス（VS内ボーン計算）は頂点レイアウトがボーンウェイト付きで
    // OutlineVSの入力（POSITION/TEXCOORD/NORMALのみ）と一致しないため未対応
    if (!model_ || !effect || !skinCSReady_) {
        return;
    }
    RefreshViewMatrices();

    ID3D12GraphicsCommandList* cmd = skinCommon_->GetDxCommon()->GetCommandList();

    // アウトラインパスはDraw()より先に呼ばれる想定なので、
    // 今フレーム分のスキニング結果をここで計算しておく（Draw()側でも再計算するが軽量なので許容）
    // ※ Dispatchはコンピュート用PSOにコマンドリストを切り替えるため、
    //    このあとBeginOutlinePass()でグラフィックス用ルートシグネチャ/PSOに戻す必要がある
    //    （通常のDraw()は直後にCommonDrawSettings()で戻しているが、こちらは戻していなかった）
    skinCS_.Dispatch(cmd, UploadPalette());
    effect->BeginOutlinePass();

    // slot 1 (VS b1): 座標変換行列（OutlineEffectのルートシグネチャに合わせる）
    cmd->SetGraphicsRootConstantBufferView(pipelineHelper::modelRootSlot::kTransform, UploadTransform());

    DrawSkinnedVertices(cmd);
}

/** @brief 計算済みスキン頂点を三角形として描画する */
void SkinnedObject3d::DrawSkinnedVertices(ID3D12GraphicsCommandList* cmd) {
    // 通常描画と輪郭描画で同じ頂点範囲を使う
    const auto& vertexBuffer = skinCS_.GetOutputVBV();
    cmd->IASetVertexBuffers(0, 1, &vertexBuffer);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(model_->GetVertexCount(), 1, 0, 0);
}

} // namespace engine::graphics
