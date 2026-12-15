/**
 * @file PauseMenu.cpp
 * @brief プレイ中のシーンで共通に使う一時停止画面（PauseMenu）の実装
 */
#include "PauseMenu.h"
#include "GameActions.h"
#include "Audio.h"
#include "ComboTrial.h"
#include "FontRenderer.h"
#include "GameConstants.h"
#include "GameSettings.h"
#include "Input.h"
#include "SceneShared.h"
#include "UILayout.h"
#include "UiTheme.h"
#include <iterator>
using namespace engine::graphics;

namespace engine::game {
namespace {
constexpr const char* kWhiteTexture = "Resources/white.png";
// 本編のポーズは9行（合体図鑑の行がある）になるので、画面の高さ720に収まるよう行を少し詰めている
constexpr Vector2 kMenuPosition = { 440.0f, 180.0f };
constexpr Vector2 kMenuItemSize = { 400.0f, 54.0f };
constexpr float kValueTextX = 900.0f; // 行の右に出す今の値の左端
constexpr float kValueTextOffsetY = 8.0f; // 行の上端から今の値までの縦の距離
constexpr int kBgmVolumeRow = 1; // 今の値を出す行の番号（RebuildItemsの並び）
constexpr int kSeVolumeRow = 2;
constexpr int kAutoComboRow = 3;
constexpr int kHitboxViewRow = 4; // オートコンボの下、武器の合体とは別の場面でだけ出す
constexpr int kWeaponFusionRow = 4;

/** @brief 行の右に出す今の値の位置（行の位置から決めるので、行の大きさを変えてもずれない） */
constexpr Vector2 ValueTextPosition(int row) {
    return { kValueTextX, kMenuPosition.y + kMenuItemSize.y * static_cast<float>(row) + kValueTextOffsetY };
}
constexpr Vector2 kBgmVolumeTextPosition = ValueTextPosition(kBgmVolumeRow);
constexpr Vector2 kSeVolumeTextPosition = ValueTextPosition(kSeVolumeRow);
constexpr Vector2 kAutoComboTextPosition = ValueTextPosition(kAutoComboRow);
constexpr Vector2 kWeaponFusionTextPosition = ValueTextPosition(kWeaponFusionRow);
// 色と見出しの大きさはUiTheme（暗幕=幕、見出し=金、設定の今の値=案内の色）
constexpr float kValueTextScale = 1.5f;
constexpr float kTitleY = 120.0f; // 見出しの上端（左右は画面の中央にそろえる）
constexpr float kHalf = 0.5f; // 文字を左右の中央にそろえる時に幅へ掛ける割合

// コンボ練習の一覧と退出の確認（画面中央に見出しと選択肢）
constexpr Vector2 kSubMenuPosition = { 440.0f, 260.0f };
constexpr Vector2 kSubMenuItemSize = { 400.0f, 56.0f };
constexpr float kSubMenuLabelScale = 1.6f;
constexpr float kSubTitleY = 190.0f;
constexpr const wchar_t* kComboTrialTitle = L"コンボ練習";
constexpr const wchar_t* kConfirmExitTitle = L"本当に戻りますか？";
constexpr const wchar_t* kControlsTitle = L"操作説明";
constexpr const wchar_t* kControlsBackHint = L"[{Back}] もどる";
constexpr Vector2 kControlsListPosition = { 470.0f, 230.0f }; // 操作の一覧の左上
constexpr float kControlsBackHintY = 640.0f;
constexpr const char* kStopTrialLabel = "練習をやめる";
constexpr const char* kBackLabel = "もどる";
constexpr const char* kConfirmNoLabel = "いいえ";
constexpr const char* kConfirmYesLabel = "はい";
// 当たり判定の内訳（種類が多いので、ほかの一覧より上から詰めて並べる）
constexpr const wchar_t* kHitboxPartsTitle = L"当たり判定の内訳";
constexpr Vector2 kHitboxPartsPosition = { 440.0f, 200.0f };
constexpr Vector2 kHitboxPartsItemSize = { 400.0f, 52.0f };
constexpr float kHitboxPartsTitleY = 140.0f;
constexpr float kHitboxPartsValueX = 860.0f; // 行の右に出すON/OFFの左端
constexpr const char* kOnLabel = "< ON >";
constexpr const char* kOffLabel = "< OFF >";
constexpr int kConfirmYesRow = 1; // いいえを先に置き、うっかり決定しても戻らないようにする
}

// ══════════════════════════════════════════════════════
// ページ（メニュー / コマンド表）
// ══════════════════════════════════════════════════════

/** @brief 一時停止中の画面の1ページ */
class PauseMenu::IPage {
public:
    /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
    virtual ~IPage() = default;
    /** @brief 入力を受け付ける（ページの切り替えもここで行う） */
    virtual void Update(PauseMenu& pause, Input* input) const = 0;
    /** @brief 文字とパネルを積む */
    virtual void Draw(PauseMenu& pause, const Input* input) const = 0;
    /** @brief 戻るボタンをこのページで使うか（使うなら一時停止の解除には回さない） */
    virtual bool HandlesBack() const = 0;
};

/** @brief ポーズメニューの入力と描画を処理するページ */
class PauseMenu::MenuPage : public PauseMenu::IPage {
public:
    /** @brief ポーズメニューの入力を処理する */
    void Update(PauseMenu& pause, Input* input) const override {
        pause.UpdateMenu(input);
    }
    /** @brief ポーズメニューを描画する */
    void Draw(PauseMenu& pause, const Input*) const override {
        pause.DrawMenu();
    }
    /** @brief 戻る入力をこのページで扱うかを返す */
    bool HandlesBack() const override {
        return false;
    }
};

/** @brief ポーズ中のコマンド表と戻る操作を処理するページ */
class PauseMenu::CommandListPage : public PauseMenu::IPage {
public:
    /** @brief コマンド表のページの入力を処理する（戻るでメニューへ戻る） */
    void Update(PauseMenu& pause, Input* input) const override {
        if (pause.commandList_.Update(input)) {
            pause.page_ = &Menu();
        }
    }
    /** @brief コマンド表のページを描画する */
    void Draw(PauseMenu& pause, const Input* input) const override {
        pause.commandList_.Draw(input);
    }
    // 戻るボタンはコマンド表を閉じるのに使う（一時停止は解除しない）
    bool HandlesBack() const override {
        return true;
    }
};

/** @brief ポーズ中の合体図鑑と戻る操作を処理するページ */
class PauseMenu::FusionBookPage : public PauseMenu::IPage {
public:
    /** @brief 合体図鑑のページの入力を処理する（戻るでメニューへ戻る） */
    void Update(PauseMenu& pause, Input* input) const override {
        if (pause.fusionBook_.Update(input)) {
            pause.page_ = &Menu();
        }
    }
    /** @brief 合体図鑑のページを描画する */
    void Draw(PauseMenu& pause, const Input* input) const override {
        pause.fusionBook_.Draw(input);
    }
    // 戻るボタンは図鑑を閉じるのに使う（一時停止は解除しない）
    bool HandlesBack() const override {
        return true;
    }
};

/** @brief 操作説明のページ（戻る・決定でメニューへ） */
class PauseMenu::ControlsPage : public PauseMenu::IPage {
public:
    /** @brief 戻るか決定でメニューへ戻る */
    void Update(PauseMenu& pause, Input* input) const override {
        if (input->TriggerMenuCancel() || input->TriggerMenuConfirm()) {
            pause.page_ = &Menu();
        }
    }
    /** @brief 見出しと操作の一覧を描画する */
    void Draw(PauseMenu& pause, const Input*) const override {
        pause.DrawControls();
    }
    // 戻るボタンは操作説明を閉じるのに使う（一時停止は解除しない）
    bool HandlesBack() const override {
        return true;
    }
};

/** @brief コンボ練習の一覧のページ（戻るでメニューへ） */
class PauseMenu::ComboTrialPage : public PauseMenu::IPage {
public:
    /** @brief 一覧の入力を処理する */
    void Update(PauseMenu& pause, Input* input) const override {
        pause.UpdateComboTrialList(input);
    }
    /** @brief 見出しと一覧を描画する */
    void Draw(PauseMenu& pause, const Input*) const override {
        pause.DrawSubMenu(kComboTrialTitle, pause.trialMenu_);
    }
    // 戻るボタンは一覧を閉じるのに使う（一時停止は解除しない）
    bool HandlesBack() const override {
        return true;
    }
};

/** @brief 当たり判定の種類ごとのON/OFFのページ（戻るでメニューへ） */
class PauseMenu::HitboxPartsPage : public PauseMenu::IPage {
public:
    /** @brief 一覧の入力を処理する */
    void Update(PauseMenu& pause, Input* input) const override {
        pause.UpdateHitboxParts(input);
    }
    /** @brief 見出しと一覧と今の値を描画する */
    void Draw(PauseMenu& pause, const Input*) const override {
        pause.DrawHitboxParts();
    }
    // 戻るボタンは一覧を閉じるのに使う（一時停止は解除しない）
    bool HandlesBack() const override {
        return true;
    }
};

/** @brief 退出してよいかを聞くページ（戻るでメニューへ） */
class PauseMenu::ConfirmExitPage : public PauseMenu::IPage {
public:
    /** @brief 確認の入力を処理する */
    void Update(PauseMenu& pause, Input* input) const override {
        pause.UpdateConfirmExit(input);
    }
    /** @brief 見出しと いいえ/はい を描画する */
    void Draw(PauseMenu& pause, const Input*) const override {
        pause.DrawSubMenu(kConfirmExitTitle, pause.confirmMenu_);
    }
    // 戻るボタンは確認を閉じるのに使う（一時停止は解除しない）
    bool HandlesBack() const override {
        return true;
    }
};

/** @brief メニューのページの共有インスタンスを返す */
const PauseMenu::IPage& PauseMenu::Menu() {
    static const MenuPage kPage;
    return kPage;
}

/** @brief コマンド表のページの共有インスタンスを返す */
const PauseMenu::IPage& PauseMenu::CommandList() {
    static const CommandListPage kPage;
    return kPage;
}

/** @brief 合体図鑑のページの共有インスタンスを返す */
const PauseMenu::IPage& PauseMenu::FusionBook() {
    static const FusionBookPage kPage;
    return kPage;
}

/** @brief 操作説明のページの共有インスタンスを返す */
const PauseMenu::IPage& PauseMenu::Controls() {
    static const ControlsPage kPage;
    return kPage;
}

/** @brief コンボ練習の一覧のページの共有インスタンスを返す */
const PauseMenu::IPage& PauseMenu::ComboTrialList() {
    static const ComboTrialPage kPage;
    return kPage;
}

/** @brief 当たり判定の内訳のページの共有インスタンスを返す */
const PauseMenu::IPage& PauseMenu::HitboxParts() {
    static const HitboxPartsPage kPage;
    return kPage;
}

/** @brief 退出の確認のページの共有インスタンスを返す */
const PauseMenu::IPage& PauseMenu::ConfirmExit() {
    static const ConfirmExitPage kPage;
    return kPage;
}

// ══════════════════════════════════════════════════════
// 初期化・更新・描画
// ══════════════════════════════════════════════════════

/** @brief 一時停止メニューの描画に使う部品と、退出項目の文言と動作を受け取って準備する */
void PauseMenu::Initialize(SpriteCommon* spriteCommon, FontRenderer* fontRenderer, Audio* audio,
    const std::string& layoutName, ExitItem exitItem) {
    fontRenderer_ = fontRenderer;
    audio_ = audio;
    layoutName_ = layoutName;
    exitItem_ = std::move(exitItem);

    overlay_ = std::make_unique<Sprite>();
    overlay_->Initialize(spriteCommon, kWhiteTexture);
    overlay_->SetPosition({ 0.0f, 0.0f });
    overlay_->SetSize({ gameConstants::kScreenWidth, gameConstants::kScreenHeight });

    menu_.Initialize(spriteCommon, fontRenderer, audio);
    menu_.BindLayout(layoutName_, "pause_menu", kMenuPosition, kMenuItemSize);
    RebuildItems();
    commandList_.Initialize(fontRenderer, audio);
    fusionBook_.Initialize(fontRenderer, audio);

    UIMenuStyle subStyle;
    subStyle.labelScale = kSubMenuLabelScale;
    subStyle.centerLabels = true;
    trialMenu_.Initialize(spriteCommon, fontRenderer, audio);
    trialMenu_.BindLayout(layoutName_, "pause_trial_menu", kSubMenuPosition, kSubMenuItemSize, subStyle);
    confirmMenu_.Initialize(spriteCommon, fontRenderer, audio);
    confirmMenu_.BindLayout(layoutName_, "pause_confirm_menu", kSubMenuPosition, kSubMenuItemSize, subStyle);
    confirmMenu_.SetItems({ { kConfirmNoLabel }, { kConfirmYesLabel } });
    UIMenuStyle partsStyle;
    partsStyle.labelScale = kSubMenuLabelScale;
    hitboxPartsMenu_.Initialize(spriteCommon, fontRenderer, audio);
    hitboxPartsMenu_.BindLayout(layoutName_, "pause_hitbox_menu", kHitboxPartsPosition, kHitboxPartsItemSize, partsStyle);
    page_ = &Menu();
}

/** @brief コンボ練習の項目を出す */
void PauseMenu::EnableComboTrial(ComboTrial* trial) {
    comboTrial_ = trial;
    RebuildItems();
}

/** @brief 当たり判定の表示のON/OFFの項目を出す（実戦トレーニングだけで使う） */
void PauseMenu::EnableHitboxOptions(bool& visible, const std::vector<Toggle>& parts) {
    hitboxView_ = &visible;
    hitboxParts_ = parts;
    // 行の並びはここで1回だけ決める（切り替えのたびに並べ直すと、ハイライトの画像を描画の途中で作り直してしまう）
    std::vector<UIButton> items;
    for (const Toggle& part : hitboxParts_) {
        items.push_back({ part.label });
    }
    items.push_back({ kBackLabel });
    hitboxPartsMenu_.SetItems(items);
    RebuildItems();
}

/** @brief 武器の合体のON/OFFの項目を出す（オートコンボの下、本編のポーズだけで使う） */
void PauseMenu::EnableWeaponFusionOption() {
    weaponFusionOption_ = true;
    RebuildItems();
}

/** @brief 今の設定に合わせてメニューの項目を並べ直す（音量の値は行1〜3、合体は行4の横に出すので、その並びは変えない） */
void PauseMenu::RebuildItems() {
    rows_ = { Row::kResume, Row::kBgmVolume, Row::kSeVolume, Row::kAutoCombo };
    std::vector<UIButton> items = { { "ゲームに戻る" }, { "BGM音量" }, { "SE音量" }, { "オートコンボ" } };
    if (hitboxView_) {
        rows_.push_back(Row::kHitboxView);
        items.push_back({ "当たり判定の表示" });
        rows_.push_back(Row::kHitboxParts);
        items.push_back({ "当たり判定の内訳" });
    }
    if (weaponFusionOption_) {
        rows_.push_back(Row::kWeaponFusion);
        items.push_back({ "武器の合体" });
        rows_.push_back(Row::kFusionBook);
        items.push_back({ "合体図鑑" });
    }
    rows_.push_back(Row::kControls);
    items.push_back({ "操作説明" });
    rows_.push_back(Row::kCommandList);
    items.push_back({ "コマンド表" });
    if (comboTrial_ != nullptr && !comboTrial_->Trials().empty()) {
        rows_.push_back(Row::kComboTrial);
        items.push_back({ "コンボ練習" });
    }
    rows_.push_back(Row::kExit);
    items.push_back({ exitItem_.label });
    menu_.SetItems(items);
}

/** @brief 開閉と一時停止中の入力を処理する */
bool PauseMenu::Update(Input* input, bool canOpen) {
    // コマンド表を開いている間の戻るボタンはコマンド表を閉じるのに使い、一時停止の解除には回さない
    const bool toggle = input->TriggerAction(GameAction::kPause)
        || (controller_.IsPaused() && !page_->HandlesBack() && input->TriggerMenuCancel());
    const bool wasPaused = controller_.IsPaused();
    const GamePauseController::UpdateMode mode = controller_.Advance(toggle && canOpen);
    if (mode == GamePauseController::UpdateMode::kMenu) {
        page_->Update(*this, input);
    }
    if (!controller_.IsPaused()) {
        // コマンド表を開いたまま一時停止を解いた時も、見本の姿勢をやめてから再開する
        if (page_ == &CommandList()) {
            commandList_.Close();
        }
        page_ = &Menu(); // 次に一時停止した時はメニューから始める
    }
    // 閉じたフレームも止める（閉じるのに使った戻るボタンがシーン側の操作にまで届かないようにする）
    return wasPaused || mode != GamePauseController::UpdateMode::kPlay;
}

/** @brief 一時停止をすぐ解いて開いているページも閉じる */
void PauseMenu::ForceResume() {
    controller_.Resume();
    if (page_ == &CommandList()) {
        commandList_.Close();
    }
    page_ = &Menu();
}

/** @brief 自動テストが見て回る時の今のページの様子 */
MenuTourState PauseMenu::GetTourState() const {
    MenuTourState state;
    if (!controller_.IsPaused()) {
        return state;
    }
    if (page_ == &CommandList()) {
        return commandList_.GetTourState("ポーズのコマンド表");
    }
    if (page_ == &FusionBook()) {
        return fusionBook_.GetTourState();
    }
    if (page_ != &Menu()) {
        // 操作説明・コンボ練習・退出の確認は、戻るでメニューへ戻るだけにする（決定すると練習が始まったり退出したりする）
        state.kind = MenuTourKind::kText;
        state.page = page_ == &Controls() ? "ポーズの操作説明" : "ポーズのほかのページ";
        return state;
    }
    state.kind = MenuTourKind::kMenu;
    state.page = "ポーズ";
    state.cursor = menu_.GetSelectedIndex();
    state.count = menu_.GetItemCount();
    state.root = true;
    state.closeWithBack = true;
    // 開いて戻ってこられるページの行だけ決定する（再開・退出・設定の切り替えは押さない）
    for (size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i] == Row::kControls || rows_[i] == Row::kCommandList || rows_[i] == Row::kFusionBook) {
            state.openRows.push_back(static_cast<int>(i));
        }
    }
    return state;
}

/** @brief メニューページの入力（音量・オートコンボ・決定） */
void PauseMenu::UpdateMenu(Input* input) {
    menu_.Update(input);

    const int index = menu_.GetSelectedIndex();
    const Row row = index >= 0 && index < static_cast<int>(rows_.size()) ? rows_[index] : Row::kResume;
    if (row == Row::kBgmVolume || row == Row::kSeVolume) {
        float delta = 0.0f;
        if (input->TriggerMenuLeft()) {
            delta = -sceneShared::kVolumeStep;
        } else if (input->TriggerMenuRight()) {
            delta = sceneShared::kVolumeStep;
        }
        if (delta != 0.0f) {
            sceneShared::AdjustVolume(audio_, row == Row::kBgmVolume, delta);
        }
    }

    const bool confirmed = menu_.ConsumeConfirm(input);
    const bool toggle = confirmed || input->TriggerMenuLeft() || input->TriggerMenuRight();
    if (toggle && row == Row::kHitboxView) {
        *hitboxView_ = !*hitboxView_;
    }
    if (toggle && row == Row::kAutoCombo) {
        sceneShared::ToggleAutoCombo(audio_);
    }
    if (toggle && row == Row::kWeaponFusion) {
        sceneShared::ToggleWeaponFusion(audio_);
    }
    if (!confirmed) {
        return;
    }
    if (row == Row::kResume) {
        controller_.Resume();
    } else if (row == Row::kControls) {
        page_ = &Controls();
    } else if (row == Row::kCommandList) {
        commandList_.Open();
        page_ = &CommandList();
    } else if (row == Row::kFusionBook) {
        fusionBook_.Open();
        page_ = &FusionBook();
    } else if (row == Row::kHitboxParts) {
        page_ = &HitboxParts();
    } else if (row == Row::kComboTrial) {
        OpenComboTrialList();
    } else if (row == Row::kExit) {
        // 戻ると今の進み具合が失われるので、一度確かめる（カーソルは いいえ から）
        confirmMenu_.SetItems({ { kConfirmNoLabel }, { kConfirmYesLabel } });
        page_ = &ConfirmExit();
    }
}

/** @brief コンボ練習の一覧を、今練習中かに合わせて並べ直して開く */
void PauseMenu::OpenComboTrialList() {
    std::vector<UIButton> items;
    for (const ComboTrial::Trial& trial : comboTrial_->Trials()) {
        items.push_back({ trial.name });
    }
    if (comboTrial_->IsActive()) {
        items.push_back({ kStopTrialLabel });
    }
    items.push_back({ kBackLabel });
    trialMenu_.SetItems(items);
    page_ = &ComboTrialList();
}

/** @brief コンボ練習の一覧の入力（コンボ名で練習を始めて再開、練習をやめる、もどる） */
void PauseMenu::UpdateComboTrialList(Input* input) {
    trialMenu_.Update(input);
    if (input->TriggerMenuCancel()) {
        page_ = &Menu();
        return;
    }
    if (!trialMenu_.ConsumeConfirm(input)) {
        return;
    }
    const size_t index = static_cast<size_t>(trialMenu_.GetSelectedIndex());
    const size_t trialCount = comboTrial_->Trials().size();
    if (index < trialCount) {
        comboTrial_->Start(index);
        controller_.Resume();
    } else if (index == trialCount && comboTrial_->IsActive()) {
        comboTrial_->Stop();
        controller_.Resume();
    } else {
        page_ = &Menu();
    }
}

/** @brief 当たり判定の内訳の入力（決定と左右でON/OFF、もどる・戻るでメニューへ） */
void PauseMenu::UpdateHitboxParts(Input* input) {
    hitboxPartsMenu_.Update(input);
    if (input->TriggerMenuCancel()) {
        page_ = &Menu();
        return;
    }
    const size_t index = static_cast<size_t>(hitboxPartsMenu_.GetSelectedIndex());
    const bool confirmed = hitboxPartsMenu_.ConsumeConfirm(input);
    if (index >= hitboxParts_.size()) {
        if (confirmed) {
            page_ = &Menu();
        }
        return;
    }
    if (confirmed || input->TriggerMenuLeft() || input->TriggerMenuRight()) {
        *hitboxParts_[index].value = !*hitboxParts_[index].value;
    }
}

/** @brief 当たり判定の内訳の見出しと一覧、各行の右に今のON/OFFを積む */
void PauseMenu::DrawHitboxParts() {
    UILayout& layout = UILayout::Get(layoutName_);
    hitboxPartsMenu_.Draw();
    DrawCenteredTitle(kHitboxPartsTitle, layout.Float("pause.hitbox_title_y", kHitboxPartsTitleY));
    const float scale = layout.Float("pause.volume_scale", kValueTextScale);
    const Vector4 color = layout.Color("pause.volume_color", Theme().info);
    for (size_t i = 0; i < hitboxParts_.size(); ++i) {
        const float y = kHitboxPartsPosition.y + kHitboxPartsItemSize.y * static_cast<float>(i) + kValueTextOffsetY;
        fontRenderer_->DrawString(*hitboxParts_[i].value ? kOnLabel : kOffLabel, kHitboxPartsValueX, y, scale, color);
    }
}

/** @brief 退出の確認の入力（はいで退出、いいえ・戻るでメニューへ） */
void PauseMenu::UpdateConfirmExit(Input* input) {
    confirmMenu_.Update(input);
    if (input->TriggerMenuCancel()) {
        page_ = &Menu();
        return;
    }
    if (!confirmMenu_.ConsumeConfirm(input)) {
        return;
    }
    if (confirmMenu_.GetSelectedIndex() != kConfirmYesRow) {
        page_ = &Menu();
        return;
    }
    controller_.Resume();
    if (exitItem_.onSelect) {
        exitItem_.onSelect();
    }
}

/** @brief 見出しと選択肢を中央に積む */
void PauseMenu::DrawSubMenu(const wchar_t* title, UIMenu& menu) {
    UILayout& layout = UILayout::Get(layoutName_);
    menu.Draw();
    DrawCenteredTitle(title, layout.Float("pause.sub_title_y", kSubTitleY));
}

/** @brief ページの見出しを画面の左右中央に、影付きの金色で積む */
void PauseMenu::DrawCenteredTitle(const std::wstring& title, float y) {
    const UiTheme& theme = Theme();
    UILayout& layout = UILayout::Get(layoutName_);
    const float scale = layout.Float("pause.title_scale", theme.scaleTitle);
    const float width = FontRenderer::MeasureStringW(title, scale).x;
    uiDraw::ShadowText(*fontRenderer_, title, gameConstants::kScreenCenterX - width * kHalf, y, scale,
        layout.Color("pause.title_color", theme.accent));
}

/** @brief 一時停止中なら暗幕と今のページを積む（一時停止中でなければ何もしない） */
void PauseMenu::Draw(const Input* input) {
    if (!controller_.IsPaused()) {
        return;
    }
    UILayout& layout = UILayout::Get(layoutName_);
    overlay_->SetColor(layout.Color("pause.background_color", Theme().overlay));
    overlay_->Update();
    overlay_->Draw();
    page_->Draw(*this, input);
}

/** @brief 開いているページに合わせて、技の見本か合体した武器を3Dで描く */
void PauseMenu::DrawCommandPreview(const CommandPreviewRenderer& renderer) {
    if (!controller_.IsPaused()) {
        return;
    }
    if (page_ == &CommandList()) {
        commandList_.DrawPreview(renderer);
    } else if (page_ == &FusionBook()) {
        fusionBook_.DrawPreview(renderer);
    }
}

/** @brief 操作説明のページの描画（見出しと、ボタンごとの操作の一覧） */
void PauseMenu::DrawControls() {
    UILayout& layout = UILayout::Get(layoutName_);
    DrawCenteredTitle(kControlsTitle, layout.Float("pause.sub_title_y", kSubTitleY));
    // 一覧の表記は、最後に使った機器（キーボード/パッド）に合わせて変わる
    // 見出しはページの上に大きく出しているので、一覧の上には出さない
    sceneShared::DrawControlsHud(*fontRenderer_, layout.Pos("pause.controls_pos", kControlsListPosition), L": 調べる・入口に入る", L"");
    const Input* input = Input::GetCurrent();
    const std::wstring backHint = input != nullptr ? input->ExpandPrompts(kControlsBackHint) : std::wstring(kControlsBackHint);
    const float backScale = layout.Float("pause.controls_back_scale", Theme().scaleBody);
    const float backWidth = FontRenderer::MeasureStringW(backHint, backScale).x;
    uiDraw::Label(*fontRenderer_, backHint, gameConstants::kScreenCenterX - backWidth * kHalf,
        layout.Float("pause.controls_back_y", kControlsBackHintY), backScale, Theme().text);
}

/** @brief メニューページの描画（項目・現在値・見出し） */
void PauseMenu::DrawMenu() {
    UILayout& layout = UILayout::Get(layoutName_);
    menu_.Draw();

    const float valueScale = layout.Float("pause.volume_scale", kValueTextScale);
    const Vector4 valueColor = layout.Color("pause.volume_color", Theme().info);
    const GameSettings& settings = GameSettingsManager::GetInstance()->Get();
    auto drawVolume = [&](const char* key, const Vector2& defaultPosition, float volume) {
        const Vector2 position = layout.Pos(key, defaultPosition);
        fontRenderer_->DrawString(sceneShared::VolumeLabel(volume), position.x, position.y, valueScale, valueColor);
    };
    drawVolume("pause.bgm_volume_pos", kBgmVolumeTextPosition, settings.bgmVolume);
    drawVolume("pause.se_volume_pos", kSeVolumeTextPosition, settings.seVolume);
    const Vector2 autoComboPosition = layout.Pos("pause.auto_combo_pos", kAutoComboTextPosition);
    // コンボ練習の間はオートコンボを止めているので、設定がONでも今は切れていると分かるように出す
    if (comboTrial_ != nullptr && comboTrial_->IsActive()) {
        fontRenderer_->DrawStringW(L"< OFF >（練習中）", autoComboPosition.x, autoComboPosition.y, valueScale, valueColor);
    } else {
        fontRenderer_->DrawString(sceneShared::AutoComboLabel(), autoComboPosition.x, autoComboPosition.y, valueScale, valueColor);
    }
    if (hitboxView_) {
        const auto drawToggle = [&](const char* key, int row, bool enabled) {
            const Vector2 pos = layout.Pos(key, ValueTextPosition(row));
            fontRenderer_->DrawString(enabled ? "< ON >" : "< OFF >", pos.x, pos.y, valueScale, valueColor);
        };
        drawToggle("pause.hitbox_view_pos", kHitboxViewRow, *hitboxView_);
    }
    if (weaponFusionOption_) {
        const Vector2 fusionPosition = layout.Pos("pause.weapon_fusion_pos", kWeaponFusionTextPosition);
        fontRenderer_->DrawString(sceneShared::WeaponFusionLabel(), fusionPosition.x, fusionPosition.y, valueScale, valueColor);
    }

    DrawCenteredTitle(L"ポーズ", layout.Float("pause.title_y", kTitleY));
}

} // namespace engine::game
