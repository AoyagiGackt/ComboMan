/**
 * @file TrainingHud.cpp
 * @brief トレーニングの説明・ナビゲーション表示を担当するHUD要素の実装
 */
#include "TrainingHud.h"
#include "GameConstants.h"
#include "FontRenderer.h"
#include "Input.h"
#include "SceneShared.h"
#include "UILayout.h"
#include "UiTheme.h"
#include <algorithm>
namespace engine::game {
namespace {
constexpr const char* kPanelTexture = "Resources/white.png";
// 板と文字の色は UiTheme（板=板の色と上の金の線、見出し=金、案内=ふつうの文字、補足=控えめ）

// 右下のナビゲーション枠（上の縁に、ほかの板と同じ金の線を重ねる）
constexpr Vector2 kNavigationPosition = { 852.0f, 654.0f };
constexpr Vector2 kNavigationSize = { 404.0f, 58.0f };

// 左上の見出し＋操作ヒントの背景パネル（初期位置、毎フレームアンカーに追従させる、右の操作説明の板は DrawControlsHud が敷く）
constexpr Vector2 kWeaponPanelPosition = { 4.0f, 4.0f };
constexpr Vector2 kWeaponPanelSize = { 520.0f, 78.0f }; // 見出し1行と操作ヒント2行が収まる高さ

// 操作説明パネルが画面外へはみ出さないためのアンカー可動範囲
constexpr float kControlsAnchorMin = 8.0f;
constexpr float kControlsAnchorMaxX = gameConstants::kScreenWidth - kControlsAnchorMin; // 板の幅が入らない分は DrawControlsHud が左へ寄せる
constexpr float kControlsAnchorMaxY = 450.0f;

// 見出しの下に出す操作ヒント
constexpr float kHintScale = 1.05f;
constexpr float kHintLineHeight = 23.0f;

// ナビゲーション枠内の文字（枠の左上からの位置）
constexpr Vector2 kStageSelectTextOffset = { 20.0f, 12.0f };
constexpr float kStageSelectTextScale = 1.1f;
constexpr Vector2 kTitleTextOffset = { 20.0f, 35.0f };
constexpr float kTitleTextScale = 0.9f;

// 既定の配置（F2のエディタで動かした値は Resources/Config/UI/training.json に保存される）
constexpr const char* kLayoutName = "training";
constexpr Vector2 kControlsAnchor = { 1050.0f, 12.0f }; // 画面の右上（バトルテストと同じ）
}

/** @brief トレーニング用HUDのスプライトを用意する */
void TrainingHud::Initialize(const HudServices& services) {
    auto create = [&](Vector2 position, Vector2 size, const Vector4& color) {
        auto sprite = std::make_unique<engine::graphics::Sprite>();
        sprite->Initialize(&services.sprites, kPanelTexture);
        sprite->SetPosition(position);
        sprite->SetSize(size);
        sprite->SetColor(color);
        sprite->Update();
        return sprite;
    };
    const UiTheme& theme = Theme();
    navigation_ = create(kNavigationPosition, kNavigationSize, theme.panel);
    accent_ = create(kNavigationPosition, { kNavigationSize.x, theme.edgeWidth }, theme.panelEdge);
    weaponPanel_ = create(kWeaponPanelPosition, kWeaponPanelSize, theme.panel);
}
/** @brief トレーニング用HUDの表示を更新する */
void TrainingHud::Update(const HudFrame&) {
    // 位置はエディタで動かされても止まった画面に反映できるよう、毎フレームUILayoutから読む
    UILayout& layout = UILayout::Get(kLayoutName);
    weaponAnchor_ = layout.Pos("weapon_list.pos", kDefaultHudWeaponAnchor);
    const Vector2 controls = layout.Pos("controls.pos", kControlsAnchor);
    controlsAnchor_ = { std::clamp(controls.x, kControlsAnchorMin, kControlsAnchorMaxX),
        std::clamp(controls.y, kControlsAnchorMin, kControlsAnchorMaxY) };
    navigationPosition_ = layout.Pos("navigation.pos", kNavigationPosition);

    const UiTheme& theme = Theme();
    const float padding = layout.Float("panel.padding", theme.padding);
    const Vector4 panelColor = layout.Color("panel.color", theme.panel);
    weaponPanel_->SetPosition({ weaponAnchor_.x - padding, weaponAnchor_.y - padding });
    weaponPanel_->SetSize(layout.Vec2("weapon_list.panel_size", kWeaponPanelSize));
    weaponPanel_->SetColor(panelColor);
    weaponPanel_->Update();
    const Vector2 navigationSize = layout.Vec2("navigation.size", kNavigationSize);
    navigation_->SetPosition(navigationPosition_);
    navigation_->SetSize(navigationSize);
    navigation_->SetColor(panelColor);
    navigation_->Update();
    // 枠の上の縁にほかの板と同じ金の線を重ねる
    accent_->SetPosition(navigationPosition_);
    accent_->SetSize({ navigationSize.x, theme.edgeWidth });
    accent_->SetColor(layout.Color("navigation.accent_color", theme.panelEdge));
    accent_->Update();
}
/** @brief トレーニング用HUDの文字を描画予約する */
void TrainingHud::QueueText(FontRenderer& font) const {
    UILayout& layout = UILayout::Get(kLayoutName);
    const float hintScale = layout.Float("weapon_list.hint_scale", kHintScale);
    const UiTheme& theme = Theme();
    const Vector4 hintColor = layout.Color("weapon_list.hint_color", theme.text);
    // 左上はステージ名の見出しと操作の案内だけ（武器は左下の武器スロットHUDで分かる）
    const float y = sceneShared::DrawHudHeader(font, L"トレーニングルーム", weaponAnchor_);
    const Input* input = Input::GetCurrent();
    auto prompt = [&](const wchar_t* text) {
        return input ? input->ExpandPrompts(text) : std::wstring(text);
    };
    auto hint = [&](const std::wstring& text, float py) {
        uiDraw::ShadowText(font, text, weaponAnchor_.x, py, hintScale, hintColor);
    };
    hint(prompt(L"{Attack}：コンボ　{Down}+{Attack}：打ち上げ　空中{Attack}：追撃"), y);
    hint(prompt(L"{Dodge}：回避　{Skill}：武器固有技"), y + kHintLineHeight);
    sceneShared::DrawControlsHud(font, controlsAnchor_, L": バトルテストへ移動");

    const Vector2 stageSelect = { navigationPosition_.x + kStageSelectTextOffset.x, navigationPosition_.y + kStageSelectTextOffset.y };
    const float stageSelectScale = layout.Float("navigation.stage_select_scale", kStageSelectTextScale);
    uiDraw::ShadowText(font, input && input->IsUsingGamepad() ? L"[ BACK ] ステージ選択へ" : L"[ TAB ] ステージ選択へ", stageSelect.x,
        stageSelect.y, stageSelectScale, layout.Color("navigation.stage_select_color", theme.accent));
    const Vector2 title = { navigationPosition_.x + kTitleTextOffset.x, navigationPosition_.y + kTitleTextOffset.y };
    uiDraw::ShadowText(font, L"[ Backspace ] タイトルへ", title.x, title.y,
        layout.Float("navigation.title_scale", kTitleTextScale), layout.Color("navigation.title_color", theme.textDim));
}
/** @brief トレーニング用HUDを描画する */
void TrainingHud::Draw() {
    weaponPanel_->Draw();
    navigation_->Draw();
    accent_->Draw();
}
}
