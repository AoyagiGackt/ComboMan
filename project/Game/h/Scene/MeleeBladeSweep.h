/**
 * @file MeleeBladeSweep.h
 * @brief 近接の段を振っている間の刃の通り道を覚え、当たりを実際に刃が通った所に絞る
 */
#pragma once
#include "CollisionConfig.h"
#include <algorithm>
#include <array>
#include <optional>

namespace engine::game {

/** @brief 直近の数フレームの刃の根元と先端を覚え、その通り道を囲む箱を返す */
class MeleeBladeSweep {
public:
    /** @brief このフレームの刃の根元と先端を足す（古いものから押し出す） */
    void Record(const Vector3& base, const Vector3& tip) {
        samples_[next_] = { base, tip };
        next_ = (next_ + 1) % kKeepFrames;
        count_ = (std::min)(count_ + 1, kKeepFrames);
    }
    /** @brief 覚えた刃を捨てる（段を振っていない間・武器を持っていない間） */
    void Clear() {
        count_ = 0;
        next_ = 0;
    }
    /**
     * @brief 武器の届く範囲の箱を、刃が通った所（横と上下にpaddingを足す）との重なりに絞る
     * @return 重なりの箱、刃を覚えていなければrangeのまま、重ならなければ無し
     * @note 奥行きは2.5Dの厚みいっぱいのrangeのままにする（刃の奥行きで狭めると手前と奥の敵に当たらない）
     */
    std::optional<AABB> Clamp(const AABB& range, float padding) const {
        const std::optional<AABB> swept = Bounds();
        if (!swept) {
            return range;
        }
        const AABB& blade = *swept;
        AABB result = range;
        result.min.x = (std::max)(range.min.x, blade.min.x - padding);
        result.max.x = (std::min)(range.max.x, blade.max.x + padding);
        result.min.y = (std::max)(range.min.y, blade.min.y - padding);
        result.max.y = (std::min)(range.max.y, blade.max.y + padding);
        if (result.min.x > result.max.x || result.min.y > result.max.y) {
            return std::nullopt;
        }
        return result;
    }

    /**
     * @brief 覚えている刃の根元と先端を全部囲む横と上下の範囲を返す
     * @return 刃を覚えていなければ無し、奥行きは最初の根元の値のままで使わない
     */
    std::optional<AABB> Bounds() const {
        if (count_ == 0) {
            return std::nullopt;
        }
        AABB blade = { samples_[0].base, samples_[0].base };
        for (int i = 0; i < count_; ++i) {
            for (const Vector3& point : { samples_[i].base, samples_[i].tip }) {
                blade.min = { (std::min)(blade.min.x, point.x), (std::min)(blade.min.y, point.y), blade.min.z };
                blade.max = { (std::max)(blade.max.x, point.x), (std::max)(blade.max.y, point.y), blade.max.z };
            }
        }
        return blade;
    }

private:
    static constexpr int kKeepFrames = 8; ///< 覚えるフレーム数（当たりの直前の振りの弧が入る長さ）

    /** @brief 1フレームぶんの刃 */
    struct Sample {
        Vector3 base; ///< 刃の根元（ワールド座標）
        Vector3 tip; ///< 刃の先端（ワールド座標）
    };
    std::array<Sample, kKeepFrames> samples_ {}; ///< 覚えた刃（輪のように使い回す）
    int count_ = 0; ///< 覚えている数
    int next_ = 0; ///< 次に書く場所
};

} // namespace engine::game
