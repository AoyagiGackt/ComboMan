/**
 * @file HitboxOverlay.h
 * @brief 練習中の判定と直近の攻撃の位置を見比べるための表示
 */
#pragma once
#include "CollisionConfig.h"
#include "Sprite.h"
#include <array>
#include <chrono>
#include <deque>
#include <optional>

namespace engine::game {
class BattleTestScene;
class MeleeBladeSweep;

/** @brief 当たり判定の表示のうち、どれを出すか（全部出すと重なって見づらいので種類ごとに切り替える） */
struct HitboxViewParts {
    bool body = true; ///< プレイヤーの体の箱
    bool targets = true; ///< 敵の箱（的も動く敵も同じ当たりの大きさなので1つにまとめる）
    bool reach = true; ///< 武器の届く範囲（当たらなかった時は赤）
    bool blade = true; ///< 刃の通り道
    bool result = true; ///< 最終的に当たりを調べた箱
    bool attacks = true; ///< 固有技・乱舞の範囲
    bool swing = true; ///< ブランコの座板・乗れる円・足元
};

/** @brief テストシーンの更新中に、実際に使った判定をゲーム画像へ重ねる */
class HitboxOverlay {
public:
    /** @brief 線に使うスプライトを最初に全部作る、ゲーム中に作ったり捨てたりすると描画中の資源が消えて落ちる */
    explicit HitboxOverlay(graphics::SpriteCommon* spriteCommon);
    /** @brief 命中判定の瞬間の刃と箱をワールド座標のまま保存する */
    void RememberMelee(const AABB& reach, const MeleeBladeSweep& sweep, const std::optional<AABB>& result);
    /** @brief 一瞬だけ発生する各攻撃を別々に残す */
    enum class Attack { kSkill, kRush, kCount };
    /** @brief 判定に渡した箱を短時間残して技の間合いを確認できるようにする */
    void RememberAttack(Attack attack, const AABB& range);
    /** @brief 描画の段階で、ゲームの絵の上・ポーズ画面の下へ線と凡例を積む、Releaseでも出す */
    void Draw(BattleTestScene& scene);

private:
    using Clock = std::chrono::steady_clock;
    /** @brief 同時に出た技の判定も個別の期限まで残す */
    struct TimedRange {
        AABB range {};
        Clock::time_point until {};
    };
    TimedRange attacks_[static_cast<unsigned>(Attack::kCount)] {};
    /** @brief 多段攻撃でも各段を判定した位置に残す */
    struct MeleeSample {
        TimedRange reach;
        std::optional<AABB> blade;
        std::optional<AABB> result;
    };
    std::deque<MeleeSample> hits_;
    static constexpr std::size_t kLineCapacity = 1024; ///< 1フレームに引ける線の数、箱1つで12本使い、地形を出すと多くなる
    std::array<graphics::Sprite, kLineCapacity> lines_; ///< 線として使い回すスプライト、足りないフレームは描ける分だけ描く
};
}
