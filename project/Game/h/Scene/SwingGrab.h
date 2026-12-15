/**
 * @file SwingGrab.h
 * @brief ブランコの座板に乗っている間のプレイヤーの位置と、飛び降りた後の横の勢い（調整値はResources/Config/swing_gimmick.json）
 */
#pragma once
#include "StageEditor.h"
#include <string>
#include <vector>

namespace engine {
class Input;
}

namespace engine::game {
class Player;

/**
 * @brief 空中で足元がブランコの座板に触れたら乗せ、ジャンプで揺れの勢いのまま飛び出させる
 * @note プレイヤーには横の速度が無いので、乗っている間は位置を毎フレーム決め直して降りた後の横の勢いは
 *       外から横へずらす量として数フレームかけて渡す、地形との当たりはいつもどおりプレイヤー側が解く
 */
class SwingGrab {
public:
    /**
     * @brief 1フレーム進める、プレイヤーが地形との当たりを解いた後に呼ぶ
     * @param player 位置を決め直すプレイヤー
     * @param input ジャンプと下の入力を読む
     * @param swings 動いているブランコの今の姿
     */
    void Update(Player& player, Input* input, const std::vector<StageEditor::SwingState>& swings);

    /** @brief 判定と表示で同じ取っ手の位置を参照する */
    static Vector3 HandlePosition(const StageEditor::SwingState& swing);
    /** @brief 足元から座板までの許容距離を表示に渡す */
    static float GrabRadius();
    /** @brief 座板から体の真ん中（プレイヤーの位置）までの高さ、乗せる位置と当たり判定の表示で同じ値を使う */
    static float RideHeight();

    /** @brief つかまっているか（つかまっている間は落下からの救出や着地の判定を気にしなくてよい） */
    bool IsHolding() const {
        return !heldName_.empty();
    }

private:
    /** @brief つかまっている間の処理、離したらfalseを返す */
    bool UpdateHold(Player& player, Input* input, const std::vector<StageEditor::SwingState>& swings);
    /** @brief 触れているブランコがあればつかまる */
    void TryGrab(Player& player, const std::vector<StageEditor::SwingState>& swings);
    /** @brief 離した後の横の勢いを少しずつ渡して弱める */
    void ApplyFling(Player& player);
    /** @brief 手を離す、飛び出す時は揺れの勢いを乗せる */
    void Release(Player& player, const StageEditor::SwingState* leapFrom);

    std::string heldName_; ///< つかまっているブランコの配置物の名前、空ならつかまっていない
    float regrabTimer_ = 0.0f; ///< 離した直後に同じ取っ手へすぐつかみ直さないための残り秒数
    float flingVelocityX_ = 0.0f; ///< 離した後の毎秒の横の勢い
};

} // namespace engine::game
