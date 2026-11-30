/**
 * @file GameOverScene.cpp
 * @brief ゲームオーバー画面の選択（リスタート/タイトル）と遷移処理（GameOverScene）の実装
 */
#include "GameOverScene.h"
#include "GameConstants.h"
#include "RunData.h"
#include "SaveData.h"
#include "SceneFlow.h"
#include "SceneManager.h"
#include "UILayout.h"
#include "UiTheme.h"
#include "WeaponManager.h"
using namespace engine::graphics;

namespace engine::game {
namespace {
// 既定の配置（F2のエディタで動かした値は Resources/Config/UI/gameover.json に保存される）
constexpr const char* kLayoutName = "gameover";
constexpr Vector2 kMenuPosition = { 440.0f, 310.0f };
constexpr Vector2 kMenuItemSize = { 400.0f, 60.0f };
constexpr float kMenuLabelScale = 2.0f;

// 文字は画面の左右中央にそろえ、色は UiTheme（題=危険の色、操作の案内=控えめ、暗幕=幕）
constexpr float kTitleTextY = 170.0f;
constexpr float kTitleTextScale = 4.0f;
constexpr float kHintTextY = 480.0f;
constexpr float kHalf = 0.5f; // 文字を左右の中央にそろえる時に幅へ掛ける割合
constexpr const wchar_t* kTitleText = L"GAME OVER";
constexpr const wchar_t* kHintText = L"W/S: 選択   Space/Enter: 決定";
constexpr const wchar_t* kHintTextGamepad = L"十字キー/スティック: 選択   A: 決定";

constexpr int kRowRestart = 0;
}

// 初期化

/** @brief 半透明の背景と選択肢メニューを生成して初期化する */
void GameOverScene::Initialize(DirectXCommon* dxCommon, Input* input, Audio* audio) {
    spriteCommon_ = InitializeCommonResources(dxCommon, input, audio, dxCommon_, input_, audio_);

    // 半透明の黒背景
    overlay_ = std::make_unique<Sprite>();
    overlay_->Initialize(spriteCommon_.get(), "Resources/white.png");
    overlay_->SetPosition({ 0.0f, 0.0f });
    overlay_->SetSize({ gameConstants::kScreenWidth, gameConstants::kScreenHeight });

    fontRenderer_.Initialize(spriteCommon_.get());

    UIMenuStyle menuStyle;
    menuStyle.labelScale = kMenuLabelScale;
    menuStyle.centerLabels = true;
    menu_.Initialize(spriteCommon_.get(), &fontRenderer_, audio_);
    menu_.BindLayout(kLayoutName, "menu", kMenuPosition, kMenuItemSize, menuStyle);
    menu_.SetItems({ { "リスタート" }, { "タイトルに戻る" } });

    // ローグライトのラン中に力尽きた場合のみ通算記録へ反映し、コンティニューデータを破棄する
    auto* rd = RunData::GetInstance();
    if (rd->IsRunActive()) {
        SaveDataManager::GetInstance()->RecordRunResult(false, rd->GetFloor());
        SaveDataManager::GetInstance()->ClearContinue();
    }
}

// 終了

/** @brief 終了処理（所有する資源は unique_ptr が解放するので何もしない） */
void GameOverScene::Finalize() {
}

// 更新

/** @brief メニューを操作し、決定された項目（リスタート/タイトルへ）へ遷移する */
void GameOverScene::Update() {
    menu_.Update(input_);
    if (!menu_.ConsumeConfirm(input_)) {
        return;
    }
    if (menu_.GetSelectedIndex() == kRowRestart) {
        // リスタートHP0のままGAMEPLAYへ戻ると即ゲームオーバーになるため、新規ランとして開始し直す
        RunData::GetInstance()->StartNewRun();
        WeaponManager::GetInstance()->ResetForNewRun();
        SceneFlow::GetInstance()->Transition("GAMEOVER", "restart", "MAP");
    } else {
        SceneFlow::GetInstance()->Transition("GAMEOVER", "title", "TITLE");
    }
}

// 描画

/** @brief 半透明の背景と選択肢（リスタート/タイトルへ）を描画する */
void GameOverScene::Draw() {
    // エディタ表示中はUpdate()が止まるため、文字コマンドの破棄と配置の反映は毎フレーム必ず通るここで行う
    fontRenderer_.Reset();
    UILayout& layout = UILayout::Get(kLayoutName);
    overlay_->SetColor(layout.Color("background.color", Theme().overlay));
    overlay_->Update();

    spriteCommon_->CommonDrawSettings();
    overlay_->Draw();
    menu_.Draw();

    // 題と操作の案内は、文の長さに関係なく画面の左右中央にそろえる
    const UiTheme& theme = Theme();
    const auto drawCentered = [&](const std::wstring& text, float y, float scale, const Vector4& color) {
        const float width = FontRenderer::MeasureStringW(text, scale).x;
        uiDraw::ShadowText(fontRenderer_, text, gameConstants::kScreenCenterX - width * kHalf, y, scale, color);
    };
    drawCentered(kTitleText, layout.Float("title.y", kTitleTextY), layout.Float("title.scale", kTitleTextScale),
        layout.Color("title.color", theme.danger));
    drawCentered(input_->IsUsingGamepad() ? kHintTextGamepad : kHintText, layout.Float("hint.y", kHintTextY),
        layout.Float("hint.scale", theme.scaleSmall), layout.Color("hint.color", theme.textDim));
    fontRenderer_.Draw();
}

} // namespace engine::game
