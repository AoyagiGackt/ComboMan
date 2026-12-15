/**
 * @file AnimationBlendTuning.h
 * @brief アニメーションを切り替える時に前の姿勢となめらかにつなぐ秒数（Resources/Config/animation_blend.json）
 */
#pragma once

namespace engine::game {

/** @brief 動きの種類ごとのつなぎの秒数（0ですぐ切り替える） */
struct AnimationBlendTuning {
    float locomotionSeconds = 0.12f; ///< 待機・走り・泳ぎへ移る時
    float jumpSeconds = 0.08f; ///< ジャンプへ移る時
    float attackSeconds = 0.05f; ///< 攻撃へ移る時（長いと出だしが鈍く見える）
    float bossMotionSeconds = 0.1f; ///< ボスの技の動きへ移る時
    float kneelSeconds = 0.2f; ///< ボスが膝をつく時

    /** @brief 読み込んだ秒数を返す */
    static const AnimationBlendTuning& Get();
    /** @brief 設定ファイルを読み直す */
    static void Reload();
};

} // namespace engine::game
