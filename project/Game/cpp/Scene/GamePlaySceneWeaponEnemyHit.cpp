/** @file GamePlaySceneWeaponEnemyHit.cpp
 * @brief 武器敵に対する命中判定とダメージ計算
 */
#include "GamePlayScene.h"
#include "ShotTargetPicker.h"
#include "CombatDepth.h"
#include "GameRules.h"
#include "WeaponManager.h"
#include "CombatTuning.h"
#include <cmath>

namespace engine::game {
/** @brief 道中の武器敵に、このフレームの近接・射撃・固有技のどれが当たったかを調べる */
GamePlayScene::WeaponEnemyHit GamePlayScene::DetectWeaponEnemyHit(const WeaponEnemyEntry& entry, const AABB& enemyBounds) const {
    const Vector3& playerPos = player_->GetPosition();
    const auto* wm = WeaponManager::GetInstance();
    WeaponEnemyHit result;
    // 近接: 武器の届く範囲の箱と敵の箱が重なったか
    if (wm->HasEquippedWeapon() && player_->JustComboHit()) {
        const AABB range = sceneShared::MakeDirectionalShotRange(
            playerPos, player_->GetLastDirX(), wm->GetCurrent().range,
            wm->GetCurrent().range * CombatTune().skillRearReachMult);
        AABB airFriendlyRange = range;
        if (!player_->IsOnGround()) {
            // 空中では上下と横を少し広げ、高さが合わずに空振りするのを減らす
            WidenAirMeleeRange(airFriendlyRange, playerPos,
                CombatTune().weaponEnemyAirRangeHalfHeight, CombatTune().weaponEnemyAirRangeWidthPadding);
        }
        // 武器の届く範囲のうち、刃が実際に通った所だけを当たりにする
        const std::optional<AABB> bladeRange = NarrowMeleeRangeToBlade(airFriendlyRange);
        result.hit = bladeRange && Collision::CheckCollision(*bladeRange, enemyBounds);
        result.melee = result.hit;
    }
    if (!result.hit && player_->JustFired()) {
        // 弾は手前の相手で止まるので、射撃の的に選ばれた時だけ当たる
        result.hit = gunShotPicker_->IsTarget(entry.enemy) && CombatDepth::IsNear(playerPos.z, entry.enemy->GetPosition().z);
        result.gun = result.hit;
    }
    // 固有技: プレイヤーを中心にした横長の範囲に入っていたか
    if (!result.hit && player_->JustWeaponSkillHit()) {
        const float skillRadius = SkillRadiusFor(CombatTune().weaponEnemySkillRadius, player_->JustGreatswordSlam());
        result.hit = Collision::CheckCollision(SkillRangeAround(playerPos, skillRadius), enemyBounds);
        // スピン連射は手数の多い射撃扱い、それ以外の固有技は必殺の一撃として扱う
        result.skill = result.hit && !player_->JustSpinShot();
        result.gun = result.hit && player_->JustSpinShot();
    }
    return result;
}

/** @brief 命中時のダメージ量を武器・段・固有技から計算する */
int GamePlayScene::ComputeWeaponEnemyDamage(const WeaponEnemyHit& hit) const {
    const auto* wm = WeaponManager::GetInstance();
    // 段の倍率は近接の段定義から、素手なら素手の基礎ダメージを使う
    const float damageMult = MeleeHitDamageMult(hit.attack, hit.melee && player_->JustComboFlurryHit());
    const float baseDamage = wm->HasEquippedWeapon() ? wm->GetCurrent().damage : CombatTune().unarmedBaseDamage;
    // 大剣の叩きつけは固定ダメージ（ボスから技を奪っていれば上乗せ）
    const int slamBonus = (player_->JustGreatswordSlam() && HasBossSlamTechnique())
        ? GameRules::GetInstance()->Get().bossTechniqueBonusDamage
        : 0;
    const float rawDamage = player_->JustGreatswordSlam()
        ? static_cast<float>(CombatTune().weaponEnemySlamBaseDamage + slamBonus)
        : baseDamage * damageMult / CombatTune().meleeDamageDivisor * (hit.skill ? CombatTune().weaponEnemySkillDamageMult : 1.0f);
    // 覚醒などの全体倍率をかけ最低でも1は入れる
    const float fusionMult = (hit.melee || hit.skill) ? FusionDamageMult() : 1.0f;
    return (std::max)(1, static_cast<int>(std::round(rawDamage * CurrentDamageMult() * fusionMult)));
}

} // namespace engine::game
