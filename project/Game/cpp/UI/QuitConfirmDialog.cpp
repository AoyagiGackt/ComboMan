/**
 * @file QuitConfirmDialog.cpp
 * @brief ゲームの進行を止めて終了するかを選ぶ画面
 */
#include "QuitConfirmDialog.h"
#include "GameConstants.h"
#include "Input.h"
#include "PipelineHelper.h"
#include "UiTheme.h"
#include <utility>

namespace engine::game {
/** @brief 開閉時に描画資源を作り直さずに済むようにまとめて準備する */
void QuitConfirmDialog::Initialize(DirectXCommon* graphics) {
    sprites_.Initialize(graphics);
    font_.Initialize(&sprites_);
    constexpr const char* kWhiteTexture = "Resources/white.png";
    overlay_.Initialize(&sprites_, kWhiteTexture);
    overlay_.SetSize({ gameConstants::kScreenWidth, gameConstants::kScreenHeight });
    overlay_.SetPosition({ 0.0f, 0.0f });
    highlight_.Initialize(&sprites_, kWhiteTexture);
    PrepareBackground();
}

/** @brief 終了を誤って選ばないように最初はいいえに合わせる */
void QuitConfirmDialog::Open() {
    yesSelected_ = false;
    open_ = true;
}

/** @brief 左右で選択を移して取り消しを決定より優先する */
bool QuitConfirmDialog::Update(const Input& input) {
    if (input.TriggerMenuCancel()) {
        open_ = false;
        return false;
    }
    if (input.TriggerMenuLeft()) {
        yesSelected_ = true;
    } else if (input.TriggerMenuRight()) {
        yesSelected_ = false;
    }
    if (input.TriggerMenuConfirm()) {
        open_ = false;
        return yesSelected_;
    }
    return false;
}

/** @brief リサイズ時だけ画面と同じ寸法の控えを用意し直す */
bool QuitConfirmDialog::PrepareBackground() {
    auto* graphics = sprites_.GetDxCommon();
    auto desc = graphics->GetCurrentBackBufferResource()->GetDesc();
    if (!background_ || background_->GetDesc().Width != desc.Width || background_->GetDesc().Height != desc.Height) {
        // 描画先のリサイズでは基盤が先に以前のフレームの完了を待つ
        desc.Flags = D3D12_RESOURCE_FLAG_NONE;
        background_ = graphics::pipelineHelper::CreateDefaultResource(graphics->GetDevice(), desc, D3D12_RESOURCE_STATE_COPY_SOURCE);
        captured_ = false;
    }
    return captured_;
}

/** @brief 初回の背景だけを控えて以後は同じ絵の上に確認の文字を描く */
void QuitConfirmDialog::Draw(const Input& input) {
    auto* graphics = sprites_.GetDxCommon();
    auto* cmd = graphics->GetCommandList();
    auto* target = graphics->GetCurrentBackBufferResource();
    // シーンの描画中にも文字や演出が積まれるため停止中の再描画には控えを使う
    auto targetBarrier = DirectXCommon::MakeTransitionBarrier(target, D3D12_RESOURCE_STATE_RENDER_TARGET,
        captured_ ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE);
    cmd->ResourceBarrier(1, &targetBarrier);
    if (captured_) {
        cmd->CopyResource(target, background_.Get());
    } else {
        auto saveBarrier = DirectXCommon::MakeTransitionBarrier(background_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->ResourceBarrier(1, &saveBarrier);
        cmd->CopyResource(background_.Get(), target);
        std::swap(saveBarrier.Transition.StateBefore, saveBarrier.Transition.StateAfter);
        cmd->ResourceBarrier(1, &saveBarrier);
        captured_ = true;
    }
    std::swap(targetBarrier.Transition.StateBefore, targetBarrier.Transition.StateAfter);
    cmd->ResourceBarrier(1, &targetBarrier);
    if (!open_) {
        return;
    }

    // 停止中もこの画面専用の文字列は毎回空にしてから積む
    font_.Reset();
    graphics->SetBackBufferRenderTarget();
    sprites_.CommonDrawSettings();
    const auto& theme = Theme();
    overlay_.SetColor(theme.overlay);
    overlay_.Update();
    overlay_.Draw();

    // 長い方の選択肢を基準に左右を等幅にして文字の中心をそろえる
    const std::wstring yes = L"はい";
    const std::wstring no = L"いいえ";
    const Vector2 labelSize = FontRenderer::MeasureStringW(no, theme.scaleHeading);
    const float width = labelSize.x + theme.padding + theme.padding;
    const float height = labelSize.y + theme.padding + theme.padding;
    const float offset = (width + theme.padding) * 0.5f;
    const float center = gameConstants::kScreenCenterX;
    const float top = gameConstants::kScreenCenterY - height * 0.5f;
    const float selectedX = center + (yesSelected_ ? -offset : offset);
    highlight_.SetSize({ width, height });
    highlight_.SetPosition({ selectedX - width * 0.5f, top });
    highlight_.SetColor(theme.panelSelected);
    highlight_.Update();
    highlight_.Draw();

    // 文字幅の半分を引いて各欄の中央にそろえる
    const auto centered = [this](const std::wstring& text, float x, float y, float scale, const Vector4& color) {
        uiDraw::ShadowText(font_, text, x - FontRenderer::MeasureStringW(text, scale).x * 0.5f, y, scale, color);
    };
    // 見出しと案内の位置もテーマの文字高と余白から求める
    const std::wstring title = L"ゲームを終了しますか？";
    centered(title, center, top - theme.padding - FontRenderer::MeasureStringW(title, theme.scaleTitle).y, theme.scaleTitle, theme.accent);
    centered(yes, center - offset, top + theme.padding, theme.scaleHeading, yesSelected_ ? theme.accent : theme.text);
    centered(no, center + offset, top + theme.padding, theme.scaleHeading, yesSelected_ ? theme.text : theme.accent);
    centered(input.ExpandPrompts(L"[←→] 選ぶ  [{Confirm}] 決定  [{Back}] もどる  [Esc] もう一度で終了"),
        center, top + height + theme.padding, theme.scaleSmall, theme.info);
    font_.Draw();
}
} // namespace engine::game
