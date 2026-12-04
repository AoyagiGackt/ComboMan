/**
 * @file CombatDepth.h
 * @brief 当たり判定の奥行きの幅を1か所で切り替える（横スクロールでは今までどおり、奥行きにも動く型では位置の前後だけ）
 */
#pragma once
#include "MathCollision.h"
#include <cmath>

namespace engine::game {

/**
 * @brief 当たり判定の奥行きの扱いの切り替え
 * @note 横スクロールの当たりの箱は奥行きを決まった薄い幅で作っており、奥行きにも動くゲームの型だと
 *       手前と奥の敵に同時に当たってしまう、型が毎フレーム SetBand で幅を決め、箱を作る所で Apply を呼ぶと
 *       その物の奥行きの前後に箱を合わせる、幅が 0 の間は何もしないので横スクロールの当たりは変わらない
 */
class CombatDepth {
public:
    /** @brief 当たりの奥行きの半分の幅を決める（0 以下で切り替えをやめる、毎フレーム型から決め直す） */
    static void SetBand(float halfDepth) {
        Instance().bandHalfDepth_ = halfDepth > 0.0f ? halfDepth : 0.0f;
    }

    /** @brief 奥行きを当たりに入れているか */
    static bool IsActive() {
        return Instance().bandHalfDepth_ > 0.0f;
    }

    /** @brief 奥行きを当たりに入れている時だけ、箱の奥行きを centerZ の前後に合わせる */
    static void Apply(AABB& box, float centerZ) {
        if (!IsActive()) {
            return;
        }
        const float half = Instance().bandHalfDepth_;
        box.min.z = centerZ - half;
        box.max.z = centerZ + half;
    }

    /** @brief 2つの奥行きが当たる近さか（奥行きを当たりに入れていなければ常に true） */
    static bool IsNear(float aZ, float bZ) {
        return !IsActive() || std::abs(aZ - bZ) <= Instance().bandHalfDepth_ * kBothSides;
    }

private:
    /** @brief 半分の幅から、2つの物の奥行きが当たる差（両側の分）を出す倍率 */
    static constexpr float kBothSides = 2.0f;

    /** @brief 幅の置き場（当たりを作る所はどこからでも同じ幅を見るので1つだけ） */
    static CombatDepth& Instance() {
        static CombatDepth sInstance;
        return sInstance;
    }

    float bandHalfDepth_ = 0.0f; ///< 当たりの奥行きの半分の幅（0 なら横スクロールのまま）
};

} // namespace engine::game
