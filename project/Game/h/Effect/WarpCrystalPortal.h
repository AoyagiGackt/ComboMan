/**
 * @file WarpCrystalPortal.h
 * @brief ワープの入口の目印になる、浮かんで回る結晶と周りを回る小さなかけら（WarpCrystalPortal）
 */
#pragma once
#include "ModelCommon.h"
#include "Object3d.h"
#include "Vector3.h"
#include "Vector4.h"
#include <array>
#include <memory>

namespace engine::game {

/**
 * @brief ワープの入口に置く結晶
 * @note 大きな結晶がゆっくり回りながら上下に揺れ、小さなかけらがその周りを回る、
 *       光り方の色は置いた側のシーンが毎フレーム渡す（近づくと強く光らせるなどはシーンが決める）
 */
class WarpCrystalPortal {
public:
    /**
     * @brief 結晶とかけらを作って置く（シーンの初期化で一度だけ呼ぶ、ゲーム中には作らない）
     * @param modelCommon 描画共通設定
     * @param base        足元の位置（結晶はこの上に浮かぶ）
     * @param color       最初の色
     */
    void Initialize(engine::graphics::ModelCommon* modelCommon, const Vector3& base, const Vector4& color);

    /**
     * @brief 回転と揺れを進め、色を塗り直して行列を作り直す
     * @param dt    進める秒数
     * @param color この時の色（シーンの光り方の脈打ちを掛けた物）
     */
    void Update(float dt, const Vector4& color);

    /** @brief 動きを進めずに行列だけ作り直す（エディタ表示中などでカメラだけ動く時に、古い行列のまま描かないように） */
    void RefreshTransforms();

    /** @brief 結晶とかけらを描く */
    void Draw();

    /** @brief SSAOの法線の写し取りに結晶とかけらを描く */
    void DrawForNormalCapture();

private:
    static constexpr int kShardCount = 3; ///< 周りを回るかけらの数

    /** @brief 今の経過時間から結晶とかけらの位置と向きを決める */
    void ApplyPose();

    std::unique_ptr<engine::graphics::Object3d> crystal_; ///< 真ん中の大きな結晶
    std::array<std::unique_ptr<engine::graphics::Object3d>, kShardCount> shards_; ///< 周りを回る小さなかけら
    Vector3 base_ {}; ///< 足元の位置
    float time_ = 0.0f; ///< 置いてからの経過秒数（回転と揺れに使う）
};

} // namespace engine::game
