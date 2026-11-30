/**
 * @file GuidePanel.cpp
 * @brief 操作説明の板の描き方と、ステージの最初に一度だけ出す操作説明（controls_guide.json）
 */
#include "GuidePanel.h"
#include "GameActions.h"
#include "FontRenderer.h"
#include "GameConstants.h"
#include "Input.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "StringUtility.h"
#include "UILayout.h"
#include "UiTheme.h"
#include <algorithm>

namespace engine::game {
namespace {
// 板の既定の見た目（UILayout の guide.* で上書きできる）
constexpr Vector2 kGuideCenter = { gameConstants::kScreenCenterX, gameConstants::kScreenCenterY };
constexpr float kGuideScale = 1.1f;
constexpr float kGuideTitleScale = 1.6f;
constexpr float kGuidePadding = 28.0f;
constexpr float kGuideGap = 18.0f;
constexpr float kGuidePanelAlpha = 0.92f; // 説明を読ませる間はゲームを止めるので、ほかの板より濃くする（色は UiTheme の板、文字は見出し=金・本文=ふつう・始め方=案内）
constexpr float kMinFadeSeconds = 0.01f; ///< 出入りの長さが0の時に割り算で困らないための下限

constexpr const char* kConfigPath = "Resources/Config/controls_guide.json";
constexpr const char* kStageLayoutName = "gameplay"; ///< ステージの操作説明の配置（F2 で動かせる）

/** @brief ステージの最初の操作説明の調整値（controls_guide.json。初期値はJSONに項目が無い時の既定値） */
struct StageGuideTuning {
    std::string level = "Resources/Levels/level01.json"; ///< 操作説明を出すレベル（空なら出さない）
    std::string extraLevel = "Resources/Levels/tutorial.json"; ///< ほかにも操作説明を出すレベル（どちらかで一度見せたら、もう一方では出さない）
    std::string title = "操作説明";
    std::string lines = "{Move}  移動\n{Jump}  ジャンプ\n{Attack}  攻撃（続けて押すとコンボ）\n{Down}+{Attack}  打ち上げ\n{Shoot}  射撃\n{Dodge}  回避（攻撃に合わせるとジャスト回避）\n{Skill}  武器の固有技\n{Steal}  倒した敵の武器を奪う\n{ThrowWeapon}  装備中の武器を投げて捨てる（2本以上のとき）\n{Awaken}  覚醒    {Finisher}  フィニッシャー\n{Pause}  ポーズ・音量設定";
    std::string confirm = "{Attack} / 決定キー で始める";
    float minSeconds = 0.6f; ///< 開いてから決定を受け付けるまで
    float fadeSeconds = 0.3f; ///< 出入りの長さ
};

constexpr JsonField<StageGuideTuning> kStageGuideFields[] = {
    { "stage", "level", &StageGuideTuning::level },
    { "stage", "extraLevel", &StageGuideTuning::extraLevel },
    { "stage", "title", &StageGuideTuning::title },
    { "stage", "lines", &StageGuideTuning::lines },
    { "stage", "confirm", &StageGuideTuning::confirm },
    { "stage", "minSeconds", &StageGuideTuning::minSeconds },
    { "stage", "fadeSeconds", &StageGuideTuning::fadeSeconds },
};

/** @brief controls_guide.json を読む（無ければ既定値） */
const StageGuideTuning& StageTune() {
    static const StageGuideTuning kTuning = ReadJsonFields(JsonHelper::Load(kConfigPath), kStageGuideFields);
    return kTuning;
}

/** @brief アプリを起動してから、ステージの操作説明をもう見せたか */
bool sStageGuideShown = false;

} // namespace

/** @brief 板と文字を FontRenderer へ積む */
void GuidePanel::Queue(FontRenderer& font, const std::string& layoutName, const Text& text, float alpha) {
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    if (text.title.empty() || alpha <= 0.0f) {
        return;
    }
    UILayout& layout = UILayout::Get(layoutName);
    // 文の大きさから板の大きさを決め、決めた中心に置く
    const float bodyScale = (std::max)(layout.Float("guide.scale", kGuideScale), 0.0f);
    const float titleScale = (std::max)(layout.Float("guideTitle.scale", kGuideTitleScale), 0.0f);
    const float padding = (std::max)(layout.Float("guide.padding", kGuidePadding), 0.0f);
    const float gap = (std::max)(layout.Float("guide.gap", kGuideGap), 0.0f);
    const Vector2 titleSize = FontRenderer::MeasureStringW(text.title, titleScale);
    const Vector2 bodySize = FontRenderer::MeasureStringW(text.body, bodyScale);
    const Vector2 confirmSize = FontRenderer::MeasureStringW(text.confirm, bodyScale);
    const float width = (std::max)({ titleSize.x, bodySize.x, confirmSize.x }) + padding + padding;
    const float height = titleSize.y + bodySize.y + confirmSize.y + gap + gap + padding + padding;
    const Vector2 center = layout.Pos("guide.center", kGuideCenter);
    const Vector2 topLeft = { center.x - width * 0.5f, center.y - height * 0.5f };
    const UiTheme& theme = Theme();
    const Vector4 panel = layout.Color("guide.panel", { theme.panel.x, theme.panel.y, theme.panel.z, kGuidePanelAlpha });
    font.DrawPanel(topLeft.x, topLeft.y, width, height, uiDraw::Faded(panel, alpha));
    font.DrawPanel(topLeft.x, topLeft.y, width, theme.edgeWidth, uiDraw::Faded(theme.panelEdge, alpha));
    // 見出しは中央、本文は左揃え、始め方は中央に置く
    float y = topLeft.y + padding;
    uiDraw::ShadowText(font, text.title, center.x - titleSize.x * 0.5f, y, titleScale,
        uiDraw::Faded(layout.Color("guideTitle.color", theme.accent), alpha));
    y += titleSize.y + gap;
    uiDraw::ShadowText(font, text.body, topLeft.x + padding, y, bodyScale, uiDraw::Faded(layout.Color("guide.color", theme.text), alpha));
    y += bodySize.y + gap;
    uiDraw::ShadowText(font, text.confirm, center.x - confirmSize.x * 0.5f, y, bodyScale,
        uiDraw::Faded(layout.Color("guideConfirm.color", theme.info), alpha));
}

/** @brief このレベルで出すなら出す準備をする */
void StageControlsGuide::Arm(const std::string& levelPath) {
    const StageGuideTuning& tune = StageTune();
    const bool listed = (!tune.level.empty() && levelPath == tune.level) || (!tune.extraLevel.empty() && levelPath == tune.extraLevel);
    armed_ = !sStageGuideShown && listed;
    // ふつうの操作説明に戻す（型の操作説明は ArmCustom の後でだけ使う）
    customTitle_.clear();
    customLines_.clear();
}

/** @brief 決めた見出しと本文で出す準備をする（ふつうの操作説明を出す準備ができていれば、そちらを優先する） */
void StageControlsGuide::ArmCustom(const std::string& title, const std::string& lines) {
    if (armed_ || lines.empty()) {
        return;
    }
    customTitle_ = title;
    customLines_ = lines;
    armed_ = true;
}

/** @brief 1フレーム進める（開いていて閉じ始めていない間と、閉じた攻撃ボタンが離されるまでは true） */
bool StageControlsGuide::Update(const Input& input, bool canOpen) {
    const StageGuideTuning& tune = StageTune();
    const float fadeStep = gameConstants::kFrameDeltaTime / (std::max)(tune.fadeSeconds, kMinFadeSeconds);
    // 開始演出が終わったら開く
    if (armed_ && canOpen) {
        armed_ = false;
        open_ = true;
        closing_ = false;
        timer_ = 0.0f;
        // 型の操作説明を出した時は、ふつうの操作説明をもう見せたことにしない
        if (customLines_.empty()) {
            sStageGuideShown = true;
        }
    }
    // 閉じ始めたら薄くして、消え切ったら終わり（その間はもう操作できる）
    if (!open_ || closing_) {
        if (open_) {
            alpha_ = (std::max)(alpha_ - fadeStep, 0.0f);
            open_ = alpha_ > 0.0f;
        }
        // 閉じたボタンを押し続けている間は止めたままにする（オートコンボは長押しでも攻撃を出すため、消え切った後も離すまで待つ）
        holdingCloseAttack_ = holdingCloseAttack_ && input.PushAction(GameAction::kAttack);
        return holdingCloseAttack_;
    }
    timer_ += gameConstants::kFrameDeltaTime;
    alpha_ = (std::min)(alpha_ + fadeStep, 1.0f);
    // 出してすぐは受け付けない（読まずに閉じないように）
    if (timer_ >= tune.minSeconds && (input.TriggerMenuConfirm() || input.TriggerAction(GameAction::kAttack))) {
        // 閉じる時に押したボタンで攻撃が出ないよう、このフレームまではゲームを止めておく
        closing_ = true;
        holdingCloseAttack_ = true;
    }
    return true;
}

/** @brief 開いていれば板を積む */
void StageControlsGuide::Draw(FontRenderer& font, const Input& input) const {
    if (!open_) {
        return;
    }
    const StageGuideTuning& tune = StageTune();
    // 型の操作説明を出す時は、決めた見出しと本文を使う
    const bool custom = !customLines_.empty();
    const GuidePanel::Text text = {
        input.ExpandPrompts(StringUtility::ConvertString(custom ? customTitle_ : tune.title)),
        input.ExpandPrompts(StringUtility::ConvertString(custom ? customLines_ : tune.lines)),
        input.ExpandPrompts(StringUtility::ConvertString(tune.confirm)),
    };
    GuidePanel::Queue(font, kStageLayoutName, text, alpha_);
}

} // namespace engine::game
