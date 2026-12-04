/**
 * @file TrainingWeaponPickups.h
 * @brief トレーニングルームに配置された武器の表示と取得判定を管理するクラスを定義するファイル
 */
#pragma once
#include "Object3d.h"
#include "WeaponManager.h"
#include <array>
#include <memory>
namespace engine::graphics {
    class ModelCommon;
    class Model;
}
namespace engine::game {
/** @brief 配置武器の見た目と接触を管理し、装備した事実だけをシーンへ返す */
class TrainingWeaponPickups {
public:
    /** @brief 練習用に置く武器のモデルを用意する */
    void Initialize(engine::graphics::ModelCommon* models);
    /** @brief 置いてある武器の表示を進めプレイヤーが触れたら装備させる（装備した時 true） */
    bool Update(const Vector3& playerPosition, WeaponManager& weapons, float deltaSeconds);
    /** @brief 時間を進めずに武器の見た目の行列だけ更新する */
    void RefreshVisuals();
    /** @brief 置いてある武器を描画する */
    void Draw();
private:
    /** @brief トレーニング用の武器拾得物と表示情報 */
    struct Pickup {
        WeaponType type = WeaponType::kSword;
        engine::graphics::Model* model = nullptr;
        std::unique_ptr<engine::graphics::Object3d> object;
        Vector3 position = {};
        bool wasTouching = false;
    };
    engine::graphics::ModelCommon* modelCommon_ = nullptr;
    /** @brief トレーニングルームに並べる近接武器の数 */
    static constexpr int kPickupCount = 7;
    std::array<Pickup, kPickupCount> pickups_;
    float pulseTime_ = 0.0f;
};
}
