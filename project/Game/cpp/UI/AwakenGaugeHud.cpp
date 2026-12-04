/**
 * @file AwakenGaugeHud.cpp
 * @brief 覚醒ゲージの HUD 表示（AwakenGaugeHud）の実装
 */
#include "AwakenGaugeHud.h"
#include "FontRenderer.h"
#include "Input.h"
#include "PlayerTuning.h"
#include "UILayout.h"
#include "UiTheme.h"
#include <algorithm>
#include <cmath>
namespace engine::game {
namespace {
// ゲージの配置（画面下中央、全シーン共通のHUDレイアウト Resources/Config/UI/hud.json で上書きできる）
constexpr const char* kLayoutName = "hud";
constexpr Vector2 kGaugePosition = { 500.0f, 700.0f };
constexpr Vector2 kGaugeSize = { 280.0f, 14.0f };
// ゲージの色は UiTheme から取る（溜めている途中=案内の色を暗く、覚醒できる=案内の色、満タン=金、覚醒中=案内の色の明滅）
constexpr float kChargingDim = 0.55f; // 溜めている途中は案内の色をこの明るさにする

// 覚醒中と満タンの時の明滅
constexpr float kPulseBase = 0.7f;
constexpr float kPulseAmplitude = 0.3f;
constexpr float kPulseSpeed = 8.0f;

// 覚醒できる量を示す印（ゲージの上下に少しはみ出す縦線）
constexpr float kMarkerWidth = 3.0f;
constexpr float kMarkerOverhang = 4.0f;

// ゲージ上の文字（ゲージ左上からの位置）
constexpr float kLabelGapAboveGauge = 2.0f; // 見出しの行の下敷きの下端とゲージの上端の間（文字の大きさが変わっても重ならないよう、文字の高さから位置を決める）
constexpr float kPromptGap = 18.0f; // 見出しと操作の案内、案内どうしの間隔
constexpr float kLabelBackingPaddingRatio = 0.5f; // 見出しの行の下敷きの余白を板の余白の何倍にするか
constexpr const wchar_t* kTitleText = L"覚醒ゲージ";
constexpr const wchar_t* kAwakenPrompt = L"[{Awaken}] 覚醒";
constexpr const wchar_t* kFinisherPrompt = L"[{Finisher}] フィニッシャー";
constexpr const wchar_t* kAwakenedText = L"覚醒中";
constexpr float kFull = 1.0f;
constexpr float kHalf = 0.5f;
constexpr float kBothSides = 2.0f; // 上下両方にはみ出す分

/** @brief 明滅の強さを色の明るさへ掛ける（不透明度はそのまま） */
Vector4 Pulsed(const Vector4& color, float pulse) {
    return { color.x * pulse, color.y * pulse, color.z * pulse, color.w };
}
}

/** @brief 覚醒ゲージと、覚醒できる量の印のスプライトを用意する */
void AwakenGaugeHud::Initialize(const HudServices& services) {
    background_ = std::make_unique<engine::graphics::Sprite>();
    background_->Initialize(&services.sprites, "Resources/white.png");
    foreground_ = std::make_unique<engine::graphics::Sprite>();
    foreground_->Initialize(&services.sprites, "Resources/white.png");
    marker_ = std::make_unique<engine::graphics::Sprite>();
    marker_->Initialize(&services.sprites, "Resources/white.png");
    marker_->SetColor(Theme().text);
}
/** @brief 覚醒ゲージの量と表示、R/F の使える・使えないを更新する */
void AwakenGaugeHud::Update(const HudFrame& frame) {
    gauge_ = std::clamp(frame.awakenGauge, 0.0f, kFull);
    awakened_ = frame.awakened;
    threshold_ = std::clamp(PlayerTuning::Get().awakenActivationThreshold, 0.0f, kFull);
    // 覚醒とフィニッシャーは同時には使えず、どちらも覚醒中は押せない（Player 側の発動条件と同じ）
    awakenReady_ = !awakened_ && gauge_ >= threshold_;
    finisherReady_ = !awakened_ && gauge_ >= kFull;
    const bool pulsing = awakened_ || finisherReady_;
    pulse_ = pulsing ? (kPulseBase + kPulseAmplitude * std::sin(frame.pulseTime * kPulseSpeed)) : kFull;
    if (frame.input != nullptr) {
        awakenPrompt_ = frame.input->ExpandPrompts(kAwakenPrompt);
        finisherPrompt_ = frame.input->ExpandPrompts(kFinisherPrompt);
    }

    UILayout& layout = UILayout::Get(kLayoutName);
    position_ = layout.Pos("awaken_gauge.pos", kGaugePosition);
    const Vector2 size = layout.Vec2("awaken_gauge.size", kGaugeSize);

    // 溜まり具合で色を変える（覚醒中 → 満タン → 覚醒できる → 溜めている途中）
    const UiTheme& theme = Theme();
    const Vector4 readyColor = layout.Color("awaken_gauge.ready_color", theme.info);
    Vector4 fillColor = layout.Color("awaken_gauge.charging_color", Pulsed(theme.info, kChargingDim));
    if (awakened_) {
        fillColor = Pulsed(readyColor, pulse_);
    } else if (finisherReady_) {
        fillColor = Pulsed(layout.Color("awaken_gauge.full_color", theme.accent), pulse_);
    } else if (awakenReady_) {
        fillColor = readyColor;
    }
    // 縁と空の部分は体力バーと同じ体裁、横幅は上の見出しの行の下敷きにそろえる（下敷きの方が狭い時はレイアウトの幅のまま）
    const float pad = theme.padding * kLabelBackingPaddingRatio;
    const Vector2 gaugePosition = { position_.x - pad, position_.y };
    const Vector2 gaugeSize = { (std::max)(size.x, LabelBackingWidth()), size.y };
    uiDraw::LayoutGauge(*background_, *foreground_, gaugePosition, gaugeSize, gauge_, fillColor);

    marker_->SetPosition({ gaugePosition.x + gaugeSize.x * threshold_ - kMarkerWidth * kHalf, position_.y - kMarkerOverhang });
    marker_->SetSize({ kMarkerWidth, size.y + kMarkerOverhang * kBothSides });
    marker_->SetColor(layout.Color("awaken_gauge.marker_color", theme.text));
    marker_->Update();
}
/** @brief 見出しの行の文字の幅に左右の余白を足す、覚醒中に行が短くなっても下敷きとゲージの幅が変わらないよう長い方を使う */
float AwakenGaugeHud::LabelBackingWidth() const {
    const UiTheme& theme = Theme();
    const float scale = theme.scaleBody;
    const float titleWidth = FontRenderer::MeasureStringW(kTitleText, scale).x;
    const float awakenedLine = titleWidth + kPromptGap + FontRenderer::MeasureStringW(kAwakenedText, scale).x;
    const float promptLine = titleWidth + kPromptGap + FontRenderer::MeasureStringW(awakenPrompt_, scale).x + kPromptGap
        + FontRenderer::MeasureStringW(finisherPrompt_, scale).x;
    return (std::max)(awakenedLine, promptLine) + theme.padding * kLabelBackingPaddingRatio * kBothSides;
}

/** @brief 見出しと、覚醒中の表示または R/F の案内（使える時だけ明るく）を描画予約する */
void AwakenGaugeHud::QueueText(FontRenderer& font) const {
    // 見出しは控えめ、使える操作はふつうの文字（フィニッシャーは金）、使えない操作は控えめな色にする
    // 使えない操作も薄くはしない（板が半透明なので、薄くすると明るい空の上で読めなくなる）
    const UiTheme& theme = Theme();
    const float scale = theme.scaleBody;
    const auto drawShadowed = [&](const std::wstring& text, float x, float y, const Vector4& color) {
        uiDraw::ShadowText(font, text, x, y, scale, color);
    };
    const Vector2 titleSize = FontRenderer::MeasureStringW(kTitleText, scale);
    const float pad = theme.padding * kLabelBackingPaddingRatio;
    const float labelY = position_.y - titleSize.y - pad - kLabelGapAboveGauge;
    // 見出しの行は板に乗っていないので、行全体の後ろに1枚の下敷きを敷いて明るい床の上でも読めるようにする
    font.DrawPanel(position_.x - pad, labelY - pad, LabelBackingWidth(), titleSize.y + pad * kBothSides, theme.panel);
    drawShadowed(kTitleText, position_.x, labelY, theme.textDim);
    float x = position_.x + titleSize.x + kPromptGap;
    if (awakened_) {
        drawShadowed(kAwakenedText, x, labelY, Pulsed(theme.info, pulse_));
        return;
    }
    drawShadowed(awakenPrompt_, x, labelY, awakenReady_ ? theme.text : theme.textDim);
    x += FontRenderer::MeasureStringW(awakenPrompt_, scale).x + kPromptGap;
    const Vector4 finisherColor = finisherReady_ ? Pulsed(theme.accent, pulse_) : theme.textDim;
    drawShadowed(finisherPrompt_, x, labelY, finisherColor);
}
/** @brief 覚醒ゲージと覚醒できる量の印を描画する */
void AwakenGaugeHud::Draw() {
    background_->Draw();
    if (gauge_ > 0.0f) {
        foreground_->Draw();
    }
    // 覚醒中は量の目安がいらないので印を出さない
    if (!awakened_) {
        marker_->Draw();
    }
}
}
