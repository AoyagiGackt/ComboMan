/**
 * @file GamepadRumble.h
 * @brief 1台目のパッドへの振動要求を合成し実時間に応じて両モーターの出力を減衰させる
 */
#pragma once
#include <cstdint>
namespace engine {
/** @brief 1台目のパッドへの振動要求を合成し実時間に応じて両モーターの出力を減衰させる */
class GamepadRumble {
public:
    /** @brief すべての振動要求が同じモーター出力を更新するための共有インスタンスを返す */
    static GamepadRumble* GetInstance();
    /** @brief 前回この関数を呼んでからの経過秒数を返す、初回は 0 */
    static float RealDeltaSeconds();
    /** @brief 両モーターの強さを 0〜1 に収め継続中の振動と重なる場合はモーターごとに強い方を採用する */
    void Request(float low, float high, float seconds);
    /** @brief 経過秒数を残り時間から引き残り時間の割合に応じて出力を下げる */
    void Update(float realDeltaSeconds);
    /** @brief 残り時間を破棄し両モーターの出力を 0 にする */
    void Stop();
    /** @brief 無効に切り替えると進行中の振動も停止する */
    void SetEnabled(bool enabled);
    /** @brief 新しい振動要求を受け付ける状態かを返す */
    bool IsEnabled() const;
private:
    /** @brief 振動管理を初期化する */
    GamepadRumble() = default;
    /** @brief 両モーターの出力を16ビットに換算し前回と同じ値なら再送を省く */
    void Send(float low, float high);
    float low_ = 0.0f; ///< 低い揺れのモーターの強さ（揺れ始めの値、0〜1）
    float high_ = 0.0f; ///< 高い揺れのモーターの強さ（揺れ始めの値、0〜1）
    float remainingSeconds_ = 0.0f; ///< 揺れの残りの秒数（実時間）
    float durationSeconds_ = 0.0f; ///< 今の揺れ全体の長さ（残りとの比で弱めていく）
    uint16_t sentLow_ = 0; ///< 最後にパッドへ送った低い揺れの値（同じ値は送り直さない）
    uint16_t sentHigh_ = 0; ///< 最後にパッドへ送った高い揺れの値
    bool enabled_ = true; ///< 振動を使うか（設定の VIBRATION）
};
} // namespace engine
