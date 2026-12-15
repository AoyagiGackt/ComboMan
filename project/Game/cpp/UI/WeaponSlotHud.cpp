/**
 * @file WeaponSlotHud.cpp
 * @brief 武器枠と所持武器アイコンのHUD表示（WeaponSlotHud）の実装
 */
#include "WeaponSlotHud.h"
#include "EngineContext.h"
#include "Camera.h"
#include "DirectXCommon.h"
#include "FontRenderer.h"
#include "GameConstants.h"
#include "Input.h"
#include "ModelManager.h"
#include "SceneShared.h"
#include "SpriteCommon.h"
#include "UILayout.h"
#include "UiTheme.h"
#include "WeaponManager.h"
#include <algorithm>
#include <cmath>
#include <vector>
using namespace engine::graphics;
namespace engine::game {
namespace {
// 枠の配置（画面左下から横に並べる）
constexpr const char* kLayoutName = "hud"; // 全シーン共通のHUDレイアウト（Resources/Config/UI/hud.json）
constexpr Vector2 kSlotsPosition = { 24.0f, 630.0f }; // 一番左の枠の左上
constexpr float kSlotPitch = 66.0f; // 隣の枠までの間隔
constexpr float kBossSlotGap = 24.0f; // ふつうの枠の列とボスの枠の間の余白
constexpr float kIconInset = 6.0f; // 枠の内側に色アイコンを置く余白
constexpr float kSelectorBorder = 4.0f; // 選んでいる枠の外へはみ出させる光る縁の太さ
constexpr float kSelectorPulseMin = 0.55f; // 光る縁が脈打つ時の一番薄い不透明度

// アイコンの色（枠と文字の色はUiTheme: 枠=板、選んでいる枠=選んでいる板、光る縁=強調の色）
constexpr Vector4 kEmptyIconColor = { 0.2f, 0.2f, 0.2f, 0.35f };
constexpr Vector4 kHiddenColor = { 0.0f, 0.0f, 0.0f, 0.0f };
constexpr float kFrameAlpha = 0.85f;
constexpr float kUnlockedIconAlpha = 0.95f;

// 選択中の枠の明滅と入手時のフラッシュ
constexpr float kPulseBase = 0.7f;
constexpr float kPulseAmplitude = 0.3f;
constexpr float kPulseSpeed = 6.0f;
constexpr float kFrameFlashGain = 0.5f; // 入手した直後に枠を金色へ寄せる強さ

// 3Dモデルアイコン（カメラ手前のワールド座標に置く）
constexpr float kIconDepth = 6.0f; // カメラからの距離
constexpr float kDepthScale = kIconDepth / -gameConstants::kCameraDistanceZ; // 画面端までの見かけの広さをこの距離に合わせる比率
constexpr float kIconTilt = 0.3f;
constexpr float kIconSwingSpeed = 0.8f;
constexpr float kIconSwingAmplitude = 0.35f;
constexpr float kModelActiveBrightness = 0.9f;
constexpr float kModelActivePulseGain = 0.1f;
constexpr float kModelIdleBrightness = 0.6f;
constexpr float kModelFlashGain = 0.4f;

// 色アイコン（モデルがない武器）
constexpr float kColorActiveBase = 0.7f;
constexpr float kColorActivePulseGain = 0.3f;
constexpr float kColorIdle = 0.5f;
constexpr float kColorFlashGain = 0.5f;
constexpr float kLockedBrightness = 0.2f;
constexpr float kLockedFlashGain = 0.6f;
constexpr float kLockedAlpha = 0.35f;
constexpr float kLockedAlphaFlashGain = 0.3f;

// 文字
constexpr Vector2 kLockedMarkOffset = { 22.0f, 16.0f };
constexpr float kLockedMarkScale = 1.6f;
constexpr Vector2 kSlotNumberOffset = { 4.0f, 3.0f };
constexpr float kSlotNumberScale = 0.9f;
constexpr float kWeaponNameOffsetY = 60.0f; // 枠の上端から枠の下に出す武器の名前までの高さ
constexpr float kWeaponNameScale = 0.85f;
constexpr float kWeaponNamePadding = 3.0f; // 板の文字のまわりの余白
constexpr float kWeaponNameSideGap = 4.0f; // 隣の枠の名前の板との間に空ける幅
constexpr float kWeaponNameLineGap = 1.0f; // 名前を2行に分けた時の行と行の間
constexpr float kWeaponNameBottomMargin = 2.0f; // 名前の板の下端と画面の下端の間
constexpr float kCenterFactor = 0.5f; // 枠の中央にそろえる

// 合体している枠（相棒の色で枠が脈打って光り、枠の下の内側に耐久のバーを出す）
constexpr float kFusedIconShrink = 0.6f; // 合体している時は2本ぶんの長さになるので、枠に収まるよう小さくする
constexpr float kFusedPartnerScale = 0.8f; // 素材の武器を土台に対してどれだけの大きさで付けるか
constexpr float kFusionGlowBase = 0.35f; // 枠へ混ぜる相棒の色の基本の強さ
constexpr float kFusionGlowPulse = 0.25f; // 脈打つ幅
constexpr float kFusionGlowSpeed = 4.0f; // 脈打つ速さ
constexpr float kDurabilityBarHeight = 6.0f; // 耐久のバーの太さ
constexpr float kDurabilityBarInset = 3.0f; // 枠の端からバーまでの余白
constexpr float kDurabilityLowRatio = 0.3f; // これより少なくなったら赤く点滅させる
constexpr float kDurabilityBlinkSpeed = 14.0f; // 残りが少ない時の点滅の速さ
constexpr float kDurabilityBlinkMinAlpha = 0.35f; // 点滅で一番薄くなった時の不透明度

/** @brief 枠ごとの切り替えの入力の名前（Inputの{Slot1}〜{Slot4}、4つ目はボスの枠） */
constexpr const wchar_t* kSlotPrompts[] = { L"{Slot1}", L"{Slot2}", L"{Slot3}", L"{Slot4}" };
}

/** @brief 武器スロットのスプライトとアイコンを用意する */
void WeaponSlotHud::Initialize(const HudServices& services) {
    sprites_ = &services.sprites;
    models_ = &services.models;
    graphics_ = &services.graphics;
    weapons_ = &services.weapons;
    InitializeFrames();
    const auto assets = sceneShared::LoadWeaponIconAssets("Resources/Config/weapon_icons.json");
    const auto& list = weapons_->GetList();
    // 枠ごとに、武器の数だけモデルのアイコンと、合体の素材として付ける分を作っておく
    // （ゲーム中に作ると描画中の資源を消す恐れがあるため、ここで全部作る）
    auto createIcon = [this](ModelIcon& icon, const sceneShared::WeaponIconAsset& asset) {
        icon.scale = asset.scale;
        icon.baseYaw = asset.baseYaw;
        icon.object = std::make_unique<Object3d>();
        icon.object->Initialize(models_);
        icon.object->SetModel(engine::Services().models->GetOrLoad(models_, asset.modelPath, asset.texturePath));
        icon.object->SetEnableLighting(true);
    };
    for (int slot = 0; slot <= kSlotCount; ++slot) {
        modelIcons_[slot].resize(list.size());
        partnerIcons_[slot].resize(list.size());
        for (size_t i = 0; i < list.size(); ++i) {
            for (const auto& asset : assets) {
                if (asset.type != list[i].type) {
                    continue;
                }
                createIcon(modelIcons_[slot][i], asset);
                createIcon(partnerIcons_[slot][i], asset);
                break;
            }
        }
    }
}
/** @brief 武器スロットの枠のスプライトを用意する */
void WeaponSlotHud::InitializeFrames() {
    auto create = [&](Vector2 position, Vector2 size) {
        auto sprite = std::make_unique<Sprite>();
        sprite->Initialize(sprites_, "Resources/white.png");
        sprite->SetPosition(position);
        sprite->SetSize(size);
        return sprite;
    };
    const float iconSize = kSlotSize - kIconInset * 2.0f;
    for (auto& slot : slots_) {
        slot.frame = create({}, { kSlotSize, kSlotSize });
        slot.frame->SetColor(Theme().panel);
        slot.icon = create({}, { iconSize, iconSize });
        slot.icon->SetColor(kEmptyIconColor);
        // 合体の耐久のバーは最初に作っておき、合体している間だけ描く（ゲーム中に作ったり消したりしない）
        slot.durabilityBack = create({}, { iconSize, kDurabilityBarHeight });
        slot.durabilityBack->SetColor(Theme().gaugeBack);
        slot.durabilityFill = create({}, { iconSize, kDurabilityBarHeight });
    }
    const float selectorSize = kSlotSize + kSelectorBorder * 2.0f; // 左右（上下）両側へはみ出させる
    selector_ = create({}, { selectorSize, selectorSize });
    selector_->SetColor(Theme().accent);
    ApplyLayout();
}
/** @brief UILayoutから枠の位置・間隔を読み、枠とアイコンを並べ直す（エディタで動かした結果を毎フレーム反映する） */
void WeaponSlotHud::ApplyLayout() {
    // 表示位置・大きさ・色はUIレイアウトから読む（F2で動かせる）
    UILayout& layout = UILayout::Get(kLayoutName);
    const float size = layout.Float("weapon_slots.size", kSlotSize);
    const float iconInset = layout.Float("weapon_slots.icon_inset", kIconInset);
    const Vector2 origin = layout.Pos("weapon_slots.pos", kSlotsPosition);
    const float pitch = layout.Float("weapon_slots.pitch", kSlotPitch);
    const float bossGap = layout.Float("weapon_slots.boss_gap", kBossSlotGap);
    const float selectorBorder = layout.Float("weapon_slots.selector_border", kSelectorBorder);
    // 近接スロットを横に並べ枠の内側にアイコンを置く
    for (int i = 0; i <= kSlotCount; ++i) {
        auto& slot = slots_[i];
        slot.position = { origin.x + i * pitch + (i == kSlotCount ? bossGap : 0.0f), origin.y };
        slot.frame->SetPosition(slot.position);
        slot.frame->SetSize({ size, size });
        slot.frame->Update();
        slot.icon->SetPosition({ slot.position.x + iconInset, slot.position.y + iconInset });
        const float iconSize = size - iconInset * 2.0f; // 左右（上下）両側の余白を引く
        slot.icon->SetSize({ iconSize, iconSize });
        slot.icon->Update();
    }
    // 光る縁は選んでいる枠の後ろへ、枠より一回り大きく敷く
    // 選んでいる枠が無い時や、出ていないボスの枠を指している時は描かない（置き直さないまま描くと作った時の画面の左上に出てしまう）
    const int selected = weapons_->GetSelectedSlot();
    selectorVisible_ = selected >= 0 && selected <= kSlotCount
        && (selected != WeaponManager::kBossSlot || weapons_->HasBossWeapon());
    if (selectorVisible_) {
        const Vector2& framePosition = slots_[selected].position;
        selector_->SetPosition({ framePosition.x - selectorBorder, framePosition.y - selectorBorder });
        selector_->SetSize({ size + selectorBorder * 2.0f, size + selectorBorder * 2.0f });
    }
}
/** @brief 指定したスロットに表示できるモデルのアイコンがあるかを返す */
bool WeaponSlotHud::HasModelIcon(int slotIndex, int weaponIndex) const {
    return slotIndex >= 0 && slotIndex <= kSlotCount
        && weaponIndex >= 0 && weaponIndex < static_cast<int>(modelIcons_[slotIndex].size())
        && modelIcons_[slotIndex][weaponIndex].object;
}
/** @brief 武器を手に入れた知らせを受けたら枠を光らせる */
void WeaponSlotHud::Notify(HudEvent event) {
    if (event == HudEvent::kWeaponAcquired) {
        flashRemaining_ = kFlashDuration;
    }
}
/** @brief 枠の状態に合った見せ方でアイコンを出す */
void WeaponSlotHud::ShowIcon(Slot& slot, const SlotIconState& state) {
    // 上の行から順に見て、最初に当てはまった見せ方で出す（最後の行は必ず当てはまる）
    /** @brief アイコンの表示方法と適用条件 */
    struct IconStyle {
        bool (*applies)(const WeaponSlotHud&, const SlotIconState&);
        void (WeaponSlotHud::*show)(Slot&, const SlotIconState&);
    };
    static constexpr IconStyle kIconStyles[] = {
        // 手に入れた武器で3Dモデルのアイコンがあればモデルで出す（ボスの枠も同じ）
        {
            [](const WeaponSlotHud& hud, const SlotIconState& s) {
                return s.unlocked && hud.HasModelIcon(s.slotIndex, s.weaponIndex);
            }, &WeaponSlotHud::ShowModelIcon
        },
        // モデルが無くても解放済みなら武器の色で出す
        {
            [](const WeaponSlotHud&, const SlotIconState& s) {
                return s.unlocked;
            }, &WeaponSlotHud::ShowColorIcon
        },
        // どれにも当てはまらなければ鍵のアイコン
        {
            [](const WeaponSlotHud&, const SlotIconState&) {
                return true;
            }, &WeaponSlotHud::ShowLockedIcon
        },
    };
    for (const IconStyle& style : kIconStyles) {
        if (style.applies(*this, state)) {
            (this->*style.show)(slot, state);
            break;
        }
    }
}

/** @brief 武器スロットの表示を今の装備に合わせて更新する */
void WeaponSlotHud::Update(const HudFrame& frame) {
    // 枠の明るさの調整値を読み、位置を当て直してから点滅の時間を進める
    UILayout& layout = UILayout::Get(kLayoutName);
    const UiTheme& theme = Theme();
    const float frameFlashGain = layout.Float("weapon_slots.frame_flash_gain", kFrameFlashGain);
    const float frameAlpha = layout.Float("weapon_slots.frame_alpha", kFrameAlpha);
    ApplyLayout();
    // 武器を切り替えた直後の光は残り時間を減らして0で止める
    pulseTime_ += frame.deltaSeconds;
    flashRemaining_ = (std::max)(0.0f, flashRemaining_ - frame.deltaSeconds);
    // 光の強さは残り時間の割合、脈打ちは時間のsinで上下させる
    const float flash = flashRemaining_ / kFlashDuration;
    const float pulse = kPulseBase + kPulseAmplitude * std::sin(pulseTime_ * kPulseSpeed);
    // 武器の一覧と3Dアイコンを向けるためのカメラ位置
    const auto& list = weapons_->GetList();
    const auto& cam = frame.camera.GetTranslate();
    // 選択中のスロットの枠は選んでいる板の色で脈打たせる
    for (int i = 0; i <= kSlotCount; ++i) {
        if (i == WeaponManager::kBossSlot && !weapons_->HasBossWeapon()) {
            continue;
        }
        auto& slot = slots_[i];
        const bool active = i == weapons_->GetSelectedSlot();
        // ふだんは板の色、選択中は選んでいる板の色へ脈打ちで寄せ、入手した直後は金色へ寄せる
        Vector4 frameColor = active ? uiDraw::Mix(theme.panel, theme.panelSelected, pulse) : theme.panel;
        frameColor = uiDraw::Mix(frameColor, theme.accent, flash * frameFlashGain);
        frameColor.w = frameAlpha;
        slot.frame->SetColor(frameColor);
        UpdateFusionDisplay(slot, i);
        slot.frame->Update();
        // アイコンの見せ方を決めるための、このスロットの状態をまとめる
        const int index = weapons_->GetSlotWeaponIndex(i);
        const SlotIconState state = {
            .slotIndex = i,
            .weaponIndex = index,
            .active = active,
            .unlocked = index >= 0 && index < static_cast<int>(list.size()) && (i == WeaponManager::kBossSlot || weapons_->IsUnlocked(index)),
            .pulse = pulse,
            .flash = flash,
            .partnerIndex = weapons_->GetFusedWeaponIndex(i),
            .cameraPosition = cam,
            .cameraRotation = frame.camera.GetRotate(),
        };
        slot.modelIcon = -1;
        slot.partnerIcon = -1;
        ShowIcon(slot, state);
        slot.icon->Update();
    }
    // 選んでいる枠の光る縁は脈打たせて、どれを持っているか一目で分かるようにする
    Vector4 selectorColor = theme.accent;
    selectorColor.w = kSelectorPulseMin + (1.0f - kSelectorPulseMin) * pulse;
    selector_->SetColor(selectorColor);
    selector_->Update();
}
/** @brief 合体している枠の枠を相棒の色で光らせ、耐久のバーを残りに合わせて伸ばす */
void WeaponSlotHud::UpdateFusionDisplay(Slot& slot, int slotIndex) {
    const int partner = weapons_->GetFusedWeaponIndex(slotIndex);
    slot.fused = partner >= 0;
    if (!slot.fused) {
        return;
    }
    UILayout& layout = UILayout::Get(kLayoutName);
    const float size = layout.Float("weapon_slots.size", kSlotSize);
    const float barHeight = layout.Float("weapon_slots.durability_bar_height", kDurabilityBarHeight);
    // 枠の色に相棒の色を脈打たせながら混ぜる
    const float* partnerColor = weapons_->GetList()[partner].effectColor;
    const float glow = kFusionGlowBase + kFusionGlowPulse * std::sin(pulseTime_ * kFusionGlowSpeed);
    const Vector4 frameColor = slot.frame->GetColor();
    slot.frame->SetColor({ frameColor.x + (partnerColor[0] - frameColor.x) * glow, frameColor.y + (partnerColor[1] - frameColor.y) * glow,
        frameColor.z + (partnerColor[2] - frameColor.z) * glow, frameColor.w });
    // ボスの枠には耐久のバーを表示しない
    if (slotIndex == WeaponManager::kBossSlot) {
        return;
    }
    // 耐久のバーは枠の下の内側に置き、残りの割合だけ伸ばす（少なくなったら赤く点滅）
    const float ratio = weapons_->GetFusionDurabilityRatio(slotIndex);
    const float width = size - kDurabilityBarInset * 2.0f;
    const Vector2 barPosition = { slot.position.x + kDurabilityBarInset, slot.position.y + size - kDurabilityBarInset - barHeight };
    slot.durabilityBack->SetPosition(barPosition);
    slot.durabilityBack->SetSize({ width, barHeight });
    slot.durabilityBack->Update();
    Vector4 fillColor = { partnerColor[0], partnerColor[1], partnerColor[2], 1.0f };
    if (ratio < kDurabilityLowRatio) {
        fillColor = Theme().danger;
        const float wave = (1.0f + std::sin(pulseTime_ * kDurabilityBlinkSpeed)) * kCenterFactor;
        fillColor.w = kDurabilityBlinkMinAlpha + (1.0f - kDurabilityBlinkMinAlpha) * wave;
    }
    slot.durabilityFill->SetPosition(barPosition);
    slot.durabilityFill->SetSize({ width * ratio, barHeight });
    slot.durabilityFill->SetColor(fillColor);
    slot.durabilityFill->Update();
}

/** @brief 武器の3Dモデルを枠の位置に浮かべる */
void WeaponSlotHud::ShowModelIcon(Slot& slot, const SlotIconState& state) {
    UILayout& layout = UILayout::Get(kLayoutName);
    const float size = layout.Float("weapon_slots.size", kSlotSize);
    const float modelActiveBrightness = layout.Float("weapon_slots.model_active_brightness", kModelActiveBrightness);
    const float modelActivePulseGain = layout.Float("weapon_slots.model_active_pulse_gain", kModelActivePulseGain);
    const float modelIdleBrightness = layout.Float("weapon_slots.model_idle_brightness", kModelIdleBrightness);
    const float modelFlashGain = layout.Float("weapon_slots.model_flash_gain", kModelFlashGain);
    slot.icon->SetColor(kHiddenColor);
    auto& icon = modelIcons_[state.slotIndex][state.weaponIndex];
    slot.modelIcon = state.weaponIndex;
    // 枠の中心の画面座標を、カメラから見た手前の奥行きの位置へ写す（カメラが回っていても画面の枠の前に来るよう、カメラの向きで回す）
    const float sx = slot.position.x + size * 0.5f;
    const float sy = slot.position.y + size * 0.5f;
    const Vector3 iconOffset = {
        (sx - gameConstants::kScreenCenterX) / gameConstants::kScreenCenterX * gameConstants::kCameraHalfW * kDepthScale,
        -(sy - gameConstants::kScreenCenterY) / gameConstants::kScreenCenterY * gameConstants::kCameraHalfH * kDepthScale,
        kIconDepth };
    const Vector3 iconRotation = { kIconTilt, icon.baseYaw + std::sin(pulseTime_ * kIconSwingSpeed) * kIconSwingAmplitude, 0.0f };
    const Vector3 unitScale = { 1.0f, 1.0f, 1.0f };
    const Matrix4x4 cameraWorld = MakeAffineMatrix(unitScale, state.cameraRotation, state.cameraPosition);
    // 合体している時は、手に持つ武器と同じく素材の武器を柄頭から逆向きに付け、2本ぶんが枠に収まるよう縮める
    std::vector<ModelIcon>& partners = partnerIcons_[state.slotIndex];
    const bool fused = state.partnerIndex >= 0 && state.partnerIndex < static_cast<int>(partners.size()) && partners[state.partnerIndex].object;
    const float scale = icon.scale * kDepthScale * (fused ? kFusedIconShrink : 1.0f);
    const Vector3 iconScales = { scale, scale, scale };
    const Matrix4x4 baseWorld = Multiply(MakeAffineMatrix(iconScales, iconRotation, iconOffset), cameraWorld);
    icon.object->SetLocalMatrix(baseWorld);
    const float b = (state.active ? (modelActiveBrightness + state.pulse * modelActivePulseGain) : modelIdleBrightness) + state.flash * modelFlashGain;
    icon.object->SetColor({ b, b, b, 1.0f });
    icon.object->Update();
    if (fused) {
        ModelIcon& partner = partners[state.partnerIndex];
        // 土台のモデルの空間で、X軸で半回転して刃を下へ向ける（向きの補正は素材と土台の差だけ足す）
        const float partnerScale = partner.scale / icon.scale * kFusedPartnerScale;
        const Vector3 partnerScales = { partnerScale, partnerScale, partnerScale };
        const Vector3 partnerRotation = { gameConstants::kPi, partner.baseYaw - icon.baseYaw, 0.0f };
        const Vector3 partnerOffset = { 0.0f, 0.0f, 0.0f };
        const Matrix4x4 local = MakeAffineMatrix(partnerScales, partnerRotation, partnerOffset);
        partner.object->SetLocalMatrix(Multiply(local, baseWorld));
        partner.object->SetColor({ b, b, b, 1.0f });
        partner.object->Update();
        slot.partnerIcon = state.partnerIndex;
    }
}

/** @brief 武器の色で塗ったアイコンを出す */
void WeaponSlotHud::ShowColorIcon(Slot& slot, const SlotIconState& state) {
    UILayout& layout = UILayout::Get(kLayoutName);
    const float colorActiveBrightness = layout.Float("weapon_slots.color_active_brightness", kColorActiveBase);
    const float colorActivePulseGain = layout.Float("weapon_slots.color_active_pulse_gain", kColorActivePulseGain);
    const float colorIdleBrightness = layout.Float("weapon_slots.color_idle_brightness", kColorIdle);
    const float colorFlashGain = layout.Float("weapon_slots.color_flash_gain", kColorFlashGain);
    const float unlockedIconAlpha = layout.Float("weapon_slots.unlocked_icon_alpha", kUnlockedIconAlpha);
    const float m = (state.active ? (colorActiveBrightness + state.pulse * colorActivePulseGain) : colorIdleBrightness) + state.flash * colorFlashGain;
    const float* c = weapons_->GetList()[state.weaponIndex].styleColor;
    slot.icon->SetColor({ c[0] * m, c[1] * m, c[2] * m, unlockedIconAlpha });
}

/** @brief まだ手に入れていない枠を暗く出す */
void WeaponSlotHud::ShowLockedIcon(Slot& slot, const SlotIconState& state) {
    UILayout& layout = UILayout::Get(kLayoutName);
    const float lockedBrightness = layout.Float("weapon_slots.locked_brightness", kLockedBrightness);
    const float lockedFlashGain = layout.Float("weapon_slots.locked_flash_gain", kLockedFlashGain);
    const float lockedAlpha = layout.Float("weapon_slots.locked_alpha", kLockedAlpha);
    const float lockedAlphaFlashGain = layout.Float("weapon_slots.locked_alpha_flash_gain", kLockedAlphaFlashGain);
    const float b = lockedBrightness + state.flash * lockedFlashGain;
    slot.icon->SetColor({ b, b, b, lockedAlpha + state.flash * lockedAlphaFlashGain });
}

namespace {
/** @brief 枠の下に出す名前の見せ方 */
struct NameStyle {
    float slotSize; ///< 枠の一辺
    float offsetY; ///< 枠の左上から文字までの高さ
    float scale; ///< 文字の大きさ
    float maxWidth; ///< 1行に使える幅
    Vector4 panelColor; ///< 後ろの板の色
};

/** @brief 枠の下に文字の行を中央そろえで出す */
void DrawNameLines(FontRenderer& font, const std::vector<std::wstring>& lines, const Vector2& framePosition, const Vector4& color, const NameStyle& style) {
    const auto fitScale = [&](const std::wstring& text) {
        const float width = FontRenderer::MeasureStringW(text, style.scale).x;
        return width > style.maxWidth ? style.scale * style.maxWidth / width : style.scale;
    };
    float blockWidth = 0.0f;
    float blockHeight = 0.0f;
    for (const std::wstring& line : lines) {
        const Vector2 lineSize = FontRenderer::MeasureStringW(line, fitScale(line));
        blockWidth = (std::max)(blockWidth, lineSize.x);
        blockHeight += lineSize.y + (blockHeight > 0.0f ? kWeaponNameLineGap : 0.0f);
    }
    // 2行にして画面の下からはみ出す時は、はみ出す分だけ上へ寄せる
    const float lowestTop = gameConstants::kScreenHeight - kWeaponNameBottomMargin - kWeaponNamePadding - blockHeight;
    float y = (std::min)(framePosition.y + style.offsetY, lowestTop);
    const float centerX = framePosition.x + style.slotSize * kCenterFactor;
    // 後ろに暗い板を敷いて、明るい床の上でも読めるようにする
    font.DrawPanel(centerX - blockWidth * kCenterFactor - kWeaponNamePadding, y - kWeaponNamePadding,
        blockWidth + kWeaponNamePadding * 2.0f, blockHeight + kWeaponNamePadding * 2.0f, style.panelColor);
    for (const std::wstring& line : lines) {
        const float lineScale = fitScale(line);
        const Vector2 lineSize = FontRenderer::MeasureStringW(line, lineScale);
        uiDraw::ShadowText(font, line, centerX - lineSize.x * kCenterFactor, y, lineScale, color);
        y += lineSize.y + kWeaponNameLineGap;
    }
}
} // namespace

/** @brief 武器スロットの文字を描画予約する */
void WeaponSlotHud::QueueText(FontRenderer& font) const {
    UILayout& layout = UILayout::Get(kLayoutName);
    const Vector2 lockedMarkOffset = layout.Vec2("weapon_slots.locked_mark_offset", kLockedMarkOffset);
    const float lockedMarkScale = layout.Float("weapon_slots.locked_mark_scale", kLockedMarkScale);
    const UiTheme& theme = Theme();
    const Vector4 lockedMarkColor = layout.Color("weapon_slots.locked_mark_color", theme.textDim);
    const Vector2 numberOffset = layout.Vec2("weapon_slots.number_offset", kSlotNumberOffset);
    const float numberScale = layout.Float("weapon_slots.number_scale", kSlotNumberScale);
    const Vector4 numberColor = layout.Color("weapon_slots.number_color", theme.text);
    const float size = layout.Float("weapon_slots.size", kSlotSize);
    const float nameOffsetY = layout.Float("weapon_slots.name_offset_y", kWeaponNameOffsetY);
    const float nameScale = layout.Float("weapon_slots.name_scale", kWeaponNameScale);
    const Vector4 nameColor = layout.Color("weapon_slots.name_color", theme.text);
    const Vector4 activeNameColor = layout.Color("weapon_slots.active_name_color", theme.accent);
    const Input* input = Input::GetCurrent();
    const auto& list = weapons_->GetList();
    // 枠の下に文字を中央そろえで出す
    const Vector4 namePanelColor = layout.Color("weapon_slots.name_panel_color", theme.panel);
    // 名前の板は隣の枠の名前の板と重ならない幅に収める（収まらない行は文字を小さくする）
    const float pitch = layout.Float("weapon_slots.pitch", kSlotPitch);
    const float maxNameWidth = pitch - kWeaponNameSideGap - kWeaponNamePadding * 2.0f;
    const NameStyle nameStyle { size, nameOffsetY, nameScale, maxNameWidth, namePanelColor };
    const auto drawLinesBelow = [&](const std::vector<std::wstring>& lines, const Vector2& framePosition, const Vector4& color) {
        DrawNameLines(font, lines, framePosition, color, nameStyle);
    };
    const auto drawBelow = [&](const std::wstring& text, const Vector2& framePosition, const Vector4& color) {
        drawLinesBelow({ text }, framePosition, color);
    };
    for (int i = 0; i <= kSlotCount; ++i) {
        if (i == WeaponManager::kBossSlot && !weapons_->HasBossWeapon()) {
            continue;
        }
        const int index = weapons_->GetSlotWeaponIndex(i);
        const bool unlocked = index >= 0 && index < static_cast<int>(list.size()) && (i == WeaponManager::kBossSlot || weapons_->IsUnlocked(index));
        if (!unlocked) {
            uiDraw::ShadowText(font, L"?", slots_[i].position.x + lockedMarkOffset.x, slots_[i].position.y + lockedMarkOffset.y,
                lockedMarkScale, lockedMarkColor);
        } else {
            // 何の武器かが分かるように、枠の下に種類の名前を出す（持っている枠は明るく）
            const bool active = i == weapons_->GetSelectedSlot();
            // 合体している枠は 剣＋槌 のように相棒の名前も並べる
            const int partner = weapons_->GetFusedWeaponIndex(i);
            const std::wstring baseLabel = std::wstring(i == WeaponManager::kBossSlot ? L"★" : L"") + WeaponTypeLabel(list[index].type);
            const Vector4 labelColor = active ? activeNameColor : nameColor;
            if (partner < 0) {
                drawBelow(baseLabel, slots_[i].position, labelColor);
            } else {
                // 1行で隣の枠まで届く長さなら、土台と ＋素材 の2行に分ける
                const std::wstring partnerLabel = std::wstring(L"＋") + WeaponTypeLabel(list[partner].type);
                const std::wstring oneLine = baseLabel + partnerLabel;
                if (FontRenderer::MeasureStringW(oneLine, nameScale).x <= maxNameWidth) {
                    drawBelow(oneLine, slots_[i].position, labelColor);
                } else {
                    drawLinesBelow({ baseLabel, partnerLabel }, slots_[i].position, labelColor);
                }
            }
        }
        // 切り替えの入力は、最後に使った機器の表記で枠の左上に出す
        if (input != nullptr) {
            uiDraw::ShadowText(font, input->ExpandPrompts(kSlotPrompts[i]), slots_[i].position.x + numberOffset.x,
                slots_[i].position.y + numberOffset.y, numberScale, numberColor);
        }
    }
}
/** @brief 武器スロットを描画する */
void WeaponSlotHud::Draw() {
    if (selectorVisible_) {
        selector_->Draw();
    }
    for (int i = 0; i <= kSlotCount; ++i) {
        if (i != WeaponManager::kBossSlot || weapons_->HasBossWeapon()) {
            slots_[i].frame->Draw();
        }
    }
    models_->CommonDrawSettings();
    Object3d::RebindCommonLighting(graphics_->GetCommandList());
    for (int i = 0; i <= kSlotCount; ++i) {
        if (i == WeaponManager::kBossSlot && !weapons_->HasBossWeapon()) {
            continue;
        }
        const Slot& slot = slots_[i];
        if (slot.modelIcon < 0) {
            continue;
        }
        modelIcons_[i][slot.modelIcon].object->Draw();
        if (slot.partnerIcon >= 0) {
            partnerIcons_[i][slot.partnerIcon].object->Draw();
        }
    }
    sprites_->CommonDrawSettings();
    for (int i = 0; i <= kSlotCount; ++i) {
        if (i == WeaponManager::kBossSlot && !weapons_->HasBossWeapon()) {
            continue;
        }
        auto& slot = slots_[i];
        slot.icon->Draw();
        if (slot.fused && i != WeaponManager::kBossSlot) {
            slot.durabilityBack->Draw();
            slot.durabilityFill->Draw();
        }
    }
}
}
