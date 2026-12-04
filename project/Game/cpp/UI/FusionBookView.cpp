/**
 * @file FusionBookView.cpp
 * @brief 合体図鑑の画面（FusionBookView）の実装
 */
#include "FusionBookView.h"
#include "UiTheme.h"
#include "Audio.h"
#include "Camera.h"
#include "CombatTuning.h"
#include "CommandListView.h"
#include "DirectXCommon.h"
#include "EngineContext.h"
#include "FontRenderer.h"
#include "GameConstants.h"
#include "Matrix4x4.h"
#include "ModelCommon.h"
#include "ModelManager.h"
#include "Object3d.h"
#include "Object3dCommon.h"
#include "PostEffectRenderTarget.h"
#include "SceneShared.h"
#include "ShadowManager.h"
#include "Input.h"
#include "MenuTourState.h"
#include "RunData.h"
#include "Weapon.h"
#include "WeaponManager.h"
#include <cmath>
#include <cstdio>
#include <string>

namespace engine::game {
namespace {
// 見出しと集めた数
constexpr Vector2 kTitlePosition = { 100.0f, 50.0f };
constexpr float kTitleScale = 1.8f;
constexpr float kCountGap = 40.0f; // 見出しと集めた数の間
constexpr float kCountScale = 1.3f;
// 表（縦が土台、横が素材）
constexpr Vector2 kGridOrigin = { 300.0f, 170.0f }; // 左上のマスの左上
constexpr Vector2 kCellSize = { 110.0f, 50.0f }; // マス1つの大きさ
constexpr float kCellPadding = 4.0f; // マスの背景を少し小さくする幅
constexpr float kAxisScale = 1.1f; // 行と列の武器の名前
constexpr float kRowLabelX = 120.0f; // 行の武器の名前の左端
constexpr float kColumnLabelY = 130.0f; // 列の武器の名前の上端
constexpr float kCornerLabelY = 105.0f; // 表の左上に出す 土台＼素材 の上端
constexpr float kMarkScale = 1.5f; // マスの中の ● と ？
constexpr float kMarkOffsetX = 42.0f; // マスの左端から印までの横の距離
constexpr float kMarkOffsetY = 9.0f; // マスの上端から印までの縦の距離
constexpr float kAxisOffsetY = 12.0f; // 行の名前をマスの上端からずらす量
constexpr float kKnownMarkWhiteMix = 0.25f; // 開いたマスの印を素材の色から少し白へ寄せる
// 下の詳しい中身と操作の案内
constexpr Vector2 kDetailPosition = { 120.0f, 560.0f };
constexpr float kDetailScale = 1.2f;
constexpr Vector2 kHintPosition = { 120.0f, 660.0f };
constexpr float kHintScale = 1.0f;
constexpr size_t kNumberTextCapacity = 64; // 数を文字にする時の長さ
// 右の見本の欄（表の右、表と同じ高さ）
constexpr Vector2 kPreviewPosition = { 1085.0f, 170.0f }; // 欄の左上
constexpr Vector2 kPreviewSize = { 175.0f, 350.0f }; // 欄の大きさ（合体した武器は縦に2本ぶんなので縦長）
constexpr float kPreviewMarkScale = 2.4f; // まだ作っていない時に欄の中央に出す ？ の大きさ
constexpr const char* kWeaponIconsPath = "Resources/Config/weapon_icons.json"; // 武器のモデルと大きさの補正（武器欄のアイコンと同じ物）
constexpr float kPreviewFovY = 0.45f; // 見本のカメラの縦の画角（ラジアン）
constexpr float kPreviewCameraDistance = 4.4f; // 見本のカメラから武器までの距離、2本ぶんの高さが欄に収まる距離
constexpr float kPreviewCenterY = 0.08f; // カメラの高さ、上へ伸びる土台と下へ伸びる素材の真ん中
constexpr float kPreviewTilt = 0.2f; // 武器を奥へ少し倒して厚みを見せる角度（ラジアン）
constexpr float kPreviewSpinPerFrame = 0.02f; // 1フレームに縦の軸で回す角度（ラジアン）
constexpr float kFusedPartnerScale = 0.8f; // 素材を土台に対してどれだけの大きさで付けるか（武器欄のアイコンと同じ）
constexpr float kCenterRatio = 0.5f; // 欄の中央にそろえる時に幅へ掛ける割合

/** @brief 数を書式どおりに文字にする */
std::wstring FormatNumber(const wchar_t* format, float value) {
    wchar_t text[kNumberTextCapacity];
    std::swprintf(text, kNumberTextCapacity, format, value);
    return text;
}
} // namespace

/** @brief 見本を写すカメラを作る */
FusionBookView::FusionBookView() : previewCamera_(std::make_unique<engine::graphics::Camera>()) {
}

/** @brief 見本のモデルとカメラを手放す */
FusionBookView::~FusionBookView() = default;

/** @brief 武器の一覧の順に、土台と素材のモデルを武器欄のアイコンと同じ素材で作る */
void FusionBookView::InitializePreview(engine::graphics::ModelCommon* modelCommon) {
    if (modelCommon == nullptr || !previewBases_.empty()) {
        return;
    }
    // 描いている途中の資源を消さないよう、開いた時ではなくシーンの初期化で全部作っておく
    const auto assets = sceneShared::LoadWeaponIconAssets(kWeaponIconsPath);
    const auto& list = WeaponManager::GetInstance()->GetList();
    previewBases_.resize(list.size());
    previewPartners_.resize(list.size());
    const auto create = [modelCommon](PreviewModel& model, const sceneShared::WeaponIconAsset& asset) {
        model.scale = asset.scale;
        model.baseYaw = asset.baseYaw;
        model.object = std::make_unique<engine::graphics::Object3d>();
        model.object->Initialize(modelCommon);
        model.object->SetModel(engine::Services().models->GetOrLoad(modelCommon, asset.modelPath, asset.texturePath));
        model.object->SetEnableLighting(true);
    };
    for (size_t i = 0; i < list.size(); ++i) {
        for (const auto& asset : assets) {
            if (asset.type == list[i].type) {
                create(previewBases_[i], asset);
                create(previewPartners_[i], asset);
                break;
            }
        }
    }
}

/** @brief 文字の描画先と効果音の再生先を受け取る */
void FusionBookView::Initialize(FontRenderer* fontRenderer, engine::Audio* audio) {
    fontRenderer_ = fontRenderer;
    audio_ = audio;
}

/** @brief 開いた時に呼ぶ（ふつうの合体のページの左上から始める） */
void FusionBookView::Open() {
    bossPage_ = false;
    cursorRow_ = 0;
    cursorColumn_ = 0;
    previewSpin_ = 0.0f;
}

/** @brief 表の行と列の数（武器の一覧の数） */
int FusionBookView::WeaponCount() const {
    return static_cast<int>(WeaponManager::GetInstance()->GetList().size());
}

/** @brief 自動テストが見て回る時の今の様子 */
MenuTourState FusionBookView::GetTourState() const {
    constexpr int kPageCount = 2; // ふつうの合体とボスの武器どうしの合体
    MenuTourState state;
    state.kind = MenuTourKind::kGrid;
    state.page = "合体図鑑";
    state.count = WeaponCount();
    state.cursor = cursorRow_ * state.count + cursorColumn_;
    state.tab = bossPage_ ? 1 : 0;
    state.tabCount = kPageCount;
    return state;
}

/** @brief カーソル移動の音を鳴らす */
void FusionBookView::PlayCursorSound() const {
    if (audio_ != nullptr) {
        audio_->PlayMenuSelect();
    }
}

/** @brief 選んでいるマスの組み合わせが図鑑に載っているか */
bool FusionBookView::IsSelectedKnown() const {
    const auto& list = WeaponManager::GetInstance()->GetList();
    if (cursorRow_ >= static_cast<int>(list.size()) || cursorColumn_ >= static_cast<int>(list.size())) {
        return false;
    }
    return RunData::GetInstance()->HasFusion(static_cast<int>(list[cursorRow_].type), static_cast<int>(list[cursorColumn_].type), bossPage_);
}

/** @brief マスの選択とページの切り替えを受け付ける */
bool FusionBookView::Update(engine::Input* input) {
    previewSpin_ = std::fmod(previewSpin_ + kPreviewSpinPerFrame, gameConstants::kPi * 2.0f);
    if (input->TriggerMenuCancel()) {
        PlayCursorSound();
        return true;
    }
    const int count = WeaponCount();
    if (count <= 0) {
        return false;
    }
    // 上下左右でマスを選ぶ（端から端へ回り込む）
    const int previousRow = cursorRow_;
    const int previousColumn = cursorColumn_;
    if (input->TriggerMenuUp()) {
        cursorRow_ = (cursorRow_ - 1 + count) % count;
    }
    if (input->TriggerMenuDown()) {
        cursorRow_ = (cursorRow_ + 1) % count;
    }
    if (input->TriggerMenuLeft()) {
        cursorColumn_ = (cursorColumn_ - 1 + count) % count;
    }
    if (input->TriggerMenuRight()) {
        cursorColumn_ = (cursorColumn_ + 1) % count;
    }
    if (cursorRow_ != previousRow || cursorColumn_ != previousColumn) {
        PlayCursorSound();
    }
    // 決定でふつうの合体とボスの武器どうしの合体のページを切り替える
    if (input->TriggerMenuConfirm()) {
        bossPage_ = !bossPage_;
        PlayCursorSound();
    }
    return false;
}

/** @brief 選んでいるマスの詳しい中身を作る */
std::wstring FusionBookView::DetailText() const {
    const auto& list = WeaponManager::GetInstance()->GetList();
    if (cursorRow_ >= static_cast<int>(list.size()) || cursorColumn_ >= static_cast<int>(list.size())) {
        return std::wstring();
    }
    const WeaponData& base = list[cursorRow_];
    const WeaponData& partner = list[cursorColumn_];
    const std::wstring recipe = std::wstring(WeaponTypeLabel(base.type)) + L"＋" + WeaponTypeLabel(partner.type);
    const bool known = RunData::GetInstance()->HasFusion(static_cast<int>(base.type), static_cast<int>(partner.type), bossPage_);
    if (!known) {
        return recipe + L"  ？？？（まだ作っていない）";
    }
    // ボスの武器どうしの合体は、主軸の武器のボスが味方になる
    if (bossPage_) {
        return recipe + L"  強さ " + FormatNumber(L"×%.1f", CombatTune().bossFusionDamageMult);
    }
    return recipe + L"  " + WeaponManager::GetDisplayName(partner) + L" の力をまとう  強さ "
        + FormatNumber(L"×%.1f", CombatTune().fusionDamageMult) + L"  耐久 "
        + FormatNumber(L"%.0f", static_cast<float>(CombatTune().fusionDurability));
}

/** @brief 文字とパネルを積む（毎フレーム、FontRenderer::Reset() の後に呼ぶ） */
void FusionBookView::Draw(const engine::Input* input) {
    if (fontRenderer_ == nullptr) {
        return;
    }
    FontRenderer& font = *fontRenderer_;
    const auto& list = WeaponManager::GetInstance()->GetList();
    const int count = WeaponCount();
    const RunData* run = RunData::GetInstance();

    // 見出しとこのページで集めた数
    const std::wstring title = bossPage_ ? L"合体図鑑  ボスの武器どうし" : L"合体図鑑";
    font.DrawStringW(title, kTitlePosition.x, kTitlePosition.y, kTitleScale, Theme().accent);
    const float titleWidth = FontRenderer::MeasureStringW(title, kTitleScale).x;
    const std::wstring countText = std::to_wstring(run->FusionCount(bossPage_)) + L" / " + std::to_wstring(count * count);
    font.DrawStringW(countText, kTitlePosition.x + titleWidth + kCountGap, kTitlePosition.y, kCountScale, Theme().textDim);

    // 列（素材）と行（土台）の武器の名前、選んでいる行と列は色を変える
    font.DrawStringW(L"土台＼素材", kRowLabelX, kCornerLabelY, kAxisScale, Theme().text);
    for (int i = 0; i < count; ++i) {
        const std::wstring name = WeaponTypeLabel(list[i].type);
        const float columnX = kGridOrigin.x + kCellSize.x * static_cast<float>(i);
        font.DrawStringW(name, columnX, kColumnLabelY, kAxisScale, i == cursorColumn_ ? Theme().accent : Theme().text);
        const float rowY = kGridOrigin.y + kCellSize.y * static_cast<float>(i) + kAxisOffsetY;
        font.DrawStringW(name, kRowLabelX, rowY, kAxisScale, i == cursorRow_ ? Theme().accent : Theme().text);
    }

    // マス: 作った組み合わせは素材の色の ●、作っていない組み合わせは ？
    for (int row = 0; row < count; ++row) {
        for (int column = 0; column < count; ++column) {
            const float x = kGridOrigin.x + kCellSize.x * static_cast<float>(column);
            const float y = kGridOrigin.y + kCellSize.y * static_cast<float>(row);
            const bool selected = row == cursorRow_ && column == cursorColumn_;
            font.DrawPanel(x + kCellPadding, y + kCellPadding, kCellSize.x - kCellPadding * 2.0f, kCellSize.y - kCellPadding * 2.0f,
                selected ? Theme().panelSelected : Theme().panel);
            const bool known = run->HasFusion(static_cast<int>(list[row].type), static_cast<int>(list[column].type), bossPage_);
            const float* c = list[column].effectColor;
            const Vector4 knownColor = { c[0] + (1.0f - c[0]) * kKnownMarkWhiteMix, c[1] + (1.0f - c[1]) * kKnownMarkWhiteMix,
                c[2] + (1.0f - c[2]) * kKnownMarkWhiteMix, 1.0f };
            font.DrawStringW(known ? L"●" : L"？", x + kMarkOffsetX, y + kMarkOffsetY, kMarkScale, known ? knownColor : Theme().textDim);
        }
    }

    // 右の見本の欄、作った組み合わせなら DrawPreview() がこの上にモデルを重ね、まだなら ？ を出す
    previewPos_ = kPreviewPosition;
    previewSize_ = kPreviewSize;
    font.DrawPanel(previewPos_.x, previewPos_.y, previewSize_.x, previewSize_.y, Theme().panel);
    if (!IsSelectedKnown()) {
        const Vector2 markSize = FontRenderer::MeasureStringW(L"？", kPreviewMarkScale);
        font.DrawStringW(L"？", previewPos_.x + (previewSize_.x - markSize.x) * kCenterRatio,
            previewPos_.y + (previewSize_.y - markSize.y) * kCenterRatio, kPreviewMarkScale, Theme().textDim);
    }

    // 選んでいるマスの中身と操作の案内
    font.DrawStringW(DetailText(), kDetailPosition.x, kDetailPosition.y, kDetailScale, Theme().text);
    const std::wstring hint = bossPage_ ? L"{Move}: マスを選ぶ   決定: ふつうの合体のページへ   戻る: 閉じる"
                                        : L"{Move}: マスを選ぶ   決定: ボスの武器どうしのページへ   戻る: 閉じる";
    // 下の地面や景色が明るくても読めるよう板に載せる
    uiDraw::Label(font, input != nullptr ? input->ExpandPrompts(hint) : hint, kHintPosition.x, kHintPosition.y, kHintScale, Theme().text);
}

/** @brief 土台の柄頭に素材を逆向きに付けた1本を、欄だけを写すカメラで回して描く */
void FusionBookView::DrawPreview(const CommandPreviewRenderer& renderer) {
    const bool inRange = cursorRow_ < static_cast<int>(previewBases_.size()) && cursorColumn_ < static_cast<int>(previewPartners_.size());
    if (!renderer.IsReady() || !inRange || !IsSelectedKnown() || previewSize_.x <= 0.0f || previewSize_.y <= 0.0f) {
        return;
    }
    PreviewModel& base = previewBases_[cursorRow_];
    PreviewModel& partner = previewPartners_[cursorColumn_];
    if (!base.object || !partner.object) {
        return;
    }
    ID3D12GraphicsCommandList* commandList = renderer.dxCommon->GetCommandList();
    BeginPreviewArea(renderer, previewPos_, previewSize_);

    // 武器を原点に置き、真正面から写す
    previewCamera_->SetFovY(kPreviewFovY);
    previewCamera_->SetAspectRatio(previewSize_.x / previewSize_.y);
    previewCamera_->SetRotate({ 0.0f, 0.0f, 0.0f });
    previewCamera_->SetTranslate({ 0.0f, kPreviewCenterY, -kPreviewCameraDistance });

    // 共通カメラを一時的に見本のカメラへ差し替えて行列を作り、描いたら元に戻す
    engine::graphics::Camera* const sceneCamera = engine::graphics::Object3d::GetCommonCamera();
    engine::graphics::Object3d::SetCommonCamera(previewCamera_.get());

    // 土台は武器欄のアイコンと同じ大きさにそろえ、素材は土台のモデルの空間で X 軸に半回転して刃を下へ向ける
    const Vector3 baseScales = { base.scale, base.scale, base.scale };
    const Vector3 baseRotation = { kPreviewTilt, base.baseYaw + previewSpin_, 0.0f };
    const Matrix4x4 baseWorld = MakeAffineMatrix(baseScales, baseRotation, { 0.0f, 0.0f, 0.0f });
    const float partnerScale = partner.scale / base.scale * kFusedPartnerScale;
    const Vector3 partnerScales = { partnerScale, partnerScale, partnerScale };
    const Vector3 partnerRotation = { gameConstants::kPi, partner.baseYaw - base.baseYaw, 0.0f };
    const Matrix4x4 partnerLocal = MakeAffineMatrix(partnerScales, partnerRotation, { 0.0f, 0.0f, 0.0f });
    base.object->SetLocalMatrix(baseWorld);
    base.object->Update();
    partner.object->SetLocalMatrix(Multiply(partnerLocal, baseWorld));
    partner.object->Update();

    renderer.modelCommon->CommonDrawSettings();
    renderer.objectCommon->SetDefaultLight(commandList);
    renderer.shadowManager->SetShadowMap(commandList, renderer.srvManager);
    base.object->Draw();
    partner.object->Draw();

    engine::graphics::Object3d::SetCommonCamera(sceneCamera);
    // 描画先は渡された描画先の全画面へ戻す
    engine::graphics::SetupSceneRenderTarget(renderer.dxCommon, renderer.rtv);
}

} // namespace engine::game
