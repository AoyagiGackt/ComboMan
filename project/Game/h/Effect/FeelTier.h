/**
 * @file FeelTier.h
 * @brief 当たった時の手応え（ヒットストップ・画面の揺れ）の段（Resources/Config/feel_tiers.json）
 * @note 技や演出は止めのフレーム数を直接持たず、段の名前を持つ。段の値を変えるとゲーム全体の手応えがそろって変わる
 */
#pragma once
#include <string>

namespace engine::game {

/** @brief 手応えの段（軽い順。feel_tiers.json の段の名前と同じ並び） */
enum class FeelTier {
    kTick, ///< かすり: 固有技の細かい連撃の刻み
    kLight, ///< 小: 短剣の普通の段・拳銃
    kMedium, ///< 中: 剣・鎌・槍の普通の段
    kStrong, ///< 強: 斧の普通の段・空中の締め
    kHeavy, ///< 重: ハンマー・大剣の普通の段・打ち上げ
    kFinisher, ///< 締め: コンボと固有技の締め
    kClimax, ///< 決め: 重い武器の締め・とどめの最後・ボス撃破
    kCount, ///< 段の数（段としては使わない）
};

/** @brief 1段ぶんの手応え */
struct FeelTierDef {
    int hitStop = 0; ///< ヒットストップのフレーム数
    float shake = 0.0f; ///< 画面の揺れの強さ（当たりの演出のレシピととどめで使う。近接の段は止めのフレーム数から揺れを決める）
    float shakeSeconds = 0.0f; ///< 画面の揺れの長さ（秒）
};

/** @brief 手応えの段の読み出し */
namespace feelTier {

/** @brief 段の値（初めて呼んだ時に feel_tiers.json を読む） */
const FeelTierDef& Get(FeelTier tier);

/** @brief 段の止めのフレーム数 */
int HitStopFrames(FeelTier tier);

/**
 * @brief 名前の段の止めのフレーム数
 * @return 空や知らない名前なら 0（止めない）
 */
int HitStopFrames(const std::string& name);

/**
 * @brief 名前から段を探す
 * @return 見つかれば true（tier に入れる）。空や知らない名前なら false で tier は変えない
 */
bool Parse(const std::string& name, FeelTier& tier);

/** @brief 段の名前（feel_tiers.json と JSON の feel に書く名前） */
const char* Name(FeelTier tier);

} // namespace feelTier
} // namespace engine::game
