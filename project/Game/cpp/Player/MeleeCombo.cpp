/**
 * @file MeleeCombo.cpp
 * @brief 武器の種類ごとの近接コンボの表と、近接コンボの進行（MeleeComboController）の実装
 */
#include "MeleeCombo.h"
#include "TestCoverage.h"
#include "Easing.h"
#include "GameConstants.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "Logger.h"
#include "Weapon.h"
#include "WeaponFinisherTuning.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <unordered_map>

//  コンボ定義テーブル
//  素早い初段→重い締め武器ごとに役割が違うを意識した配分
//   Sword      … 居合の4段。溜めて一瞬で抜き、締めは体ごと一回転して深く踏み込む
//   Dagger     … 逆手の超高速5段。左右・突き・突き下ろしと向きを変えて刻み、回りながら駆け抜ける
//   Hammer     … 溜めて2段。頭上から縦に叩きつけ、体ごと回って振り抜く。空中は叩き落とし
//   Spear      … リーチの4段。突き2つ→一回転の薙ぎ払い→飛び込んで貫く
//   Greatsword … 縦の超重量3段。全部に長いヒットストップ、締めは背中から叩き割る
//   Scythe     … 広範囲3段。刈る段は敵を手前へ引き寄せ、締めは二回転で刈り払う（打ち上げ技を使うかは weapon_finishers.json）
//   Axe        … 荒々しい3段。斜めに二度叩き割り、二回転の大車輪で前へ進みながら薙ぎ倒す
namespace engine::game {
namespace {

constexpr float kDeg = gameConstants::kDegToRad;
constexpr float kMinAttackDuration = 0.05f; // JSONで0以下を書かれても段が進むようにする下限
constexpr float kMinAnimSpeed = 0.05f;
// 体の傾きを振りかぶり・振り抜き・構え直しの3相に分ける時刻（ヒットタイミング・段の長さに対する比）
constexpr float kWindupEndRatio = 0.6f;
constexpr float kStrikeEndHitRatio = 1.3f;
constexpr float kStrikeEndDurationRatio = 0.75f;
constexpr float kRecoverBeginRatio = 0.8f;

// bodyLeanFrom/To の付け方（体=rig_->objectの傾き。武器スイングとは独立した軸で同じ動きの繰り返し感を消す）
//   ・横振り(武器スイングがZ軸)   → 体もZ軸で振りと同方向に、振りの約1/4の角度で追従して傾く
//   ・突き/縦振り(武器スイングがX軸) → 体はX軸で振りかぶりで後ろに反る→ヒットで前に踏み込む
//   ・打ち上げ技(launcher)        → 体はX軸で後ろに溜め→上へすくい上げる（他ステップと被らないよう常にX軸に統一）
//   ・空中の叩き落とし/急降下斬り  → 体はX軸で前傾のまま突入（後ろに反らない）
//   ・締めの大技                  → 通常段より一回り大きい角度で強調

// ── Sword（刀）  居合: 一閃→返し刃→片手突き→円月（体ごと一回転して深く踏み込む） ──────────
constexpr MeleeAttackDef kSwordGround[] = {
    { "swd1", 1.0f, 0.38f, 0.14f, 0.18f, 0.55f, 1.0f, 0.16f, 0.05f, false, FeelTier::kMedium, 1.6f, true, { 0, 0, 100 * kDeg }, { 0, 0, -80 * kDeg }, { 0, 0, 22 * kDeg }, { 0, 0, -18 * kDeg } },
    { "swd2", 1.0f, 0.34f, 0.12f, 0.17f, 0.48f, 1.05f, 0.14f, 0.04f, false, FeelTier::kMedium, 1.8f, true, { 50 * kDeg, 0, -90 * kDeg }, { -70 * kDeg, 0, 70 * kDeg }, { 0, 0, -20 * kDeg }, { -8 * kDeg, 0, 18 * kDeg } },
    { "swd3", 1.25f, 0.40f, 0.14f, 0.22f, 1.10f, 1.18f, 0.28f, 0.05f, false, FeelTier::kStrong, 1.8f, true, { -70 * kDeg, 0, 0 }, { 70 * kDeg, 0, 0 }, { -14 * kDeg, 0, 0 }, { 20 * kDeg, 0, 0 } },
    { "swd4", 1.8f, 0.62f, 0.22f, 0.40f, 1.30f, 1.25f, 0.45f, 0.12f, false, FeelTier::kHeavy, 1.4f, true, { 0, 0, 170 * kDeg }, { 0, 0, -170 * kDeg }, { 0, 0, 30 * kDeg }, { 0, 0, -30 * kDeg }, 1.0f },
};
constexpr MeleeAttackDef kSwordAir[] = {
    { "swd_a1", 1.0f, 0.34f, 0.12f, 0.20f, 0.0f, 1.0f, 0.08f, 0.10f, false, FeelTier::kMedium, 1.7f, true, { 0, 0, 90 * kDeg }, { 0, 0, -90 * kDeg }, { 0, 0, 20 * kDeg }, { 0, 0, -20 * kDeg }, 1.0f },
    { "swd_a2", 1.3f, 0.44f, 0.15f, 0.30f, 0.0f, 1.0f, 0.20f, 0.12f, false, FeelTier::kStrong, 1.6f, true, { 70 * kDeg, 0, 0 }, { -120 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, { -22 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kSwordLauncher = { "swd_lau", 1.3f, 0.50f, 0.16f, 0.34f, 0.45f, 1.1f, 0.05f, 0.34f, true, FeelTier::kHeavy, 1.5f, true, { 70 * kDeg, 0, 0 }, { -130 * kDeg, 0, 0 }, { -22 * kDeg, 0, 0 }, { 28 * kDeg, 0, 0 } };

// ── Dagger（短剣）  逆手の高速5段: 左右に刻む→潜って突く→突き下ろす→回りながら駆け抜ける ──
constexpr MeleeAttackDef kDaggerGround[] = {
    { "dag1", 1.0f, 0.22f, 0.07f, 0.09f, 0.45f, 1.0f, 0.08f, 0.03f, false, FeelTier::kLight, 2.2f, true, { 0, 0, 70 * kDeg }, { 0, 0, -60 * kDeg }, { 0, 0, 15 * kDeg }, { 0, 0, -12 * kDeg } },
    { "dag2", 0.9f, 0.19f, 0.055f, 0.08f, 0.42f, 1.0f, 0.06f, 0.02f, false, FeelTier::kLight, 2.5f, true, { 0, 0, -70 * kDeg }, { 0, 0, 60 * kDeg }, { 0, 0, -15 * kDeg }, { 0, 0, 12 * kDeg } },
    { "dag3", 0.9f, 0.19f, 0.055f, 0.08f, 0.46f, 1.05f, 0.06f, 0.02f, false, FeelTier::kLight, 2.5f, true, { -40 * kDeg, 0, 0 }, { 50 * kDeg, 0, 0 }, { 10 * kDeg, 0, 0 }, { 24 * kDeg, 0, 0 } },
    { "dag4", 1.0f, 0.20f, 0.06f, 0.09f, 0.50f, 1.08f, 0.08f, 0.03f, false, FeelTier::kLight, 2.4f, true, { -90 * kDeg, 0, 0 }, { 60 * kDeg, 0, 0 }, { -10 * kDeg, 0, 0 }, { 26 * kDeg, 0, 0 } },
    { "dag5", 1.8f, 0.34f, 0.09f, 0.21f, 1.65f, 1.25f, 0.34f, 0.10f, false, FeelTier::kStrong, 2.1f, true, { 0, 0, -140 * kDeg }, { 0, 0, 140 * kDeg }, { 18 * kDeg, 0, 0 }, { -8 * kDeg, 0, 0 }, 1.0f },
};
constexpr MeleeAttackDef kDaggerAir[] = {
    { "dag_a1", 1.0f, 0.20f, 0.06f, 0.11f, 0.0f, 1.0f, 0.05f, 0.10f, false, FeelTier::kLight, 2.3f, true, { 0, 0, 70 * kDeg }, { 0, 0, -60 * kDeg }, { 0, 0, 14 * kDeg }, { 0, 0, -11 * kDeg }, 1.0f },
    { "dag_a2", 1.0f, 0.20f, 0.06f, 0.11f, 0.0f, 1.0f, 0.05f, 0.10f, false, FeelTier::kLight, 2.3f, true, { 0, 0, -70 * kDeg }, { 0, 0, 60 * kDeg }, { 0, 0, -14 * kDeg }, { 0, 0, 11 * kDeg }, -1.0f },
    // 急降下の突き刺し  knockY が負 → 真下へ突き落とす
    { "dag_a3", 1.4f, 0.30f, 0.09f, 0.20f, 0.0f, 1.0f, 0.10f, -0.22f, false, FeelTier::kMedium, 2.1f, true, { -90 * kDeg, 0, 0 }, { 70 * kDeg, 0, 0 }, { 10 * kDeg, 0, 0 }, { 30 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kDaggerLauncher = { "dag_lau", 1.1f, 0.36f, 0.11f, 0.24f, 0.40f, 1.0f, 0.03f, 0.27f, true, FeelTier::kHeavy, 2.0f, true, { 70 * kDeg, 0, 0 }, { -110 * kDeg, 0, 0 }, { -18 * kDeg, 0, 0 }, { 22 * kDeg, 0, 0 } };

// ── Hammer（ハンマー）  溜めの2段: 頭上から縦に叩きつける→体ごと一回転して振り抜く。空中は叩き落とし ──
constexpr MeleeAttackDef kHammerGround[] = {
    { "ham1", 1.0f, 0.70f, 0.32f, 0.40f, 0.50f, 1.0f, 0.30f, 0.10f, false, FeelTier::kHeavy, 1.0f, false, { -150 * kDeg, 0, 0 }, { 70 * kDeg, 0, 0 }, { -30 * kDeg, 0, 0 }, { 35 * kDeg, 0, 0 } },
    { "ham2", 1.65f, 0.86f, 0.36f, 0.58f, 0.68f, 1.25f, 0.65f, 0.30f, false, FeelTier::kClimax, 0.95f, false, { 0, 0, 150 * kDeg }, { 0, 0, -150 * kDeg }, { -10 * kDeg, 0, 24 * kDeg }, { 18 * kDeg, 0, -28 * kDeg }, 1.0f },
};
constexpr MeleeAttackDef kHammerAir[] = {
    // 隕石落とし  knockY が負 → 浮いた敵を地面へ叩きつける
    { "ham_a1", 1.3f, 0.55f, 0.22f, 0.40f, 0.0f, 1.0f, 0.12f, -0.30f, false, FeelTier::kHeavy, 1.1f, false, { -170 * kDeg, 0, 0 }, { 90 * kDeg, 0, 0 }, { -15 * kDeg, 0, 0 }, { 30 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kHammerLauncher = { "ham_lau", 1.2f, 0.75f, 0.34f, 0.55f, 0.45f, 1.0f, 0.08f, 0.40f, true, FeelTier::kHeavy, 1.0f, false, { 90 * kDeg, 0, 0 }, { -140 * kDeg, 0, 0 }, { -25 * kDeg, 0, 0 }, { 30 * kDeg, 0, 0 } };

// ── Spear（槍）  リーチの4段: 突き→上段突き→一回転の薙ぎ払い→飛び込んで貫く ──────────────
constexpr MeleeAttackDef kSpearGround[] = {
    { "spr1", 1.0f, 0.32f, 0.11f, 0.15f, 0.70f, 1.15f, 0.14f, 0.02f, false, FeelTier::kMedium, 1.9f, true, { -80 * kDeg, 0, 0 }, { 75 * kDeg, 0, 0 }, { -12 * kDeg, 0, 0 }, { 20 * kDeg, 0, 0 } },
    { "spr2", 1.0f, 0.30f, 0.10f, 0.15f, 0.78f, 1.25f, 0.16f, 0.02f, false, FeelTier::kMedium, 2.0f, true, { -95 * kDeg, 0, 0 }, { 60 * kDeg, 0, 0 }, { -16 * kDeg, 0, 0 }, { 14 * kDeg, 0, 0 } },
    { "spr3", 1.2f, 0.44f, 0.16f, 0.28f, 0.30f, 1.55f, 0.30f, 0.08f, false, FeelTier::kStrong, 1.6f, true, { 0, 0, 160 * kDeg }, { 0, 0, -150 * kDeg }, { 0, 0, 26 * kDeg }, { 0, 0, -24 * kDeg }, 1.0f },
    { "spr4", 1.9f, 0.52f, 0.20f, 0.36f, 1.80f, 1.65f, 0.55f, 0.08f, false, FeelTier::kHeavy, 1.5f, true, { -110 * kDeg, 0, 0 }, { 85 * kDeg, 0, 0 }, { -26 * kDeg, 0, 0 }, { 32 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kSpearAir[] = {
    { "spr_a1", 1.0f, 0.30f, 0.10f, 0.19f, 0.0f, 1.15f, 0.08f, 0.10f, false, FeelTier::kMedium, 1.9f, true, { 0, 0, 140 * kDeg }, { 0, 0, -140 * kDeg }, { 0, 0, 18 * kDeg }, { 0, 0, -18 * kDeg } },
    // 降り突き  knockY が負 → 斜め下へ突き落とす
    { "spr_a2", 1.3f, 0.40f, 0.13f, 0.28f, 0.0f, 1.25f, 0.18f, -0.25f, false, FeelTier::kStrong, 1.7f, true, { -40 * kDeg, 0, 0 }, { 110 * kDeg, 0, 0 }, { 10 * kDeg, 0, 0 }, { 34 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kSpearLauncher = { "spr_lau", 1.2f, 0.48f, 0.15f, 0.32f, 0.55f, 1.15f, 0.04f, 0.30f, true, FeelTier::kHeavy, 1.6f, true, { 60 * kDeg, 0, 0 }, { -110 * kDeg, 0, 0 }, { -20 * kDeg, 0, 0 }, { 28 * kDeg, 0, 0 } };

// ── Greatsword（大剣）  縦の超重量3段: 担いで振り下ろす→引きずって斬り上げる→背中から叩き割る ──
constexpr MeleeAttackDef kGreatswordGround[] = {
    { "gsw1", 1.0f, 0.65f, 0.30f, 0.38f, 0.60f, 1.10f, 0.35f, 0.08f, false, FeelTier::kHeavy, 1.0f, true, { -160 * kDeg, 0, 0 }, { 70 * kDeg, 0, 0 }, { -26 * kDeg, 0, 0 }, { 34 * kDeg, 0, 0 } },
    { "gsw2", 1.15f, 0.62f, 0.28f, 0.42f, 0.50f, 1.15f, 0.20f, 0.26f, false, FeelTier::kHeavy, 1.0f, true, { 70 * kDeg, 0, -60 * kDeg }, { -130 * kDeg, 0, 80 * kDeg }, { 14 * kDeg, 0, -20 * kDeg }, { -24 * kDeg, 0, 22 * kDeg } },
    { "gsw3", 2.2f, 0.95f, 0.46f, 0.70f, 0.90f, 1.30f, 0.62f, 0.18f, false, FeelTier::kClimax, 0.9f, true, { -175 * kDeg, 0, 0 }, { 95 * kDeg, 0, 0 }, { -34 * kDeg, 0, 0 }, { 42 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kGreatswordAir[] = {
    // 落下斬り  自分ごと振り下ろす一撃
    { "gsw_a1", 1.6f, 0.60f, 0.24f, 0.44f, 0.0f, 1.15f, 0.25f, -0.20f, false, FeelTier::kHeavy, 1.0f, true, { -160 * kDeg, 0, 0 }, { 90 * kDeg, 0, 0 }, { -15 * kDeg, 0, 0 }, { 28 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kGreatswordLauncher = { "gsw_lau", 1.4f, 0.70f, 0.32f, 0.52f, 0.50f, 1.15f, 0.10f, 0.36f, true, FeelTier::kHeavy, 0.95f, true, { 80 * kDeg, 0, 0 }, { -140 * kDeg, 0, 0 }, { -24 * kDeg, 0, 0 }, { 30 * kDeg, 0, 0 } };

// ── Scythe（鎌）  刈る段は敵を手前へ引き寄せ、締めは二回転して周りをまとめて刈り払う ──────
// knockX が負の段は、当てた敵をプレイヤーの方へ引き寄せる
constexpr MeleeAttackDef kScytheGround[] = {
    { "scy1", 1.0f, 0.45f, 0.16f, 0.21f, 0.50f, 1.35f, -0.10f, 0.06f, false, FeelTier::kMedium, 1.5f, true, { -40 * kDeg, 0, 130 * kDeg }, { 50 * kDeg, 0, -110 * kDeg }, { 0, 0, 26 * kDeg }, { 10 * kDeg, 0, -22 * kDeg } },
    { "scy2", 1.0f, 0.45f, 0.15f, 0.22f, 0.40f, 1.35f, -0.10f, 0.06f, false, FeelTier::kMedium, 1.5f, true, { 40 * kDeg, 0, -130 * kDeg }, { -30 * kDeg, 0, 110 * kDeg }, { 0, 0, -26 * kDeg }, { -6 * kDeg, 0, 22 * kDeg } },
    { "scy3", 1.7f, 0.78f, 0.30f, 0.54f, 0.40f, 1.60f, 0.40f, 0.14f, false, FeelTier::kHeavy, 1.3f, true, { 0, 0, 175 * kDeg }, { 0, 0, -175 * kDeg }, { 0, 0, 30 * kDeg }, { 0, 0, -30 * kDeg }, 2.0f },
};
constexpr MeleeAttackDef kScytheAir[] = {
    { "scy_a1", 1.0f, 0.38f, 0.13f, 0.22f, 0.0f, 1.35f, -0.06f, 0.11f, false, FeelTier::kMedium, 1.6f, true, { 0, 0, 120 * kDeg }, { 0, 0, -100 * kDeg }, { 0, 0, 24 * kDeg }, { 0, 0, -20 * kDeg }, 1.0f },
    // 車輪  宙で縦に一回転させる
    { "scy_a2", 1.0f, 0.38f, 0.13f, 0.22f, 0.0f, 1.35f, 0.08f, 0.11f, false, FeelTier::kMedium, 1.6f, true, { 160 * kDeg, 0, 0 }, { -160 * kDeg, 0, 0 }, { -10 * kDeg, 0, 0 }, { 14 * kDeg, 0, 0 } },
    // 落下刈り  knockY が負 → 頭上から真下へ刈り落とす
    { "scy_a3", 1.5f, 0.55f, 0.18f, 0.38f, 0.0f, 1.45f, 0.16f, -0.20f, false, FeelTier::kStrong, 1.4f, true, { -150 * kDeg, 0, 0 }, { 100 * kDeg, 0, 0 }, { -14 * kDeg, 0, 0 }, { 30 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kScytheLauncher = { "scy_lau", 1.1f, 0.42f, 0.13f, 0.28f, 0.50f, 1.30f, 0.02f, 0.42f, true, FeelTier::kHeavy, 1.6f, true, { 170 * kDeg, 0, 0 }, { -170 * kDeg, 0, 0 }, { -22 * kDeg, 0, 0 }, { 28 * kDeg, 0, 0 } };

// ── Axe（斧）  荒々しい3段: 右上・左上から斜めに叩き割る→二回転の大車輪で前へ進みながら薙ぎ倒す ──
constexpr MeleeAttackDef kAxeGround[] = {
    { "axe1", 1.0f, 0.50f, 0.20f, 0.26f, 0.80f, 1.0f, 0.25f, 0.06f, false, FeelTier::kStrong, 1.3f, true, { -120 * kDeg, 0, 60 * kDeg }, { 60 * kDeg, 0, -40 * kDeg }, { -18 * kDeg, 0, 14 * kDeg }, { 26 * kDeg, 0, -10 * kDeg } },
    { "axe2", 1.1f, 0.50f, 0.18f, 0.30f, 0.60f, 1.0f, 0.25f, 0.06f, false, FeelTier::kStrong, 1.3f, true, { -120 * kDeg, 0, -60 * kDeg }, { 60 * kDeg, 0, 40 * kDeg }, { -18 * kDeg, 0, -14 * kDeg }, { 26 * kDeg, 0, 10 * kDeg } },
    { "axe3", 1.8f, 0.95f, 0.36f, 0.66f, 1.20f, 1.25f, 0.50f, 0.14f, false, FeelTier::kHeavy, 1.1f, true, { 0, 0, -180 * kDeg }, { 0, 0, 180 * kDeg }, { 10 * kDeg, 0, -20 * kDeg }, { 10 * kDeg, 0, 20 * kDeg }, -2.0f },
};
constexpr MeleeAttackDef kAxeAir[] = {
    // 兜割り  宙で背まで反ってから真下へ
    { "axe_a1", 1.1f, 0.42f, 0.15f, 0.28f, 0.0f, 1.0f, 0.12f, 0.10f, false, FeelTier::kStrong, 1.4f, true, { -160 * kDeg, 0, 0 }, { 80 * kDeg, 0, 0 }, { -16 * kDeg, 0, 0 }, { 26 * kDeg, 0, 0 } },
    // 二段割り  knockY が負 → 本命の一撃で叩き落とす
    { "axe_a2", 1.5f, 0.55f, 0.20f, 0.40f, 0.0f, 1.1f, 0.25f, -0.16f, false, FeelTier::kHeavy, 1.2f, true, { -140 * kDeg, 0, 0 }, { 100 * kDeg, 0, 0 }, { -16 * kDeg, 0, 0 }, { 28 * kDeg, 0, 0 } },
};
constexpr MeleeAttackDef kAxeLauncher = { "axe_lau", 1.2f, 0.55f, 0.20f, 0.38f, 0.55f, 1.0f, 0.06f, 0.32f, true, FeelTier::kHeavy, 1.2f, true, { 80 * kDeg, 0, 0 }, { -140 * kDeg, 0, 0 }, { -20 * kDeg, 0, 0 }, { 26 * kDeg, 0, 0 } };

// ── 剣舞（刀の固有技）  回転を織り交ぜた十連撃を自動で出し切り、溜めた一太刀で締める ──
// 末尾2項目は bodyTurns（体のその場回転数）と finisher（締め扱い）。cancelTime は使わないので duration と同じにする
constexpr MeleeAttackDef kBladeDance[] = {
    // 回転斬り
    { "dnc1", 0.7f, 0.24f, 0.09f, 0.24f, 0.35f, 1.1f, 0.10f, 0.02f, false, FeelTier::kLight, 2.2f, true, { 0, 0, 120 * kDeg }, { 0, 0, -100 * kDeg }, { 0, 0, 20 * kDeg }, { 0, 0, -18 * kDeg }, 1.0f, false },
    // 返し斬り
    { "dnc2", 0.7f, 0.20f, 0.07f, 0.20f, 0.20f, 1.1f, 0.10f, 0.02f, false, FeelTier::kLight, 2.4f, true, { 0, 0, -110 * kDeg }, { 0, 0, 100 * kDeg }, { 0, 0, -20 * kDeg }, { 0, 0, 18 * kDeg }, 0.0f, false },
    // 二回転斬り
    { "dnc3", 0.8f, 0.30f, 0.12f, 0.30f, 0.30f, 1.15f, 0.12f, 0.02f, false, FeelTier::kMedium, 2.0f, true, { 0, 0, 150 * kDeg }, { 0, 0, -150 * kDeg }, { 0, 0, 26 * kDeg }, { 0, 0, -26 * kDeg }, 2.0f, false },
    // 踏み込み突き
    { "dnc4", 0.8f, 0.20f, 0.08f, 0.20f, 0.60f, 1.2f, 0.12f, 0.02f, false, FeelTier::kLight, 2.4f, true, { -70 * kDeg, 0, 0 }, { 70 * kDeg, 0, 0 }, { -14 * kDeg, 0, 0 }, { 22 * kDeg, 0, 0 }, 0.0f, false },
    // 斬り上げ
    { "dnc5", 0.8f, 0.24f, 0.09f, 0.24f, 0.10f, 1.1f, 0.08f, 0.04f, false, FeelTier::kMedium, 2.2f, true, { 80 * kDeg, 0, 0 }, { -110 * kDeg, 0, 0 }, { -20 * kDeg, 0, 0 }, { 26 * kDeg, 0, 0 }, 0.0f, false },
    // 逆回転斬り
    { "dnc6", 0.7f, 0.24f, 0.09f, 0.24f, 0.25f, 1.1f, 0.10f, 0.02f, false, FeelTier::kLight, 2.2f, true, { 0, 0, -120 * kDeg }, { 0, 0, 100 * kDeg }, { 0, 0, -20 * kDeg }, { 0, 0, 18 * kDeg }, -1.0f, false },
    // 二段斬り（一の太刀）
    { "dnc7", 0.6f, 0.16f, 0.06f, 0.16f, 0.10f, 1.1f, 0.08f, 0.02f, false, FeelTier::kLight, 2.6f, true, { 0, 0, 90 * kDeg }, { 0, 0, -80 * kDeg }, { 0, 0, 16 * kDeg }, { 0, 0, -14 * kDeg }, 0.0f, false },
    // 二段斬り（二の太刀）
    { "dnc8", 0.6f, 0.16f, 0.06f, 0.16f, 0.10f, 1.1f, 0.08f, 0.02f, false, FeelTier::kLight, 2.6f, true, { 0, 0, -90 * kDeg }, { 0, 0, 80 * kDeg }, { 0, 0, -16 * kDeg }, { 0, 0, 14 * kDeg }, 0.0f, false },
    // 大回転斬り
    { "dnc9", 0.9f, 0.34f, 0.14f, 0.34f, 0.35f, 1.2f, 0.12f, 0.02f, false, FeelTier::kMedium, 1.9f, true, { 0, 0, 170 * kDeg }, { 0, 0, -170 * kDeg }, { 0, 0, 32 * kDeg }, { 0, 0, -32 * kDeg }, 2.0f, false },
    // 溜めて一太刀で斬り払う締め
    { "dnc_fin", 2.2f, 0.62f, 0.30f, 0.62f, 0.80f, 1.4f, 0.50f, 0.12f, false, FeelTier::kClimax, 1.3f, true, { 0, 0, 175 * kDeg }, { 0, 0, -175 * kDeg }, { -16 * kDeg, 0, 30 * kDeg }, { 20 * kDeg, 0, -34 * kDeg }, 1.0f, true },
};

// ── 百裂突き（槍の固有技）  目にも止まらぬ連続突きから薙ぎ払いで回り、渾身の一突きで締める ──
constexpr MeleeAttackDef kSpearRush[] = {
    { "rsh1", 0.4f, 0.12f, 0.05f, 0.12f, 0.20f, 1.15f, 0.06f, 0.01f, false, FeelTier::kTick, 2.8f, true, { -80 * kDeg, 0, 0 }, { 75 * kDeg, 0, 0 }, { -10 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, 0.0f, false },
    { "rsh2", 0.4f, 0.12f, 0.05f, 0.12f, 0.05f, 1.15f, 0.06f, 0.01f, false, FeelTier::kTick, 2.8f, true, { -70 * kDeg, 0, 10 * kDeg }, { 80 * kDeg, 0, -10 * kDeg }, { -10 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, 0.0f, false },
    { "rsh3", 0.4f, 0.12f, 0.05f, 0.12f, 0.05f, 1.15f, 0.06f, 0.01f, false, FeelTier::kTick, 2.8f, true, { -85 * kDeg, 0, -10 * kDeg }, { 70 * kDeg, 0, 10 * kDeg }, { -10 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, 0.0f, false },
    { "rsh4", 0.4f, 0.12f, 0.05f, 0.12f, 0.15f, 1.15f, 0.06f, 0.01f, false, FeelTier::kTick, 2.8f, true, { -80 * kDeg, 0, 0 }, { 75 * kDeg, 0, 0 }, { -10 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, 0.0f, false },
    { "rsh5", 0.4f, 0.12f, 0.05f, 0.12f, 0.05f, 1.15f, 0.06f, 0.01f, false, FeelTier::kTick, 2.8f, true, { -70 * kDeg, 0, 10 * kDeg }, { 80 * kDeg, 0, -10 * kDeg }, { -10 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, 0.0f, false },
    { "rsh6", 0.4f, 0.12f, 0.05f, 0.12f, 0.05f, 1.15f, 0.06f, 0.01f, false, FeelTier::kTick, 2.8f, true, { -85 * kDeg, 0, -10 * kDeg }, { 70 * kDeg, 0, 10 * kDeg }, { -10 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, 0.0f, false },
    { "rsh7", 0.4f, 0.12f, 0.05f, 0.12f, 0.15f, 1.15f, 0.06f, 0.01f, false, FeelTier::kTick, 2.8f, true, { -80 * kDeg, 0, 0 }, { 75 * kDeg, 0, 0 }, { -10 * kDeg, 0, 0 }, { 16 * kDeg, 0, 0 }, 0.0f, false },
    // 薙ぎ払いながら一回転
    { "rsh8", 0.8f, 0.32f, 0.13f, 0.32f, 0.20f, 1.25f, 0.12f, 0.02f, false, FeelTier::kMedium, 2.0f, true, { 0, 0, 160 * kDeg }, { 0, 0, -150 * kDeg }, { 0, 0, 26 * kDeg }, { 0, 0, -24 * kDeg }, 1.0f, false },
    // 溜めて渾身の一突き
    { "rsh_fin", 2.0f, 0.55f, 0.26f, 0.55f, 1.20f, 1.4f, 0.50f, 0.10f, false, FeelTier::kFinisher, 1.4f, true, { -100 * kDeg, 0, 0 }, { 85 * kDeg, 0, 0 }, { -24 * kDeg, 0, 0 }, { 30 * kDeg, 0, 0 }, 0.0f, true },
};

// ── 乱れ斬り（短剣の固有技）  回転を挟んだ高速の斬撃を重ね、回りながら斬り上げて締める ──
constexpr MeleeAttackDef kDaggerFlurry[] = {
    { "flr1", 0.5f, 0.15f, 0.05f, 0.15f, 0.30f, 1.0f, 0.06f, 0.01f, false, FeelTier::kTick, 2.6f, true, { 0, 0, 80 * kDeg }, { 0, 0, -70 * kDeg }, { 0, 0, 15 * kDeg }, { 0, 0, -12 * kDeg }, 0.0f, false },
    { "flr2", 0.5f, 0.18f, 0.07f, 0.18f, 0.10f, 1.0f, 0.06f, 0.01f, false, FeelTier::kTick, 2.6f, true, { 0, 0, -80 * kDeg }, { 0, 0, 70 * kDeg }, { 0, 0, -15 * kDeg }, { 0, 0, 12 * kDeg }, 1.0f, false },
    { "flr3", 0.5f, 0.15f, 0.05f, 0.15f, 0.10f, 1.0f, 0.06f, 0.01f, false, FeelTier::kTick, 2.6f, true, { -60 * kDeg, 0, 0 }, { 60 * kDeg, 0, 0 }, { -10 * kDeg, 0, 0 }, { 15 * kDeg, 0, 0 }, 0.0f, false },
    { "flr4", 0.5f, 0.18f, 0.07f, 0.18f, 0.20f, 1.0f, 0.06f, 0.01f, false, FeelTier::kTick, 2.6f, true, { 0, 0, 90 * kDeg }, { 0, 0, -80 * kDeg }, { 0, 0, 16 * kDeg }, { 0, 0, -14 * kDeg }, -1.0f, false },
    { "flr5", 0.5f, 0.15f, 0.05f, 0.15f, 0.10f, 1.0f, 0.06f, 0.01f, false, FeelTier::kTick, 2.6f, true, { 0, 0, -70 * kDeg }, { 0, 0, 60 * kDeg }, { 0, 0, -15 * kDeg }, { 0, 0, 12 * kDeg }, 0.0f, false },
    { "flr6", 0.5f, 0.15f, 0.05f, 0.15f, 0.10f, 1.0f, 0.06f, 0.01f, false, FeelTier::kTick, 2.6f, true, { 0, 0, 70 * kDeg }, { 0, 0, -60 * kDeg }, { 0, 0, 15 * kDeg }, { 0, 0, -12 * kDeg }, 0.0f, false },
    { "flr7", 0.6f, 0.22f, 0.09f, 0.22f, 0.20f, 1.05f, 0.08f, 0.02f, false, FeelTier::kLight, 2.3f, true, { 0, 0, -120 * kDeg }, { 0, 0, 120 * kDeg }, { 0, 0, -20 * kDeg }, { 0, 0, 20 * kDeg }, 2.0f, false },
    // 回りながら斬り上げる
    { "flr_fin", 1.8f, 0.48f, 0.20f, 0.48f, 0.40f, 1.2f, 0.40f, 0.12f, false, FeelTier::kFinisher, 1.6f, true, { 80 * kDeg, 0, 0 }, { -120 * kDeg, 0, 0 }, { -20 * kDeg, 0, 0 }, { 28 * kDeg, 0, 0 }, 1.0f, true },
};

// ── 大車輪（ハンマーの固有技）  体ごと回る重い振り回しを重ね、地面へ叩きつけて衝撃波で締める ──
constexpr MeleeAttackDef kHammerWheel[] = {
    { "whl1", 0.8f, 0.42f, 0.18f, 0.42f, 0.25f, 1.1f, 0.15f, 0.03f, false, FeelTier::kMedium, 1.4f, false, { 0, 0, -150 * kDeg }, { 0, 0, 120 * kDeg }, { 0, 0, -24 * kDeg }, { 0, 0, 24 * kDeg }, 1.0f, false },
    { "whl2", 0.8f, 0.38f, 0.16f, 0.38f, 0.25f, 1.1f, 0.15f, 0.03f, false, FeelTier::kMedium, 1.5f, false, { 0, 0, -150 * kDeg }, { 0, 0, 120 * kDeg }, { 0, 0, -24 * kDeg }, { 0, 0, 24 * kDeg }, 1.0f, false },
    { "whl3", 1.0f, 0.50f, 0.22f, 0.50f, 0.30f, 1.15f, 0.18f, 0.04f, false, FeelTier::kStrong, 1.4f, false, { 0, 0, -170 * kDeg }, { 0, 0, 150 * kDeg }, { 0, 0, -30 * kDeg }, { 0, 0, 30 * kDeg }, 2.0f, false },
    // 振りかぶって地面へ叩きつける
    { "whl_fin", 2.4f, 0.80f, 0.38f, 0.80f, 0.50f, 1.3f, 0.50f, 0.14f, false, FeelTier::kClimax, 1.0f, false, { 0, 0, -160 * kDeg }, { 0, 0, 130 * kDeg }, { -32 * kDeg, 0, 0 }, { 42 * kDeg, 0, 0 }, 0.0f, true },
};

/** @brief コンボ定義の表を作り、内部の参照が自分の配列を指すようにする */
template <int N, int M>
constexpr MeleeComboSet MakeSet(const MeleeAttackDef (&ground)[N], const MeleeAttackDef (&air)[M],
    const MeleeAttackDef& launcher) {
    return { MakeComboArray(ground), MakeComboArray(air), &launcher };
}

constexpr MeleeComboSet kSwordSet = MakeSet(kSwordGround, kSwordAir, kSwordLauncher);
constexpr MeleeComboSet kDaggerSet = MakeSet(kDaggerGround, kDaggerAir, kDaggerLauncher);
constexpr MeleeComboSet kHammerSet = MakeSet(kHammerGround, kHammerAir, kHammerLauncher);
constexpr MeleeComboSet kSpearSet = MakeSet(kSpearGround, kSpearAir, kSpearLauncher);
constexpr MeleeComboSet kGreatswordSet = MakeSet(kGreatswordGround, kGreatswordAir, kGreatswordLauncher);
constexpr MeleeComboSet kScytheSet = MakeSet(kScytheGround, kScytheAir, kScytheLauncher);
constexpr MeleeComboSet kAxeSet = MakeSet(kAxeGround, kAxeAir, kAxeLauncher);

// WeaponType の並び順に、各武器が使うコンボの元データを持つ（Ball は専用の型を持たず剣と同じ型を使う）
constexpr std::array<const MeleeComboSet*, kWeaponTypeCount> kSourceSets = {
    &kSwordSet, // Sword
    &kSpearSet, // Spear
    &kHammerSet, // Hammer
    &kDaggerSet, // Dagger
    &kSwordSet, // Ball
    &kGreatswordSet, // Greatsword
    &kScytheSet, // Scythe
    &kAxeSet, // Axe
};

/** @brief 武器のコンボ段と派生攻撃の参照先を保持する実行用データ */
struct RuntimeComboSet {
    std::vector<MeleeAttackDef> ground;
    std::vector<MeleeAttackDef> air;
    MeleeAttackDef launcher { };
    MeleeComboSet view { };
};

/** @brief 近接のコンボ定義を写し、写した側を指すように参照を作り直す */
RuntimeComboSet CopyComboSet(const MeleeComboSet& source) {
    RuntimeComboSet result;
    result.ground.assign(source.ground.data, source.ground.data + source.ground.count);
    result.air.assign(source.air.data, source.air.data + source.air.count);
    if (source.launcher) {
        result.launcher = *source.launcher;
    }
    return result;
}

/** @brief 段の一覧を指す参照（view）を段の配列に合わせて作り直す */
void RefreshView(RuntimeComboSet& set) {
    set.view.ground = { set.ground.data(), static_cast<int>(set.ground.size()) };
    set.view.air = { set.air.data(), static_cast<int>(set.air.size()) };
    set.view.launcher = &set.launcher;
}

// combos.json の "attacks" で上書きできる項目
constexpr JsonField<MeleeAttackDef> kAttackOverrideFields[] = {
    { nullptr, "damageMult", &MeleeAttackDef::damageMult },
    { nullptr, "duration", &MeleeAttackDef::duration },
    { nullptr, "hitTime", &MeleeAttackDef::hitTime },
    { nullptr, "cancelTime", &MeleeAttackDef::cancelTime },
    { nullptr, "lungeDist", &MeleeAttackDef::lungeDist },
    { nullptr, "rangeMult", &MeleeAttackDef::rangeMult },
    { nullptr, "knockX", &MeleeAttackDef::knockX },
    { nullptr, "knockY", &MeleeAttackDef::knockY },
    { nullptr, "animSpeed", &MeleeAttackDef::animSpeed },
};

/** @brief JSONの上書き値を技の定義へ当てる */
void ApplyAttackOverride(MeleeAttackDef& attack, const nlohmann::json& data) {
    ReadJsonFields(data, kAttackOverrideFields, attack);
    // 手で書いた値でも段が進むよう、時間の前後関係と下限を整える
    attack.damageMult = (std::max)(attack.damageMult, 0.0f);
    attack.duration = (std::max)(attack.duration, kMinAttackDuration);
    attack.hitTime = std::clamp(attack.hitTime, 0.0f, attack.duration);
    attack.cancelTime = std::clamp(attack.cancelTime, attack.hitTime, attack.duration);
    attack.rangeMult = (std::max)(attack.rangeMult, 0.0f);
    attack.animSpeed = (std::max)(attack.animSpeed, kMinAnimSpeed);
    // 手応えは止めのフレーム数ではなく段の名前（feel_tiers.json の段）で上書きする
    const auto feel = data.find("feel");
    if (feel != data.end() && feel->is_string()) {
        feelTier::Parse(feel->get<std::string>(), attack.hitFeel);
    }
}

/** @brief 実行時に使う近接のコンボの表を返す（JSONの上書きを当てられるよう書き換え可能） */
std::array<RuntimeComboSet, kWeaponTypeCount>& GetRuntimeComboSets() {
    // view は各要素の配列と launcher を指すので、最終的な置き場所（この static）の上で直接組み立てる
    // （一時変数で作ってから返すと、移動した後の launcher を指さなくなる）
    static std::array<RuntimeComboSet, kWeaponTypeCount> sSets;
    // 初回だけ、元の表を武器ごとにコピーし、combos.json の上書きを当てて表示用の見方を作る
    static const bool kBuilt = [] {
        std::array<RuntimeComboSet, kWeaponTypeCount>& result = sSets;
        for (size_t i = 0; i < kWeaponTypeCount; ++i) {
            result[i] = CopyComboSet(*kSourceSets[i]);
        }

        // 同じ元データを共有する武器があるため、1つの技IDに複数のコピーがぶら下がる
        std::unordered_map<std::string, std::vector<MeleeAttackDef*>> attacks;
        for (RuntimeComboSet& set : result) {
            for (MeleeAttackDef& attack : set.ground) {
                attacks[attack.id].push_back(&attack);
            }
            for (MeleeAttackDef& attack : set.air) {
                attacks[attack.id].push_back(&attack);
            }
            attacks[set.launcher.id].push_back(&set.launcher);
        }

        // 技IDごとに JSON の値で上書きする（知らないIDは警告だけ出す）
        const nlohmann::json root = JsonHelper::Load("Resources/Config/combos.json");
        JsonHelper::VisitNamedOverrides(root, "attacks", attacks,
            [](const std::vector<MeleeAttackDef*>& matches, const nlohmann::json& data) {
                for (MeleeAttackDef* attack : matches) {
                    ApplyAttackOverride(*attack, data);
                }
            },
            [](const std::string& id) {
                Logger::LogWarning("Unknown combo attack id: " + id);
            });

        // 上書き後の値で、地上・空中・打ち上げの見方を作り直す
        for (RuntimeComboSet& set : result) {
            RefreshView(set);
        }
        // 打ち上げて空中へ行かない武器（weapon_finishers.json の launcher=false）は、打ち上げ技を持たないことにする
        // （打ち上げ技が無ければ、下＋攻撃は普通の段になり、オートコンボも打ち上げを選ばない）
        for (size_t i = 0; i < kWeaponTypeCount; ++i) {
            if (!WeaponFinisherTuning::Get(static_cast<WeaponType>(i)).launcher) {
                result[i].view.launcher = nullptr;
            }
        }
        return true;
    }();
    (void)kBuilt;
    return sSets;
}

} // namespace

/** @brief 武器の種類に合ったコンボの定義を返す */
const MeleeComboSet& engine::game::GetMeleeComboSet(WeaponType type) {
    auto& sets = GetRuntimeComboSets();
    const size_t index = static_cast<size_t>(type);
    return sets[index < sets.size() ? index : 0].view;
}

/** @brief 技がその武器の締めの技かを返す */
bool engine::game::IsMeleeFinisher(WeaponType type, const MeleeAttackDef* attack) {
    if (attack == nullptr) {
        return false;
    }
    if (attack->launcher || attack->finisher) {
        return true;
    }
    // 段はRuntimeComboSetの要素を指すが、JSON再読込で配列が作り直されても判定できるよう技IDで比べる
    const MeleeComboSet& set = GetMeleeComboSet(type);
    const auto isLast = [attack](const ComboArray<MeleeAttackDef>& combo) {
        return combo.count > 0 && std::strcmp(combo.data[combo.count - 1].id, attack->id) == 0;
    };
    return isLast(set.ground) || isLast(set.air);
}

/** @brief 合体しているかとボスの武器かも見て、段がコンボの締めかを返す */
bool engine::game::IsMeleeFinisher(WeaponType type, const MeleeAttackDef* attack, bool fused, bool bossWeapon) {
    if (attack == nullptr) {
        return false;
    }
    // 合体中は、増えた素材の締めの段（finisher の印付き）と打ち上げだけを締めにし、土台の最後の段は途中の段として扱う
    if (fused || attack->launcher || attack->finisher) {
        return attack->launcher || attack->finisher;
    }
    // ボスの武器は専用のコンボの最後の段で見る（技IDで比べる）
    const MeleeComboSet& set = GetMeleeComboSet(type, bossWeapon);
    const auto isLast = [attack](const ComboArray<MeleeAttackDef>& combo) {
        return combo.count > 0 && std::strcmp(combo.data[combo.count - 1].id, attack->id) == 0;
    };
    return isLast(set.ground) || isLast(set.air);
}

/** @brief 武器の固有技の連撃の定義を返す */
const ComboArray<MeleeAttackDef>& engine::game::GetSkillSequence(WeaponType type) {
    static constexpr ComboArray<MeleeAttackDef> kSwordSequence = MakeComboArray(kBladeDance);
    static constexpr ComboArray<MeleeAttackDef> kSpearSequence = MakeComboArray(kSpearRush);
    static constexpr ComboArray<MeleeAttackDef> kDaggerSequence = MakeComboArray(kDaggerFlurry);
    static constexpr ComboArray<MeleeAttackDef> kHammerSequence = MakeComboArray(kHammerWheel);
    static constexpr ComboArray<MeleeAttackDef> kNoSequence { };
    // WeaponType の並び順。固有技が連撃でない武器は空の列
    static constexpr std::array<const ComboArray<MeleeAttackDef>*, kWeaponTypeCount> kSequences = {
        &kSwordSequence, // Sword
        &kSpearSequence, // Spear
        &kHammerSequence, // Hammer
        &kDaggerSequence, // Dagger
        &kNoSequence, // Ball
        &kNoSequence, // Greatsword
        &kNoSequence, // Scythe
        &kNoSequence, // Axe
    };
    const size_t index = static_cast<size_t>(type);
    return index < kSequences.size() ? *kSequences[index] : kNoSequence;
}

//  MeleeComboController

/** @brief 現在の状態から次に出すべき段を返す（テーブル末尾は先頭へループ） */
const MeleeAttackDef* MeleeComboController::NextStep(bool launcherInput, bool airborne,
    int& outIdx, bool& outLauncher) const {
    const MeleeComboSet& set = GetMeleeComboSet(type_, bossWeapon_);
    outLauncher = false;

    // 地上での下入力は打ち上げ技（コンボの途中からでも割り込める）
    if (launcherInput && !airborne && set.launcher != nullptr) {
        outIdx = 0;
        outLauncher = true;
        return set.launcher;
    }

    const MeleeAttackDef* table = airborne ? set.air.data : set.ground.data;
    const int count = airborne ? set.air.count : set.ground.count;
    if (count <= 0) {
        return nullptr;
    }
    // 合体中は、土台の最後の段の後に素材の武器の締めが1段増える
    const MeleeAttackDef* fusionFinisher = FusionFinisherStep(airborne);
    const int stepCount = fusionFinisher != nullptr ? count + 1 : count;

    // 継続条件  攻撃中か猶予中で、地上/空中モードが同じなら次の段へ（末尾は先頭へ戻る）
    bool continuing = (active_ != nullptr || chainGraceTimer_ > 0.0f)
        && !launcherMode_ && (airMode_ == airborne);
    outIdx = continuing ? (stepIdx_ + 1) % stepCount : 0;
    return outIdx < count ? &table[outIdx] : fusionFinisher;
}

/** @brief 合体中にコンボの最後へ足す、素材の武器の締めの段を返す（合体していないか、素材に締めが無ければ nullptr） */
const MeleeAttackDef* MeleeComboController::FusionFinisherStep(bool airborne) const {
    if (fusionPartnerType_ < 0 || static_cast<size_t>(fusionPartnerType_) >= kWeaponTypeCount) {
        return nullptr;
    }
    const MeleeComboSet& partnerSet = GetMeleeComboSet(static_cast<WeaponType>(fusionPartnerType_), fusionPartnerBoss_);
    const ComboArray<MeleeAttackDef>& partnerCombo = airborne ? partnerSet.air : partnerSet.ground;
    if (partnerCombo.count <= 0) {
        return nullptr;
    }
    // 素材の締めを写し、締めの印を付けて出す（技の ID は素材のままなので、動きも素材の締めになる）
    // 写しは武器の種類と地上か空中かごとに1つずつ持ち、段を出している間も同じ場所を指し続けられるようにする
    static std::array<std::array<MeleeAttackDef, kWeaponTypeCount>, 2> sCopies {};
    MeleeAttackDef& copy = sCopies[airborne ? 1 : 0][static_cast<size_t>(fusionPartnerType_)];
    copy = partnerCombo.data[partnerCombo.count - 1];
    copy.finisher = true;
    return &copy;
}

/** @brief 攻撃入力を受け付ける */
bool MeleeComboController::TryAttack(WeaponType type, bool launcherInput, bool airborne) {
    // 固有技の連撃を出し切るまでは通常の攻撃入力で割り込ませない
    if (IsSequenceActive()) {
        return false;
    }
    // 武器が切り替わっていたらコンボは仕切り直し
    if (active_ != nullptr && type != type_) {
        Reset();
    }
    type_ = type;

    if (active_ != nullptr) {
        if (timer_ >= active_->cancelTime) {
            // キャンセル可能時間を過ぎていれば即座に次の段へ
            return StartNextStep(launcherInput, airborne);
        } else {
            // まだ振っている最中 → 先行入力としてバッファし、cancelTime に自動発動
            buffered_ = true;
            bufferedLauncher_ = launcherInput;
            bufferedAir_ = airborne;
        }
        return true;
    }

    // 攻撃していなければ最初の段を始める
    return StartNextStep(launcherInput, airborne);
}

/** @brief 次に出すべき段をすぐ始める（出せる段が無ければ false） */
bool MeleeComboController::StartNextStep(bool launcherInput, bool airborne) {
    int idx = 0;
    bool launcher = false;
    const MeleeAttackDef* next = NextStep(launcherInput, airborne, idx, launcher);
    if (next == nullptr) {
        return false;
    }
    StartStep(next, idx, airborne, launcher);
    return true;
}

/** @brief 指定した段を新しい攻撃としてセットアップし、進行タイマー・段番号・各種状態フラグをリセットする */
void MeleeComboController::StartStep(const MeleeAttackDef* def, int tableIdx, bool airMode, bool isLauncher) {
    // 開始した段を記録する。
    if (testCoverage::IsEnabled() && def != nullptr) {
        testCoverage::Cover("melee_step", def->id);
    }
    active_ = def;
    stepIdx_ = tableIdx;
    stepDisplay_ = isLauncher ? 0 : tableIdx + 1;
    airMode_ = airMode;
    launcherMode_ = isLauncher;
    timer_ = 0.0f;
    hitDone_ = false;
    extraHitsFired_ = 0;
    startPending_ = true;
    buffered_ = false;
    chainGraceTimer_ = 0.0f;
}

/** @brief 今のフレームに次の追加ヒットを出せるか */
bool MeleeComboController::CanFireExtraHit() const {
    // 打ち上げ技は追加ヒットのたびに浮かせ直してしまい、固有技の連撃は元から手数が多いので対象外
    if (extraHitsFired_ >= extraHits_ || launcherMode_ || active_->launcher || sequence_.data != nullptr) {
        return false;
    }
    const float nextHitTime = active_->hitTime + extraHitInterval_ * static_cast<float>(extraHitsFired_ + 1);
    return timer_ >= nextHitTime && timer_ < active_->duration;
}

/** @brief 1フレーム進める（ヒット発火・先行入力の消化・モーション終了処理） */
void MeleeComboController::Update(float dt) {
    justHit_ = false;
    justExtraHit_ = false;
    justStarted_ = false;
    lungeDelta_ = 0.0f;
    AdvanceStep(dt);
    // TryAttack()/StartSequence()でUpdate()より前に始まった段も、このフレームの開始として拾えるようにする
    justStarted_ = startPending_;
    startPending_ = false;
}

/** @brief Update()の本体。段の時間を進め、ヒット発火・先行入力の消化・連撃表の自動進行・終了処理を行う */
void MeleeComboController::AdvanceStep(float dt) {
    // 段が無い時は受付猶予だけを減らして終わる
    const std::optional<float> previousTime = AdvanceComboTime(active_ != nullptr, dt, timer_, chainGraceTimer_);
    if (!previousTime) {
        return;
    }
    const float prev = *previousTime;

    // 前進（hitTime までに lungeDist を移動し切る。空中は制御を残すため前進しない）
    if (!airMode_ && prev < active_->hitTime && active_->lungeDist > 0.0f) {
        lungeDelta_ = active_->lungeDist * easing::ProgressDuring(prev, timer_, active_->hitTime);
    }

    // ヒット発火
    if (!hitDone_ && timer_ >= active_->hitTime) {
        hitDone_ = true;
        justHit_ = true;
    } else if (hitDone_ && CanFireExtraHit()) {
        // 追加ヒットは本ヒットから一定間隔ごとに1フレーム1回ずつ出す
        ++extraHitsFired_;
        justHit_ = true;
        justExtraHit_ = true;
    }

    // 先行入力の消化
    if (buffered_ && timer_ >= active_->cancelTime) {
        int idx = 0;
        bool launcher = false;
        const MeleeAttackDef* next = NextStep(bufferedLauncher_, bufferedAir_, idx, launcher);
        if (next != nullptr) {
            StartStep(next, idx, bufferedAir_, launcher);
            return;
        }
        buffered_ = false;
    }

    // 連撃表を自動で進めている間は、段が終わるたびに次の段を出し、最後まで出し切ったら終える
    if (sequence_.data != nullptr && timer_ >= active_->duration) {
        const int next = stepIdx_ + 1;
        if (next < sequence_.count) {
            StartStep(&sequence_[next], next, airMode_, false);
        } else {
            sequence_ = { };
            active_ = nullptr;
        }
        return;
    }

    // モーション終了
    if (timer_ >= active_->duration) {
        // 打ち上げ技の後は仕切り直し、通常段は猶予内なら次の段へ繋がる
        chainGraceTimer_ = launcherMode_ ? 0.0f : kChainGrace;
        active_ = nullptr;
    }
}

/** @brief コンボを強制的に打ち切る（被弾・乱舞開始時など） */
void MeleeComboController::Reset() {
    active_ = nullptr;
    stepIdx_ = 0;
    stepDisplay_ = 0;
    timer_ = 0.0f;
    hitDone_ = false;
    extraHitsFired_ = 0;
    justHit_ = false;
    justExtraHit_ = false;
    justStarted_ = false;
    startPending_ = false;
    buffered_ = false;
    chainGraceTimer_ = 0.0f;
    lungeDelta_ = 0.0f;
    launcherMode_ = false;
    sequence_ = { };
}

/** @brief 進行中の段の経過割合（0〜1、段の長さに対する経過時間。攻撃していなければ0） */
float MeleeComboController::GetProgress() const {
    if (active_ == nullptr || active_->duration <= 0.0f) {
        return 0.0f;
    }
    return std::clamp(timer_ / active_->duration, 0.0f, 1.0f);
}

/** @brief 段を指定した時刻の姿勢で止めて見せる（モーション編集のプレビュー用） */
void MeleeComboController::SetPreviewPose(const MeleeAttackDef* def, float normalizedTime) {
    Reset();
    if (def == nullptr) {
        return;
    }
    // 見た目の計算（スイング・体の傾き・その場回転）は active_ と timer_ だけを読むので、それだけ合わせる
    active_ = def;
    timer_ = std::clamp(normalizedTime, 0.0f, 1.0f) * def->duration;
    hitDone_ = true; // プレビュー中にヒット扱いの処理が走らないようにする
}

/** @brief 連撃表を先頭から自動で最後まで出し切る（固有技用。途中の攻撃入力は受け付けない） */
void MeleeComboController::StartSequence(const ComboArray<MeleeAttackDef>& sequence) {
    Reset();
    if (sequence.count <= 0) {
        return;
    }
    sequence_ = sequence;
    StartStep(&sequence_[0], 0, false, false);
}

/** @brief 段の定義に従った体のその場回転（ラジアン、体の向きに足す） */
float MeleeComboController::GetBodyTurnOffset() const {
    if (active_ == nullptr || active_->bodyTurns == 0.0f) {
        return 0.0f;
    }
    // 振り抜きの終わりまでに回り切り、その後は正面へ戻った状態（整数回転なら見た目は元の向き）で構え直す
    const float strikeEnd = (std::min)(active_->hitTime * kStrikeEndHitRatio, active_->duration * kStrikeEndDurationRatio);
    const float t = easing::EaseOutCubic((std::min)(timer_ / strikeEnd, 1.0f));
    return active_->bodyTurns * gameConstants::kTwoPi * t;
}

/** @brief GetBodyLeanOffset用: 振りかぶり→振り抜き→構え直しの3相でfrom/toを補間する */
Vector3 MeleeComboController::BlendPhase(const Vector3& from, const Vector3& to) const {
    // 振りかぶり → 振り抜き → 構え直し の3相をヒットタイミング基準で組む
    const float windupEnd = active_->hitTime * kWindupEndRatio; // 振りかぶり完了
    const float strikeEnd = (std::min)(active_->hitTime * kStrikeEndHitRatio, active_->duration * kStrikeEndDurationRatio); // 振り抜き完了
    const float recoverBeg = active_->duration * kRecoverBeginRatio; // 構え直し開始

    auto lerp3 = [](const Vector3& a, const Vector3& b, float t) -> Vector3 {
        return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
    };
    const Vector3 neutral = { 0.0f, 0.0f, 0.0f };

    if (timer_ < windupEnd) {
        float t = easing::EaseOutQuad(timer_ / windupEnd);
        return lerp3(neutral, from, t);
    }
    if (timer_ < strikeEnd) {
        // 一番目立つ振り抜き。鋭さ重視で先に一気に動かす
        float t = easing::EaseOutCubic((timer_ - windupEnd) / (strikeEnd - windupEnd));
        return lerp3(from, to, t);
    }
    if (timer_ < recoverBeg) {
        return to;
    }
    float t = easing::EaseInOutQuad((std::min)((timer_ - recoverBeg) / (active_->duration - recoverBeg), 1.0f));
    return lerp3(to, neutral, t);
}
/** @brief 現在の体の傾きオフセットを返す（同じ振りかぶり→振り抜き→構え直しのタイミングで補間） */
Vector3 MeleeComboController::GetBodyLeanOffset() const {
    if (active_ == nullptr) {
        return { 0.0f, 0.0f, 0.0f };
    }
    return BlendPhase(active_->bodyLeanFrom, active_->bodyLeanTo);
}
} // namespace engine::game
