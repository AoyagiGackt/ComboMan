/**
 * @file MapSceneUI.cpp
 * @brief MapScene のうち、画面の文字（入口の番号と案内・操作説明・選んだマスの説明）を描く部分
 * @note 分割ファイル、クラスは MapScene のまま、画面表示の定義だけをここに置く
 *       色・板・影は UiTheme にそろえる（入口の名前=ふつうの文字、選んでいる入口=金、決定の案内=水色）
 */
#include "MapScene.h"
#include "MapNodeInfo.h"
#include "GameConstants.h"
#include "GameRules.h"
#include "UILayout.h"
#include "UiTheme.h"
#include <algorithm>
#include <string>
using namespace engine::graphics;

namespace engine::game {
using namespace mapNodeInfo;
namespace {
// 既定の配置（F2のエディタで動かした値は Resources/Config/UI/map.json に保存される）
constexpr float kLabelY = 185.0f; // 入口の名前の上端
constexpr float kLabelScale = 1.55f;
constexpr float kEnterHintY = 228.0f; // 決定の案内の上端（名前の下）
constexpr Vector2 kInfoPanelPosition = { 875.0f, 350.0f };
constexpr Vector2 kInfoPanelSize = { 365.0f, 118.0f };
constexpr Vector2 kInfoTitleOffset = { 25.0f, 20.0f }; // 説明パネル左上からの位置
constexpr Vector2 kInfoDescOffset = { 25.0f, 60.0f };
constexpr float kInfoDescLineHeight = 25.0f;
constexpr float kInfoDescScale = 1.15f;
constexpr size_t kInfoDescMinWrapIndex = 10; // これより手前の全角スペースでは折り返さない
constexpr float kTutorialLabelScale = 1.25f; // チュートリアルの入口の名前の大きさ
constexpr float kInfoPanelRightMargin = 16.0f; // 説明パネルの右端と画面の右端の間
constexpr size_t kSeparatorLength = 1; // 折り返しに使う全角スペースの文字数
constexpr float kHalf = 0.5f; // 文字を入口の中央にそろえる時に幅へ掛ける割合
constexpr float kLabelEdgeFadeWidth = 60.0f; // 入口の名前が画面の端へ近づいた時に薄くし始める端からの距離（ピクセル）
} // namespace

/** @brief 操作説明をほかの案内と同じ板と影付きの文字で出す */
void MapScene::DrawHintPanel(const std::wstring& text, const Vector2& position, float scale, const Vector4& color) {
    uiDraw::Label(fontRenderer_, text, position.x, position.y, scale, color);
}

/** @brief 入口の上に名前を、選んでいれば決定の案内も、入口の中央にそろえて出す */
void MapScene::DrawPortalLabel(const std::wstring& label, float screenX, float scale, bool selected) {
    const UiTheme& theme = Theme();
    UILayout& layout = UILayout::Get(kLayoutName);
    const float labelY = layout.Float("portal_label.y", kLabelY);
    const Vector4 labelColor = layout.Color("portal_label.color", theme.text);
    const Vector4 labelNearColor = layout.Color("portal_label.near_color", theme.accent);
    const float labelWidth = FontRenderer::MeasureStringW(label, scale).x;
    const float labelLeft = screenX - labelWidth * kHalf;
    // 入口と一緒にスクロールする名前は端に近づくほど薄くし、端に掛かる前に消して切れた文字を見せない
    const float edgeDistance = (std::min)(labelLeft, gameConstants::kScreenWidth - (labelLeft + labelWidth));
    if (edgeDistance <= 0.0f) {
        return;
    }
    Vector4 color = selected ? labelNearColor : labelColor;
    color.w *= (std::min)(1.0f, edgeDistance / kLabelEdgeFadeWidth);
    uiDraw::ShadowText(fontRenderer_, label, labelLeft, labelY, scale, color);
    if (!selected) {
        return;
    }
    // 決定の案内は板に載せ、押すボタンの名前を最後に使った機器の表記で出す
    const std::wstring enterHint = input_->IsUsingGamepad() ? L"[A] 入る" : L"[Enter] 入る";
    uiDraw::Label(fontRenderer_, enterHint, screenX, layout.Float("enter_hint.y", kEnterHintY),
        layout.Float("enter_hint.scale", theme.scaleBody), layout.Color("enter_hint.color", theme.info), uiDraw::Align::kCenter);
}

/** @brief Draw()の下請け 各ステージ入口ポータルの上に番号ラベルと決定の案内を描画する */
void MapScene::DrawStagePortalLabels(int floor) {
    UILayout& layout = UILayout::Get(kLayoutName);
    const float labelScale = layout.Float("portal_label.scale", kLabelScale);
    const int count = static_cast<int>(floors_.size());
    const float* portalXs = stageWorldX_.data();
    const Vector3& cameraPos = camera_->GetTranslate();
    for (int i = 0; i < count; ++i) {
        const bool isNear = i == selectedCol_;
        // 入口のワールド座標を画面のX座標へ直し、その中央に名前を出す
        const float screenX = (portalXs[i] - cameraPos.x)
                / gameConstants::kCameraHalfW * gameConstants::kScreenCenterX
            + gameConstants::kScreenCenterX;
        DrawPortalLabel(L"ステージ " + std::to_wstring(i + 1), screenX, labelScale, isNear);
        // 選択中の入口だけ説明パネルを出す
        if (isNear) {
            DrawSelectedNodeInfo(floor, floors_[i][0]);
        }
    }
}

/** @brief 選択中ノードの説明パネル（右側）を描画する */
void MapScene::DrawSelectedNodeInfo(int curFloor, RunData::NodeType hoveredNode) {
    if (curFloor >= static_cast<int>(floors_.size())) {
        return;
    }
    // 戦闘に入るマスはステージの入口として、それ以外はマスの名前で見出しを出す
    const NodeInfo& info = GetNodeInfo(hoveredNode);
    DrawInfoPanel(info.entersCombat ? L"ステージ入口" : info.label, info.desc);
}

/** @brief 右側の説明パネルに見出しと説明を出す（説明は全角スペースで2行に折り返す） */
void MapScene::DrawInfoPanel(const std::wstring& title, const std::wstring& desc) {
    // 見出しは金、本文はふつうの文字、板はほかの案内と同じ形にする
    const UiTheme& theme = Theme();
    UILayout& layout = UILayout::Get(kLayoutName);
    const Vector2 infoTitleOffset = layout.Vec2("info_title.offset", kInfoTitleOffset);
    const float infoTitleScale = layout.Float("info_title.scale", theme.scaleHeading);
    const Vector4 infoTitleColor = layout.Color("info_title.color", theme.accent);
    const Vector2 infoDescOffset = layout.Vec2("info_desc.offset", kInfoDescOffset);
    const float infoDescLineHeight = layout.Float("info_desc.line_height", kInfoDescLineHeight);
    const float infoDescScale = layout.Float("info_desc.scale", kInfoDescScale);
    const Vector4 infoDescColor = layout.Color("info_desc.color", theme.text);
    // 折り返した本文と見出しを測り、枠の左右に余白を確保する
    const size_t breakIndex = desc.find(L'　'); // 全角スペースで折り返しポイントを探す
    const bool wraps = breakIndex != std::wstring::npos && breakIndex > kInfoDescMinWrapIndex;
    const std::wstring firstLine = wraps ? desc.substr(0, breakIndex) : desc;
    const std::wstring secondLine = wraps ? desc.substr(breakIndex + kSeparatorLength) : L"";
    const float descWidth = (std::max)(FontRenderer::MeasureStringW(firstLine, infoDescScale).x,
        FontRenderer::MeasureStringW(secondLine, infoDescScale).x);
    Vector2 panelSize = layout.Vec2("info_panel.size", kInfoPanelSize);
    panelSize.x = (std::max)(panelSize.x, (std::max)(
        infoTitleOffset.x + FontRenderer::MeasureStringW(title, infoTitleScale).x + infoTitleOffset.x,
        infoDescOffset.x + descWidth + infoDescOffset.x));
    // 枠全体を画面右端の余白より内側に配置する
    Vector2 panelPosition = layout.Pos("info_panel.pos", kInfoPanelPosition);
    panelPosition.x = (std::min)(panelPosition.x, gameConstants::kScreenWidth - kInfoPanelRightMargin - panelSize.x);
    uiDraw::Plate(fontRenderer_, panelPosition.x, panelPosition.y, panelSize.x, panelSize.y);
    uiDraw::ShadowText(fontRenderer_, title, panelPosition.x + infoTitleOffset.x, panelPosition.y + infoTitleOffset.y, infoTitleScale,
        infoTitleColor);
    const float descX = panelPosition.x + infoDescOffset.x;
    const float descY = panelPosition.y + infoDescOffset.y;
    uiDraw::ShadowText(fontRenderer_, firstLine, descX, descY, infoDescScale, infoDescColor);
    if (!secondLine.empty()) {
        uiDraw::ShadowText(fontRenderer_, secondLine, descX, descY + infoDescLineHeight, infoDescScale, infoDescColor);
    }
}

/** @brief チュートリアルの入口の上に名前と決定の案内、選んでいる時は説明を出す */
void MapScene::DrawTutorialPortalLabel() {
    if (!HasTutorialPortal()) {
        return;
    }
    UILayout& layout = UILayout::Get(kLayoutName);
    const float screenX = (GameRules::GetInstance()->Get().tutorialPortalX - camera_->GetTranslate().x)
            / gameConstants::kCameraHalfW * gameConstants::kScreenCenterX
        + gameConstants::kScreenCenterX;
    DrawPortalLabel(L"チュートリアル", screenX, layout.Float("tutorial_label.scale", kTutorialLabelScale), tutorialSelected_);
    // 選んでいる時は、やらなくても先へ進めることを説明に書く
    if (tutorialSelected_) {
        DrawInfoPanel(L"チュートリアル", L"操作と武器の合体を練習するステージ　やらなくてもステージ1へ進める");
    }
}

} // namespace engine::game
