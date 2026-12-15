/**
 * @file AnimationBlendTuning.cpp
 * @brief アニメーションのつなぎの秒数を設定ファイルから読む
 */
#include "AnimationBlendTuning.h"
#include "JsonFieldTable.h"

namespace engine::game {
namespace {
constexpr const char* kPath = "Resources/Config/animation_blend.json";
constexpr JsonRange kBlendRange = { 0.0f, 0.5f }; // これより長いと別の動きが始まっても前の姿勢が残って見える
constexpr JsonField<AnimationBlendTuning> kFields[] = {
    { "blend", "locomotionSeconds", &AnimationBlendTuning::locomotionSeconds, kBlendRange },
    { "blend", "jumpSeconds", &AnimationBlendTuning::jumpSeconds, kBlendRange },
    { "blend", "attackSeconds", &AnimationBlendTuning::attackSeconds, kBlendRange },
    { "blend", "bossMotionSeconds", &AnimationBlendTuning::bossMotionSeconds, kBlendRange },
    { "blend", "kneelSeconds", &AnimationBlendTuning::kneelSeconds, kBlendRange },
};

/** @brief 読み込んだ秒数の置き場（初回に読む） */
AnimationBlendTuning& Stored() {
    static AnimationBlendTuning sTuning = LoadJsonFields(kPath, kFields);
    return sTuning;
}
} // namespace

/** @brief 読み込んだ秒数を返す */
const AnimationBlendTuning& AnimationBlendTuning::Get() {
    return Stored();
}

/** @brief 設定ファイルを読み直す */
void AnimationBlendTuning::Reload() {
    Stored() = LoadJsonFields(kPath, kFields);
}

} // namespace engine::game
