/**
 * @file FinisherPatternTuning.h
 * @brief Fの技（覚醒ゲージを使い切る斬り刻み）で、武器ごとに斬撃線をどう刻むかの調整値（finisher_patterns.json）
 */
#pragma once
#include "Weapon.h"
#include <array>

namespace engine::game {

/** @brief 斬撃線の刻み方 */
enum class FinisherPattern {
    kScatter, ///< 画面中に向きも場所もばらばらに斬る
    kPierce, ///< 敵を貫く横一文字の突き線を、高さを変えて重ねる
    kCleave, ///< 画面を縦に断ち割る太い線を、横へずらして重ねる
    kQuake, ///< 敵を中心に、地割れのように外へ伸びる線
    kFlurry, ///< 敵のまわりだけに短い線を細かく刻む
    kCrescent, ///< 敵を囲む輪の接線で、三日月の弧を描く
    kCross, ///< 2本ずつ十字に交わる斬り跡を散らす
    kBounce, ///< 画面の上下を跳ね返りながら横切る、折れ線のつながった軌跡
};

/** @brief 1武器ぶんの刻み方 */
struct FinisherPatternData {
    FinisherPattern pattern = FinisherPattern::kScatter; ///< 刻み方
    float lengthScale = 1.0f; ///< 線の長さの倍率
    float thicknessScale = 1.0f; ///< 線の太さの倍率
    float tint = 0.0f; ///< 線の色を武器の色へ寄せる割合（0で既定の色、1で武器の色）
    float radius = 3.0f; ///< 敵のまわりに集める形で使う広さ
    float jitterDegrees = 6.0f; ///< 線の向きのぶれ（度）
};

/**
 * @brief その刻み方が狙った敵の位置を中心にするか
 * @return 敵のまわりに刻む型ならtrue（敵が打ち上がって動いたら斬撃線も追わせる）、画面全体を斬る型ならfalse
 */
bool IsEnemyCenteredPattern(FinisherPattern pattern);

/** @brief 武器ごとの刻み方の置き場（初回に読み、Reloadで読み直す） */
class FinisherPatternTuning {
public:
    /** @brief その武器の刻み方を返す */
    static const FinisherPatternData& Get(WeaponType type);
    /** @brief finisher_patterns.jsonを読み直す */
    static void Reload();

private:
    /** @brief 武器の種類の並び順に持つ刻み方 */
    static std::array<FinisherPatternData, kWeaponTypeCount>& Mutable();
};

} // namespace engine::game
