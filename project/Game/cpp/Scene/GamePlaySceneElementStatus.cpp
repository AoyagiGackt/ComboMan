/**
 * @file GamePlaySceneElementStatus.cpp
 * @brief GamePlayScene のうち、武器の属性が敵に残る状態（燃焼・凍結など）、武器を手に入れた瞬間の演出、武器の合体と砕け、名前の表示
 */
#include "GamePlayScene.h"
#include "ScreenBanner.h"
#include "StyleMeter.h"
#include "UiTheme.h"
#include "TestCoverage.h"

#include "RunData.h"
#include "CombatTuning.h"
#include "CrashBreadcrumbs.h"
#include "ElementEffect.h"
#include "GameSettings.h"
#include "GameConstants.h"
#include "HitEffectLibrary.h"
#include "HudLayer.h"
#include "PauseMenu.h"
#include "UILayout.h"
#include "WeaponManager.h"
#include <algorithm>
#include <random>
using namespace engine::graphics;

namespace engine::game {
namespace {

// 合体した武器が砕けた時の演出
constexpr float kFusionBannerOffsetY = 80.0f; // 2行の区画案内の下に合体の知らせを出す
constexpr Vector3 kFusionBreakFlashTint = { 1.0f, 0.35f, 0.25f }; // 砕けた時の閃光の色
constexpr float kFusionBreakBurstStrength = 1.6f; // 破片と属性の弾けの大きさ

// 合体の主軸を選ぶ画面（画面の中央に見出し・左右の選択肢・操作の案内）
constexpr float kBossChoiceY = 300.0f; // 選択肢の高さ
constexpr float kBossChoiceTitleOffset = 70.0f; // 見出しを選択肢から上げる量
constexpr float kBossChoiceHelpOffset = 70.0f; // 操作の案内を選択肢から下げる量
constexpr float kBossChoiceOptionOffsetX = 200.0f; // 左右の選択肢を中央から離す量
constexpr float kBossChoiceTitleScale = 1.8f; // 見出しの大きさ
constexpr float kBossChoiceOptionScale = 1.5f; // 選択肢の大きさ
constexpr float kBossChoiceHelpScaleRatio = 0.7f; // 操作の案内の大きさ（選択肢に対する割合）
constexpr float kBossChoicePadding = 10.0f; // 文字の後ろの板の余白

// 状態の粒を出す間隔の下限（設定が0でも毎フレーム何度も出さないように）
constexpr float kMinStatusEmitInterval = 1.0f / 60.0f;
} // namespace

/** @brief 攻撃していない間に武器へ属性をまとわせるか（覚醒中か、スタイルランクが高い時に確率で） */
bool GamePlayScene::ShouldEmitIdleAura() {
    if (player_->IsAwakened()) {
        return true;
    }
    // ランクが高い時は毎フレームではなく確率で出し、覚醒中より控えめにまとわせる
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    if (styleRankHud_->GetRankIndex() < visuals.idleAuraMinRank) {
        return false;
    }
    std::uniform_real_distribution<float> chanceD(0.0f, 1.0f);
    return chanceD(rng_) < visuals.idleAuraRankChance;
}

/** @brief 当てた敵に属性の状態を付ける、同じ属性なら残り時間を延ばし、違う属性なら上書きする */
void GamePlayScene::ApplyElementStatus(EnemyEntity* enemy, const std::string& element, const Vector4& color) {
    if (enemy == nullptr || enemy->IsDefeated()) {
        return;
    }
    const IElementEffect* effect = IElementEffect::Find(element);
    if (effect == nullptr || effect->Status().duration <= 0.0f) {
        return;
    }
    const ElementStatusDef& def = effect->Status();
    EnemyElementStatus& status = enemy->ElementStatus();
    // 違う属性に替わった時だけ継続ダメージの間合いを数え直す（同じ属性を当て続けても継続ダメージが遅れないように）
    if (status.element != element || !status.IsActive()) {
        status.element = element;
        status.tickTimer = def.tickInterval;
        status.emitTimer = 0.0f;
    }
    status.color = color;
    status.remaining = def.duration;
    enemy->SetStatusSpeedScale(def.speedScale);
}

/** @brief 道中の敵への命中1回ぶんから、何で当てたかに合う属性の状態を付ける（効きが落ちた武器では付けない） */
void GamePlayScene::ApplyWeaponEnemyElementStatus(EnemyEntity& enemy, const WeaponEnemyHit& hit) {
    if (hit.fatigueMult < 1.0f) {
        return;
    }
    // 撃った弾は銃の属性、近接と固有技は手持ちの武器の属性
    const auto* wm = WeaponManager::GetInstance();
    if (hit.fired) {
        const RangedWeaponData& gun = wm->GetRanged();
        ApplyElementStatus(&enemy, gun.element, ColorFromArray(gun.effectColor));
        return;
    }
    if ((hit.melee || hit.skill) && wm->HasEquippedWeapon()) {
        const WeaponData& weapon = wm->GetCurrent();
        ApplyElementStatus(&enemy, weapon.element, ColorFromArray(weapon.effectColor));
    }
}

/** @brief ボスと道中の敵に残っている属性の状態を進める */
void GamePlayScene::UpdateElementStatuses(float dt) {
    if (enemy_ != nullptr) {
        UpdateElementStatus(*enemy_, dt);
    }
    for (WeaponEnemyEntry& entry : weaponEnemies_) {
        if (entry.enemy != nullptr) {
            UpdateElementStatus(*entry.enemy, dt);
        }
    }
}

/** @brief 敵1体の属性の状態を進める（倒れた・見えない敵は状態を消して歩く速さを戻す） */
void GamePlayScene::UpdateElementStatus(EnemyEntity& enemy, float dt) {
    EnemyElementStatus& status = enemy.ElementStatus();
    if (!status.IsActive()) {
        return;
    }
    const IElementEffect* effect = IElementEffect::Find(status.element);
    status.remaining -= dt;
    if (effect == nullptr || status.remaining <= 0.0f || enemy.IsDefeated() || !enemy.IsVisible()) {
        status = EnemyElementStatus {};
        enemy.SetStatusSpeedScale(1.0f);
        return;
    }
    const ElementStatusDef& def = effect->Status();
    // 継続ダメージ（間隔ごとに少しずつ、倒すのは攻撃が当たった時の流れに任せる）
    if (def.tickInterval > 0.0f) {
        status.tickTimer -= dt;
        while (status.tickTimer <= 0.0f) {
            status.tickTimer += def.tickInterval;
            enemy.TakeStatusDamage(def.tickDamage);
        }
    }
    // 体から状態の粒を出す（燃えている・凍っているなど）
    status.emitTimer -= dt;
    if (status.emitTimer <= 0.0f) {
        status.emitTimer = (std::max)(def.emitInterval, kMinStatusEmitInterval);
        effect->EmitStatus(ElementContext(), enemy.GetPosition(), status.color);
    }
}

/** @brief 武器を手に入れた瞬間に、胸の高さへ属性の粒を出す（武器名は出さない） */
void GamePlayScene::PlayWeaponAcquireEffect(WeaponType type) {
    const auto& list = WeaponManager::GetInstance()->GetList();
    const auto found = std::find_if(list.begin(), list.end(), [type](const WeaponData& data) {
        return data.type == type;
    });
    if (found == list.end()) {
        return;
    }
    const WeaponData& weapon = *found;
    const Vector4 color = ColorFromArray(weapon.effectColor);
    const Vector3 playerPos = player_->GetPosition();
    const Vector3 chest = { playerPos.x, playerPos.y + HitEffectLibrary::GetInstance()->SceneParticles().chestHeight, playerPos.z };
    // 吸い込みと同じ輪と閃光を武器の色で出し、その上に属性の粒をばらまく
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Ring("absorb", chest, { .tint = ColorRgb(color) });
    fx.Flash("absorb", { .tint = ColorRgb(color) });
    const IElementEffect* effect = IElementEffect::Find(weapon.element);
    if (effect != nullptr) {
        effect->EmitAcquire(ElementContext(), chest, color);
    }
}

/** @brief 枠が満杯の時に奪った武器を、今持っている武器に合体させる */
bool GamePlayScene::TryFuseAcquiredWeapon(WeaponManager::AcquireResult result, WeaponType type) {
    // ポーズで合体を切っている時は、今までどおり今の武器と入れ替える（持っている種類なら覚醒ゲージへ）
    if (!GameSettingsManager::GetInstance()->Get().weaponFusion) {
        return false;
    }
    WeaponManager* wm = WeaponManager::GetInstance();
    const bool needsReplacement = result == WeaponManager::AcquireResult::kNeedsReplacement;
    // 枠が満杯の時だけ合体させる（持っていない種類は交換待ちになった時、もう持っている種類は枠が満杯の時）
    if (!needsReplacement && !(result == WeaponManager::AcquireResult::kDuplicate && wm->AreSlotsFull())) {
        return false;
    }
    // 道中の武器はふつうの枠へ合体させる（ボスの枠を選んでいる時は、合体していないふつうの枠へ）
    const int slot = wm->FindFusionSlot();
    if (slot < 0) {
        return false;
    }
    const int durability = CombatTune().fusionDurability;
    const bool fused = needsReplacement ? wm->FusePendingInto(slot, durability) : wm->FuseInto(slot, type, durability);
    if (fused) {
        PlayWeaponFusionEffect(slot, false);
    }
    return fused;
}

/** @brief ボスから奪った武器をボスの枠へ入れる（空なら入れ、同じなら覚醒ゲージへ、別の種類なら主軸を選ぶ画面を出す） */
void GamePlayScene::AcquireBossWeapon(WeaponType type) {
    WeaponManager* wm = WeaponManager::GetInstance();
    // 自動テストの網羅のまとめに数える
    testCoverage::Cover("player_action", "steal");
    const WeaponManager::BossAcquireResult result = wm->AcquireBossWeapon(type, GameSettingsManager::GetInstance()->Get().weaponFusion);
    CrashBreadcrumbs::Add("game", "ボスの武器を入手（結果 " + std::to_string(static_cast<int>(result)) + "）");
    if (result == WeaponManager::BossAcquireResult::kAdded) {
        PlayWeaponAcquireEffect(type);
        hud_.Notify(HudEvent::kWeaponAcquired);
        return;
    }
    if (result == WeaponManager::BossAcquireResult::kFusedSame) {
        PlayWeaponFusionEffect(WeaponManager::kBossSlot, true);
        return;
    }
    if (result == WeaponManager::BossAcquireResult::kSame) {
        player_->ChargeAwakenGauge(CombatTune().duplicateWeaponAwakenBonus);
        PlayWeaponAcquireEffect(type);
        return;
    }
    // 合体を切っている時は、今のボスの武器のままにして、新しい武器は覚醒ゲージへ回す
    if (!GameSettingsManager::GetInstance()->Get().weaponFusion) {
        wm->DiscardPendingBossWeapon();
        player_->ChargeAwakenGauge(CombatTune().duplicateWeaponAwakenBonus);
        PlayWeaponAcquireEffect(type);
        return;
    }
    // とどめの前に選んでいれば、その答えで合体する（画面はもう出さない）
    if (preChosenBossKeep_) {
        wm->ChooseBossMain(*preChosenBossKeep_);
        preChosenBossKeep_.reset();
        PlayWeaponFusionEffect(WeaponManager::kBossSlot, true);
        return;
    }
    // 主軸を選ぶ画面は、今の主軸のままを選んだ状態から始める
    bossChoiceKeepCurrent_ = true;
}

/** @brief とどめの演出の前に合体の主軸を選ぶ必要があれば、選ぶ画面を開く（開いたら true） */
bool GamePlayScene::OpenPreExecutionChoice() {
    if (preChosenBossKeep_ || !enemy_->IsKneeling() || IsFinalBossMode()) {
        return false;
    }
    if (!WeaponManager::GetInstance()->NeedsBossMainChoice(bossWeaponType_, GameSettingsManager::GetInstance()->Get().weaponFusion)) {
        return false;
    }
    preExecutionChoice_ = true;
    bossChoiceKeepCurrent_ = true;
    return true;
}

/** @brief 武器を選ぶ画面（入れ替え・合体の主軸）を出してゲームを止めるか（空中で取った時は、宙で止まらないように着地を待つ） */
bool GamePlayScene::IsWeaponChoiceOpen() const {
    const WeaponManager* wm = WeaponManager::GetInstance();
    return preExecutionChoice_ || ((wm->HasPendingWeapon() || wm->HasPendingBossChoice()) && player_->IsOnGround());
}

/** @brief 一時停止中のメニューの様子（一時停止していなければ kNone） */
MenuTourState GamePlayScene::GetMenuTourState() const {
    return pauseMenu_ ? pauseMenu_->GetTourState() : MenuTourState {};
}

/** @brief 合体の主軸を選ぶ画面の入力（左右で選び、決定で決める、ゲームは止めておく） */
void GamePlayScene::UpdateBossMainChoice() {
    WeaponManager* wm = WeaponManager::GetInstance();
    if (!(wm->HasPendingBossChoice() || preExecutionChoice_) || !IsWeaponChoiceOpen()) {
        return;
    }
    if (input_->TriggerMenuLeft() || input_->TriggerMenuRight()) {
        bossChoiceKeepCurrent_ = !bossChoiceKeepCurrent_;
        audio_->PlayMenuChoice();
    }
    if (!input_->TriggerMenuConfirm()) {
        return;
    }
    audio_->PlayMenuSelect();
    // とどめの前に選んだ時は答えを覚えて、奪うボタンが押されたものとしてとどめへ進める
    if (preExecutionChoice_) {
        preExecutionChoice_ = false;
        preChosenBossKeep_ = bossChoiceKeepCurrent_;
        queuedSteal_ = true;
        return;
    }
    wm->ChooseBossMain(bossChoiceKeepCurrent_);
    PlayWeaponFusionEffect(WeaponManager::kBossSlot, true);
}

/** @brief 合体の主軸を選ぶ画面を描く */
void GamePlayScene::DrawBossMainChoice() {
    const WeaponManager* wm = WeaponManager::GetInstance();
    if (!(wm->HasPendingBossChoice() || preExecutionChoice_) || !IsWeaponChoiceOpen()) {
        return;
    }
    const auto& list = wm->GetList();
    const int currentIndex = wm->GetSlotWeaponIndex(WeaponManager::kBossSlot);
    if (currentIndex < 0) {
        return;
    }
    const WeaponType current = list[currentIndex].type;
    const WeaponType incoming = preExecutionChoice_ ? bossWeaponType_ : wm->GetPendingBossWeapon().type;
    UILayout& layout = UILayout::Get(kLayoutName);
    const float centerY = layout.Float("boss_choice.y", kBossChoiceY);
    const float titleScale = layout.Float("boss_choice.title_scale", kBossChoiceTitleScale);
    const float optionScale = layout.Float("boss_choice.option_scale", kBossChoiceOptionScale);
    // 見出し・左右の選択肢（主軸＋相棒）・操作の案内を中央にそろえて出す
    const auto drawCentered = [&](const std::wstring& text, float x, float y, float scale, const Vector4& color) {
        const Vector2 size = FontRenderer::MeasureStringW(text, scale);
        fontRenderer_.DrawPanel(x - size.x * kCenterFactor - kBossChoicePadding, y - kBossChoicePadding,
            size.x + kBossChoicePadding * 2.0f, size.y + kBossChoicePadding * 2.0f, Theme().panel);
        fontRenderer_.DrawStringW(text, x - size.x * kCenterFactor, y, scale, color);
    };
    drawCentered(L"ボスの武器の合体  どちらを主軸にする？", gameConstants::kScreenCenterX, centerY - kBossChoiceTitleOffset, titleScale,
        Theme().accent);
    const std::wstring keep = std::wstring(WeaponTypeLabel(current)) + L"＋" + WeaponTypeLabel(incoming);
    const std::wstring swap = std::wstring(WeaponTypeLabel(incoming)) + L"＋" + WeaponTypeLabel(current);
    drawCentered((bossChoiceKeepCurrent_ ? L"▶ " : L"   ") + keep, gameConstants::kScreenCenterX - kBossChoiceOptionOffsetX, centerY,
        optionScale, bossChoiceKeepCurrent_ ? Theme().accent : Theme().textDim);
    drawCentered((bossChoiceKeepCurrent_ ? L"   " : L"▶ ") + swap, gameConstants::kScreenCenterX + kBossChoiceOptionOffsetX, centerY,
        optionScale, bossChoiceKeepCurrent_ ? Theme().textDim : Theme().accent);
    drawCentered(std::wstring(input_->IsUsingGamepad() ? L"左右で選んで Aボタンで決める" : L"左右で選んで Enter か Space で決める") + L"（主軸の技で戦い、素材の属性が乗る）",
        gameConstants::kScreenCenterX, centerY + kBossChoiceHelpOffset, optionScale * kBossChoiceHelpScaleRatio, Theme().textDim);
}

/** @brief 武器が合体した瞬間の演出（2本の色の輪・閃光・両方の属性の粒・合体した名前） */
void GamePlayScene::PlayWeaponFusionEffect(int slot, bool bossWeapon) {
    const auto* wm = WeaponManager::GetInstance();
    const int baseIndex = wm->GetSlotWeaponIndex(slot);
    const int partnerIndex = wm->GetFusedWeaponIndex(slot);
    if (baseIndex < 0 || partnerIndex < 0) {
        return;
    }
    const WeaponData& base = wm->GetList()[baseIndex];
    const WeaponData* partner = &wm->GetList()[partnerIndex];
    const Vector4 baseColor = ColorFromArray(base.effectColor);
    const Vector4 partnerColor = ColorFromArray(partner->effectColor);
    const Vector3 playerPos = player_->GetPosition();
    const Vector3 chest = { playerPos.x, playerPos.y + HitEffectLibrary::GetInstance()->SceneParticles().chestHeight, playerPos.z };
    // 2本の色の輪を重ね相棒の色で画面を光らせて揺らす
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Ring("absorb", chest, { .tint = ColorRgb(baseColor) });
    fx.Ring("weapon_switch", chest, { .tint = ColorRgb(partnerColor) });
    fx.Flash("absorb", { .tint = ColorRgb(partnerColor) });
    fx.Impact("weapon_switch");
    // 両方の属性の粒をまとめて吹き出させる
    for (const WeaponData* weapon : { &base, partner }) {
        if (const IElementEffect* effect = IElementEffect::Find(weapon->element)) {
            effect->EmitAcquire(ElementContext(), chest, ColorFromArray(weapon->effectColor));
        }
    }
    // 合体図鑑に登録する（見出しには出さない）
    RunData::GetInstance()->RecordFusion(static_cast<int>(base.type), static_cast<int>(partner->type), bossWeapon);
    // ボスの武器どうしの合体は見出しを変える
    const std::wstring heading = bossWeapon ? L"ボス武器の合体 " : L"合体 ";
    banner_->Show(heading + WeaponTypeLabel(base.type) + L"＋" + WeaponTypeLabel(partner->type), partnerColor, kFusionBannerOffsetY);
    hud_.Notify(HudEvent::kWeaponAcquired);
}

/** @brief 合体している武器の近接・固有技のダメージ倍率（合体していなければ 1） */
float GamePlayScene::FusionDamageMult() const {
    const WeaponManager* wm = WeaponManager::GetInstance();
    // ボスの枠の武器は合体していなくても少し強く、ボスの武器どうしの合体はさらに強い
    if (wm->IsBossSlotSelected()) {
        return wm->IsCurrentFused() ? CombatTune().bossFusionDamageMult : CombatTune().bossWeaponDamageMult;
    }
    return wm->IsCurrentFused() ? CombatTune().fusionDamageMult : 1.0f;
}

/** @brief 合体している武器で当てた時に、相棒の属性の演出と状態を足し、耐久を減らす */
void GamePlayScene::ApplyFusionHit(EnemyEntity* enemy, float scale) {
    auto* wm = WeaponManager::GetInstance();
    const WeaponData* partner = wm->GetCurrentFusionPartner();
    if (enemy == nullptr || partner == nullptr) {
        return;
    }
    // 相棒の属性も一緒に出し、敵に残る状態は相棒の属性にする（2つ目の属性が乗っていることを見せる）
    const Vector4 partnerColor = ColorFromArray(partner->effectColor);
    EmitElementalHitEffect(partner->element, partnerColor, enemy->GetPosition(), scale);
    ApplyElementStatus(enemy, partner->element, partnerColor);
    // 砕けると枠が変わるので、演出に使う武器は先に写しておく
    const WeaponData base = wm->GetCurrent();
    const WeaponData partnerCopy = *partner;
    const int baseSlot = wm->GetSelectedSlot();
    if (wm->ConsumeFusionDurability(1)) {
        player_->CancelAttacksForWeaponBreak();
        PlayWeaponFusionBreakEffect(base, partnerCopy, wm->GetSlotWeaponIndex(baseSlot) >= 0);
    }
}

/** @brief 合体した武器が砕けた瞬間の演出 */
void GamePlayScene::PlayWeaponFusionBreakEffect(const WeaponData& weapon, const WeaponData& partner, bool baseRemains) {
    const Vector3 playerPos = player_->GetPosition();
    const Vector3 chest = { playerPos.x, playerPos.y + HitEffectLibrary::GetInstance()->SceneParticles().chestHeight, playerPos.z };
    const Vector4 color = ColorFromArray(weapon.effectColor);
    // 武器の色の破片を散らし、相棒の属性を最後に大きく弾けさせる
    const HitEffectPlayer fx(pm_, &cameraShaker_, &rng_);
    fx.Ring("defeat", chest, { .tint = ColorRgb(color) });
    fx.Flash("absorb", { .tint = kFusionBreakFlashTint });
    fx.Impact("weapon_switch");
    EmitEnemyHitEffect(chest, color, kFusionBreakBurstStrength, weapon.effectBurstCount, weapon.effectRingRadius);
    if (const IElementEffect* effect = IElementEffect::Find(partner.element)) {
        effect->EmitHit(ElementContext(), chest, ColorFromArray(partner.effectColor), kFusionBreakBurstStrength);
    }
    banner_->Show(std::wstring(WeaponTypeLabel(weapon.type)) + (baseRemains ? L"の合体が解けた" : L"が砕けた"), Theme().danger, kFusionBannerOffsetY);
    hud_.Notify(HudEvent::kWeaponAcquired);
}

} // namespace engine::game
