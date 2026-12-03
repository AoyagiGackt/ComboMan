/**
 * @file UiTheme.h
 * @brief 画面UI全体で共有する色・文字の大きさ・板の形（Resources/Config/ui_theme.json）と、それを使う描き方
 * @note 色は役割で選ぶ（体力=good、危険=danger、見出しやゲージ=accent、案内=info）
 *       各画面の UILayout の既定値もここから取るので、ここを変えると全画面の見た目がそろって変わる
 */
#pragma once
#include "Vector2.h"
#include "Vector4.h"
#include <string>

namespace engine::graphics {
class Sprite;
}

namespace engine::game {
class FontRenderer;

/** @brief UI全体で共有する見た目の決まり（役割ごとの色・文字の段階・板とゲージの形） */
struct UiTheme {
    // 文字の色（役割ごと）
    Vector4 text = { 0.96f, 0.96f, 0.98f, 1.0f }; ///< ふつうの文字
    Vector4 textDim = { 0.66f, 0.70f, 0.80f, 1.0f }; ///< 補足・押せない項目などの控えめな文字
    Vector4 accent = { 1.0f, 0.80f, 0.30f, 1.0f }; ///< 見出し・強調・ゲージ（金）
    Vector4 info = { 0.45f, 0.85f, 1.0f, 1.0f }; ///< 案内・操作・集める物（水色）
    Vector4 good = { 0.40f, 0.90f, 0.45f, 1.0f }; ///< 体力・成功（緑）
    Vector4 warning = { 1.0f, 0.62f, 0.20f, 1.0f }; ///< 注意・締め（橙）
    Vector4 danger = { 1.0f, 0.30f, 0.26f, 1.0f }; ///< 危険・敵・体力が少ない（赤）
    Vector4 shadow = { 0.01f, 0.01f, 0.04f, 0.85f }; ///< 文字の影

    // 板
    Vector4 panel = { 0.04f, 0.05f, 0.11f, 0.78f }; ///< 文字の後ろに敷く板の地
    Vector4 backing = { 0.0f, 0.0f, 0.02f, 0.94f }; ///< 板の外に置く文字の縁取りの色（明るい景色の上でも読めるよう板より濃い）
    Vector4 panelEdge = { 1.0f, 0.80f, 0.30f, 0.85f }; ///< 板の上の縁の線
    Vector4 panelSelected = { 0.16f, 0.30f, 0.58f, 0.95f }; ///< メニューで選んでいる項目の板
    Vector4 panelDisabled = { 0.10f, 0.10f, 0.14f, 0.55f }; ///< メニューで選べない項目の板
    Vector4 overlay = { 0.01f, 0.01f, 0.04f, 0.72f }; ///< ポーズなどで画面全体を暗くする幕

    // ゲージ
    Vector4 gaugeBack = { 0.02f, 0.02f, 0.06f, 0.88f }; ///< ゲージの空の部分とまわりの縁

    // 文字の大きさの段階（新しく文字を置く時はこの4つから選ぶ）
    float scaleSmall = 1.0f; ///< 補足・頭上の小さな案内
    float scaleBody = 1.2f; ///< ふつうの案内・本文
    float scaleHeading = 1.5f; ///< 見出し・警告
    float scaleTitle = 2.2f; ///< 画面の題・大きな知らせ

    // 形
    float padding = 8.0f; ///< 板の文字のまわりの余白
    float edgeWidth = 2.0f; ///< 板の上の縁の線の太さ
    float shadowOffset = 2.0f; ///< 文字の影をずらす量
    float gaugeFrameWidth = 2.0f; ///< ゲージの縁の太さ
    float lowHpRatio = 0.3f; ///< 体力がこの割合以下で赤くする
};

/** @brief ui_theme.json の値を返す（初めて呼んだ時に読む、無い項目は UiTheme の既定値） */
const UiTheme& Theme();

/** @brief テーマを使った共通の描き方 */
namespace uiDraw {

/** @brief 文字を置き場所のどこにそろえるか */
enum class Align {
    kLeft, ///< x が文字の左端
    kCenter, ///< x が文字の中央
    kRight, ///< x が文字の右端
};

/** @brief 色の不透明度に alpha を掛けた色を返す */
Vector4 Faded(const Vector4& color, float alpha);

/** @brief 2色を t（0〜1）で混ぜた色を返す */
Vector4 Mix(const Vector4& from, const Vector4& to, float t);

/** @brief 影を付けた文字を積む（影の色と量はテーマから） */
void ShadowText(FontRenderer& font, const std::wstring& text, float x, float y, float scale, const Vector4& color);

/**
 * @brief 板（地と上の縁の線）を積む、文字より先に描かれる
 * @param alpha 板全体の不透明度に掛ける値（出入りの演出用）
 */
void Plate(FontRenderer& font, float x, float y, float width, float height, float alpha = 1.0f);

/**
 * @brief 文字の大きさに合わせた板と、影付きの文字を積む
 * @return 板の大きさ（余白を含む）
 */
Vector2 Label(FontRenderer& font, const std::wstring& text, float x, float y, float scale, const Vector4& color,
    Align align = Align::kLeft, float alpha = 1.0f);

/**
 * @brief 板に乗っていない所に置く文字を、文字の形に沿った太い暗い縁取りを付けて積む（四角い下敷きは敷かない）
 * @note 明るい空や床の上でも読めるように、頭上の印・画面端の矢印・ゲージの見出しなどに使う（x, y は文字の左上）
 */
void BackedText(FontRenderer& font, const std::wstring& text, float x, float y, float scale, const Vector4& color);

/**
 * @brief 体力などのゲージの背景と中身の位置・大きさ・色を決める（背景は縁の分だけ大きくして縁に見せる）
 * @param ratio 中身の割合（0〜1）
 */
void LayoutGauge(graphics::Sprite& back, graphics::Sprite& fill, const Vector2& position, const Vector2& size, float ratio,
    const Vector4& fillColor);

/** @brief 体力の割合に合わせた色（多い時は good、少ない時は danger） */
Vector4 HealthColor(float ratio);

} // namespace uiDraw
} // namespace engine::game
