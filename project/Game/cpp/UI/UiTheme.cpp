/**
 * @file UiTheme.cpp
 * @brief UI全体の共通の見た目（ui_theme.json）の読み込みと、それを使う描き方を実装するファイル
 */
#include "UiTheme.h"
#include "FontRenderer.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "Sprite.h"
#include <algorithm>

namespace engine::game {
namespace {
constexpr const char* kConfigPath = "Resources/Config/ui_theme.json";
constexpr float kHalf = 0.5f; ///< 中央にそろえる時に幅へ掛ける割合
constexpr float kTwice = 2.0f; ///< 両側の余白や縁を足す時の倍数

/** @brief ui_theme.json のキーと UiTheme のメンバの対応 */
constexpr JsonField<UiTheme> kThemeFields[] = {
    { "color", "text", &UiTheme::text },
    { "color", "textDim", &UiTheme::textDim },
    { "color", "accent", &UiTheme::accent },
    { "color", "info", &UiTheme::info },
    { "color", "good", &UiTheme::good },
    { "color", "warning", &UiTheme::warning },
    { "color", "danger", &UiTheme::danger },
    { "color", "shadow", &UiTheme::shadow },
    { "panel", "color", &UiTheme::panel },
    { "panel", "edgeColor", &UiTheme::panelEdge },
    { "panel", "selectedColor", &UiTheme::panelSelected },
    { "panel", "disabledColor", &UiTheme::panelDisabled },
    { "panel", "overlayColor", &UiTheme::overlay },
    { "panel", "padding", &UiTheme::padding },
    { "panel", "edgeWidth", &UiTheme::edgeWidth },
    { "gauge", "backColor", &UiTheme::gaugeBack },
    { "gauge", "frameWidth", &UiTheme::gaugeFrameWidth },
    { "gauge", "lowHpRatio", &UiTheme::lowHpRatio },
    { "text", "small", &UiTheme::scaleSmall },
    { "text", "body", &UiTheme::scaleBody },
    { "text", "heading", &UiTheme::scaleHeading },
    { "text", "title", &UiTheme::scaleTitle },
    { "text", "shadowOffset", &UiTheme::shadowOffset },
};
} // namespace

/** @brief ui_theme.json の値を返す（初めて呼んだ時に読む） */
const UiTheme& Theme() {
    static const UiTheme kTheme = ReadJsonFields(JsonHelper::Load(kConfigPath), kThemeFields);
    return kTheme;
}

namespace uiDraw {

/** @brief 色の不透明度に alpha を掛けた色を返す */
Vector4 Faded(const Vector4& color, float alpha) {
    return { color.x, color.y, color.z, color.w * alpha };
}

/** @brief 2色を t（0〜1）で混ぜた色を返す */
Vector4 Mix(const Vector4& from, const Vector4& to, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return {
        from.x + (to.x - from.x) * t,
        from.y + (to.y - from.y) * t,
        from.z + (to.z - from.z) * t,
        from.w + (to.w - from.w) * t,
    };
}

/** @brief 影を付けた文字を積む */
void ShadowText(FontRenderer& font, const std::wstring& text, float x, float y, float scale, const Vector4& color) {
    const UiTheme& theme = Theme();
    // 影は文字の不透明度に合わせて薄くする（出入りの演出で影だけ残らないように）
    font.DrawStringW(text, x + theme.shadowOffset, y + theme.shadowOffset, scale, Faded(theme.shadow, color.w));
    font.DrawStringW(text, x, y, scale, color);
}

/** @brief 板（地と上の縁の線）を積む */
void Plate(FontRenderer& font, float x, float y, float width, float height, float alpha) {
    const UiTheme& theme = Theme();
    font.DrawPanel(x, y, width, height, Faded(theme.panel, alpha));
    font.DrawPanel(x, y, width, theme.edgeWidth, Faded(theme.panelEdge, alpha));
}

/** @brief 文字の大きさに合わせた板と、影付きの文字を積む */
Vector2 Label(FontRenderer& font, const std::wstring& text, float x, float y, float scale, const Vector4& color,
    Align align, float alpha) {
    const UiTheme& theme = Theme();
    const Vector2 textSize = FontRenderer::MeasureStringW(text, scale);
    // そろえ方に合わせて文字の左端を決める
    float left = x;
    if (align == Align::kCenter) {
        left = x - textSize.x * kHalf;
    } else if (align == Align::kRight) {
        left = x - textSize.x;
    }
    const Vector2 plateSize = { textSize.x + theme.padding * kTwice, textSize.y + theme.padding * kTwice };
    Plate(font, left - theme.padding, y - theme.padding, plateSize.x, plateSize.y, alpha);
    ShadowText(font, text, left, y, scale, Faded(color, alpha));
    return plateSize;
}

/** @brief ゲージの背景と中身の位置・大きさ・色を決める */
void LayoutGauge(graphics::Sprite& back, graphics::Sprite& fill, const Vector2& position, const Vector2& size, float ratio,
    const Vector4& fillColor) {
    const UiTheme& theme = Theme();
    const float frame = theme.gaugeFrameWidth;
    // 背景は縁の分だけ外へ広げ、中身のまわりに暗い縁が見えるようにする
    back.SetPosition({ position.x - frame, position.y - frame });
    back.SetSize({ size.x + frame * kTwice, size.y + frame * kTwice });
    back.SetColor(theme.gaugeBack);
    back.Update();
    fill.SetPosition(position);
    fill.SetSize({ size.x * std::clamp(ratio, 0.0f, 1.0f), size.y });
    fill.SetColor(fillColor);
    fill.Update();
}

/** @brief 体力の割合に合わせた色 */
Vector4 HealthColor(float ratio) {
    const UiTheme& theme = Theme();
    // 少ない目安より上は緑のまま、下は赤へ寄せていく
    if (ratio >= theme.lowHpRatio) {
        return theme.good;
    }
    const float t = theme.lowHpRatio > 0.0f ? 1.0f - ratio / theme.lowHpRatio : 1.0f;
    return Mix(theme.warning, theme.danger, t);
}

} // namespace uiDraw
} // namespace engine::game
