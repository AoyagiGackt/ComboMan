/**
 * @file ClearFinishTuning.h
 * @brief クリアの決め演出の調整値と、決めの一太刀の並び（Resources/Config/clear_finish.json）
 */
#pragma once
#include "Vector2.h"
#include "Vector4.h"
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace engine::game::clearFinishTuning {

inline constexpr Vector2 kScreenCenterUV = { 0.5f, 0.5f }; ///< 画面の中心（画面に対する0〜1の位置）

/** @brief 決めの一太刀1本ぶんの設定 */
struct FinishSlash {
    float angleDegrees = -18.0f; ///< 斬線の傾き（画面の中心を通る）
    float delay = 0.0f; ///< 静止が明けてから振り始めるまでの秒数
};

/** @brief クリアの決め演出の調整値（clear_finish.json、初期値はJSONに項目が無い時の既定値） */
struct FinishTuning {
    std::string style = "blade"; ///< 決めの見せ方、bladeなら斬線で斬り刻み、impactなら衝撃を次々に入れる
    // 決めの間の暗幕
    Vector4 dimColor = { 0.02f, 0.03f, 0.1f, 0.55f };
    float dimSeconds = 0.15f; ///< 暗幕が濃くなり切るまでの長さ
    // 細かい斬線（決めの一太刀の前に画面を斬り刻む）
    int cutCount = 16; ///< 本数（最大、スプライトはこの数だけ作る）
    int cutCountJitter = 4; ///< 本数を毎回この数までの範囲で減らす
    float cutInterval = 0.045f; ///< 次の斬線までの間隔
    float cutIntervalJitter = 0.02f; ///< 間隔のばらつき（±）
    float cutSpreadU = 0.32f; ///< 斬線が通る点の横の散らばり（画面の中心から±、画面の幅に対する割合）
    float cutSpreadV = 0.3f; ///< 縦の散らばり
    std::string cutLayout = "scatter"; ///< 斬線の並べ方、scatter、radial、parallel、ring、crossのどれか
    float cutAngleDegrees = 0.0f; ///< parallelとcrossで斬線の基準にする傾き
    float cutAngleJitter = 8.0f; ///< parallelとcrossとradialで傾きをずらす幅（±度）
    float cutRingRadius = 0.22f; ///< ringで斬線が接する輪の半径（画面の高さに対する割合）
    float cutSeconds = 0.05f; ///< 斬線が画面の端から端まで走る長さ
    float cutThickness = 4.0f; ///< 走った瞬間の芯の太さ
    float cutRemainThickness = 1.5f; ///< 走り終えた後に残る傷の太さ
    std::string cutFlash; ///< 斬線が走った瞬間の画面フラッシュ（空なら出さない）
    std::string cutImpact = "clear_cut"; ///< 斬線が走った瞬間のカメラ揺れ
    std::string cutSound; ///< 斬線が走った瞬間に鳴らす音（空なら鳴らさない）
    // 決めの一太刀
    float bladeSilenceSeconds = 0.45f; ///< 細かい斬線を入れ終えてから決めの一太刀までの静止
    float slashSeconds = 0.12f; ///< 斬線が画面の端から端まで走る長さ
    float slashThickness = 10.0f; ///< 振った瞬間の芯の太さ
    float slashRemainThickness = 3.0f; ///< 振り終えた後に残る傷の太さ
    float slashThinSeconds = 0.2f; ///< 走り終えてから傷の太さに細るまでの長さ（細かい斬線も同じ）
    float slashGlowScale = 4.0f; ///< 光の帯の太さ（芯の何倍か）
    Vector4 slashCoreColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    Vector4 slashGlowColor = { 0.7f, 0.9f, 1.0f, 0.35f };
    float slashHoldSeconds = 0.35f; ///< 決めの一太刀を振り終えてから割れ始めるまでの長さ
    float slashAngleJitter = 30.0f; ///< 決めの一太刀の傾きのばらつき（±度）
    float slashOffsetJitter = 0.1f; ///< 決めの一太刀が通る点を画面の中心からずらす量（±、画面に対する割合）
    std::string slashFlash = "clear_slash"; ///< 振った瞬間の画面フラッシュ、hit_effects.jsonのflashesの項目の名前
    std::string slashImpact = "clear_slash"; ///< 振った瞬間のカメラ揺れ、impactsの項目の名前
    std::string slashSound; ///< 振った瞬間に鳴らす音（空なら鳴らさない）
    // 割れる
    // 爆弾: 画面のあちこちで小さな爆発が続き、静止の後に画面の真ん中で大爆発
    int blastCount = 7; ///< 小さな爆発の数（最大、スプライトはこの数だけ作る）
    int blastCountJitter = 2; ///< 数を毎回この数までの範囲で減らす
    float blastInterval = 0.11f; ///< 次の爆発までの間隔
    float blastIntervalJitter = 0.05f; ///< 間隔のばらつき（±）
    float blastMargin = 0.15f; ///< 爆発を画面の端からどれだけ離すか（画面に対する割合）
    std::string blastLayout = "scatter"; ///< 衝撃の並べ方、scatter、bounce、rowのどれか
    float blastRowV = 0.72f; ///< rowで衝撃を並べる高さ（画面の高さに対する割合）
    bool blastFlame = true; ///< trueならひびを炎の色にして破片を外へ吹き飛ばす
    float blastSize = 260.0f; ///< 小さな爆発が広がり切った時の大きさ（画面の座標）
    float blastSeconds = 0.4f; ///< 爆発が広がって消えるまでの長さ
    float blastCoreScale = 0.45f; ///< 白く熱い芯の大きさ（火の玉の何倍か）
    Vector4 blastColor = { 1.0f, 0.55f, 0.15f, 0.9f }; ///< 火の玉の色
    Vector4 blastCoreColor = { 1.0f, 0.95f, 0.8f, 1.0f }; ///< 芯の色
    std::string blastFlash; ///< 小さな爆発の瞬間の画面フラッシュ（空なら出さない）
    std::string blastImpact = "clear_spray"; ///< 小さな爆発の瞬間のカメラ揺れ
    std::string blastSound; ///< 小さな爆発の瞬間に鳴らす音（空なら鳴らさない）
    float bombSilenceSeconds = 0.4f; ///< 小さな爆発を出し終えてから大爆発までの静止
    float finaleBlastSize = 1100.0f; ///< 大爆発が広がり切った時の大きさ
    float finaleBlastSeconds = 0.6f; ///< 大爆発が広がって消えるまでの長さ
    float bombHoldSeconds = 0.3f; ///< 大爆発から割れ始めるまでの長さ
    std::string finaleFlash = "explosion"; ///< 大爆発の瞬間の画面フラッシュ
    std::string finaleImpact = "explosion"; ///< 大爆発の瞬間のカメラ揺れ
    std::string finaleSound; ///< 大爆発の瞬間に鳴らす音（空なら鳴らさない）
    float shatterSeconds = 3.2f; ///< ひびが広がって破片が散り、集まり直して結果画面になるまでの長さ
    float crackWidth = 0.005f; ///< ひびの線の太さ（画面の幅に対する割合）
    float shardSpeed = 0.9f; ///< 破片が落ちる速さ
    float soundVolume = 1.0f;
};

/** @brief 1つの倒し方ぶんの調整値と決めの一太刀の並び */
struct FinishProfile {
    FinishTuning tuning;
    std::vector<FinishSlash> slashes = { FinishSlash {} };
};

/** @brief 既定の決め方と、倒し方ごとに既定から差し替えた決め方をまとめた読み込み結果 */
struct FinishConfig {
    FinishProfile base; ///< JSONのルートに書いた既定の決め方
    std::vector<std::pair<std::string, FinishProfile>> profiles; ///< weaponsに書いた倒し方の名前と決め方、書いた順
};

/** @brief 読み込み済みの設定を取得する（初回に読む、変更は次回起動時に反映） */
const FinishConfig& Config();

/** @brief 倒し方の名前に合う決め方を返す、weaponsに無い名前なら既定の決め方 */
const FinishProfile& ProfileFor(const std::string& name);

/** @brief どの決め方でも足りるように、細かい斬線と決めの一太刀を合わせた本数の最大 */
size_t MaxSlashSprites();

/** @brief どの決め方でも足りるように、小さな衝撃と最後の一撃を合わせた数の最大 */
size_t MaxBlastSprites();

} // namespace engine::game::clearFinishTuning
