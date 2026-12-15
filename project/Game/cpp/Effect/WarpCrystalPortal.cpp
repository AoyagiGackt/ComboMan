/**
 * @file WarpCrystalPortal.cpp
 * @brief ワープの入口の目印になる結晶（WarpCrystalPortal）の実装
 */
#include "WarpCrystalPortal.h"
#include "EngineContext.h"
#include "GameConstants.h"
#include "ModelManager.h"
#include <cmath>
using namespace engine::graphics;

namespace engine::game {
namespace {
// 使うモデル（ギミックと同じパレットで塗った結晶、かけらはエネルギーコアの形を流用する）
constexpr const char* kCrystalModel = "Resources/block/gimmick/gimmick_warp_crystal.obj";
constexpr const char* kShardModel = "Resources/block/gimmick/gimmick_core.obj";
constexpr const char* kPalette = "Resources/block/gimmick/gimmick_palette.png";

// 大きな結晶（前の積んだブロックと同じくらいの高さに収める）
constexpr float kCrystalHeight = 1.6f; // 足元から結晶の中心までの高さ
constexpr Vector3 kCrystalScale = { 1.0f, 2.6f, 1.0f }; // 縦長に伸ばす
constexpr float kCrystalSpinSpeed = 0.8f; // 縦の軸まわりに回る速さ（毎秒のラジアン）
constexpr float kBobAmplitude = 0.15f; // 上下に揺れる幅
constexpr float kBobSpeed = 1.6f; // 上下に揺れる速さ（毎秒のラジアン）

// 周りを回るかけら
constexpr float kShardScale = 0.35f; // かけらの大きさ
constexpr float kShardOrbitRadius = 1.1f; // 結晶の中心から回る半径
constexpr float kShardOrbitSpeed = 1.2f; // 回る速さ（毎秒のラジアン）
constexpr float kShardHeightSpread = 0.7f; // かけらごとに上下へずらす幅
constexpr float kShardBobAmplitude = 0.2f; // かけらが上下に揺れる幅
constexpr float kShardSpinSpeed = 2.5f; // かけら自身が回る速さ（毎秒のラジアン）
constexpr float kShardTilt = 0.4f; // かけらを傾けて回りながら角を見せる角度（ラジアン）
} // namespace

/** @brief 結晶とかけらを作って置く（シーンの初期化で一度だけ呼ぶ、ゲーム中には作らない） */
void WarpCrystalPortal::Initialize(ModelCommon* modelCommon, const Vector3& base, const Vector4& color) {
    base_ = base;
    time_ = 0.0f;
    // 光って見えるよう、前のブロックと同じくライティングを切って色をそのまま出す
    const auto create = [&](const char* modelPath, const Vector3& scale) {
        auto object = std::make_unique<Object3d>();
        object->Initialize(modelCommon);
        object->SetModel(engine::Services().models->GetOrLoad(modelCommon, modelPath, kPalette));
        object->SetEnableLighting(false);
        object->SetScale(scale);
        object->SetColor(color);
        return object;
    };
    crystal_ = create(kCrystalModel, kCrystalScale);
    for (auto& shard : shards_) {
        shard = create(kShardModel, { kShardScale, kShardScale, kShardScale });
    }
    ApplyPose();
    RefreshTransforms();
}

/** @brief 回転と揺れを進め、色を塗り直して行列を作り直す */
void WarpCrystalPortal::Update(float dt, const Vector4& color) {
    time_ += dt;
    crystal_->SetColor(color);
    for (auto& shard : shards_) {
        shard->SetColor(color);
    }
    ApplyPose();
    RefreshTransforms();
}

/** @brief 動きを進めずに行列だけ作り直す（エディタ表示中などでカメラだけ動く時に、古い行列のまま描かないように） */
void WarpCrystalPortal::RefreshTransforms() {
    crystal_->Update();
    for (auto& shard : shards_) {
        shard->Update();
    }
}

/** @brief 今の経過時間から結晶とかけらの位置と向きを決める */
void WarpCrystalPortal::ApplyPose() {
    // 大きな結晶は足元の上に浮かべ、ゆっくり回しながら上下に揺らす
    const float centerY = base_.y + kCrystalHeight + std::sin(time_ * kBobSpeed) * kBobAmplitude;
    crystal_->SetPosition({ base_.x, centerY, base_.z });
    crystal_->SetRotation({ 0.0f, time_ * kCrystalSpinSpeed, 0.0f });
    // かけらは等間隔に並べて結晶の周りを回して1つずつ高さと揺れの拍をずらす
    for (int i = 0; i < kShardCount; ++i) {
        const float phase = gameConstants::kTwoPi * static_cast<float>(i) / static_cast<float>(kShardCount);
        const float angle = time_ * kShardOrbitSpeed + phase;
        const float heightOffset = kShardHeightSpread * std::sin(phase) + std::sin(time_ * kBobSpeed + phase) * kShardBobAmplitude;
        shards_[i]->SetPosition({ base_.x + std::cos(angle) * kShardOrbitRadius, centerY + heightOffset,
            base_.z + std::sin(angle) * kShardOrbitRadius });
        shards_[i]->SetRotation({ kShardTilt, time_ * kShardSpinSpeed + phase, 0.0f });
    }
}

/** @brief 結晶とかけらを描く */
void WarpCrystalPortal::Draw() {
    crystal_->Draw();
    for (auto& shard : shards_) {
        shard->Draw();
    }
}

/** @brief SSAOの法線の写し取りに結晶とかけらを描く */
void WarpCrystalPortal::DrawForNormalCapture() {
    crystal_->DrawForNormalCapture();
    for (auto& shard : shards_) {
        shard->DrawForNormalCapture();
    }
}

} // namespace engine::game
