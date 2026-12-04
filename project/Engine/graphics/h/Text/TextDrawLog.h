/**
 * @file TextDrawLog.h
 * @brief 画面に描いた文字の位置と色を覚えておく（自動テストが、文字が見づらくないか調べるのに使う）
 * @note ふだんは記録しない、SetEnabled(true) の間だけ FontRenderer::Draw が書き足す
 */
#pragma once
#include "Vector4.h"
#include <string>
#include <vector>

namespace engine::graphics::textDrawLog {

/** @brief 描いた文字の下敷きの板1枚ぶん */
struct Panel {
    float x = 0.0f; ///< 左上の横の位置（内部解像度の画面の座標）
    float y = 0.0f; ///< 左上の縦の位置（内部解像度の画面の座標）
    float width = 0.0f; ///< 幅
    float height = 0.0f; ///< 高さ
    float alpha = 0.0f; ///< 不透明度（透明に近い板は、文字のはみ出しを調べるのに使わない）
};

/** @brief 描いた板を1枚覚える（記録していない時は何もしない） */
void RecordPanel(const Panel& panel);
/** @brief Clear してから覚えた板の一覧 */
const std::vector<Panel>& Panels();

/** @brief 描いた文字列1つぶん */
struct Entry {
    std::wstring text; ///< 文字列
    float x = 0.0f; ///< 左上の横の位置（内部解像度の画面の座標）
    float y = 0.0f; ///< 左上の縦の位置（内部解像度の画面の座標）
    float width = 0.0f; ///< 描いた幅
    float height = 0.0f; ///< 描いた高さ
    Vector4 color {}; ///< 文字の色
    float outlineOpacity = 0.0f; ///< 暗い縁取りの濃さ（0 なら縁取りなし、濃いほど明るい文字は後ろが明るくても読める）
};

/** @brief 記録するかを決める（自動テストの間だけ true にする） */
void SetEnabled(bool enabled);
/** @brief 記録しているか */
bool IsEnabled();
/** @brief 覚えている文字と板を消す（調べたい画面を描く前に呼ぶ） */
void Clear();
/** @brief 描いた文字列を1つ覚える（記録していない時や、覚えすぎた時は何もしない） */
void Record(Entry entry);
/** @brief Clear してから覚えた文字の一覧 */
const std::vector<Entry>& Entries();

} // namespace engine::graphics::textDrawLog
