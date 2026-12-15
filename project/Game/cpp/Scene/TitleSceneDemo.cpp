/** @file TitleSceneDemo.cpp
 * @brief タイトルの自動戦闘デモの初期化と更新
 */
#include "TitleScene.h"
#include "CharacterVisuals.h"
#include "EngineContext.h"
#include "EnemyTuning.h"
#include "GameActions.h"
#include "GameConstants.h"
#include "GameRules.h"
#include "EnemyEffectLibrary.h"
#include "HitEffectLibrary.h"
#include "ModelManager.h"
#include "RunData.h"
#include "SaveData.h"
#include "SceneFlow.h"
#include "SceneManager.h"
#include "SceneShared.h"
#include "SlashMark.h"
#include "StageEditor.h"
#include "TitleDemoTuning.h"
#include "UILayout.h"
#include "SkinnedObject3d.h"
#include "SrvManager.h"
#include "WeaponManager.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cfloat>
#include <numbers>
#include <random>
#ifdef USE_IMGUI
#include <imgui.h>
#endif
using namespace engine::graphics;

namespace engine::game {
namespace {
/** @brief 武器を替えるまでの段数と固有技を押す段 */
struct DemoCombo {
    int length;
    int skillStep;
};

/** @brief 武器に対応するデモの手順を返す */
DemoCombo ComboFor(WeaponType type) {
    static constexpr DemoCombo kCombos[kWeaponTypeCount] = {
        {4, 3}, {3, -1}, {2, 1}, {5, 0}, {3, -1}, {3, -1}, {3, -1}, {3, -1}
    };
    const size_t index = static_cast<size_t>(type);
    return index < std::size(kCombos) ? kCombos[index] : DemoCombo{3, -1};
}
} // namespace

/** @brief デモの敵が床の上に立つ高さ（床の上面＋敵の足元のオフセット）を返す */
float TitleScene::DemoEnemyGroundY() const {
    return TitleDemoTune().groundY + kNormalRigVisual.offsetY + EnemyTuning::GetInstance()->Basic().corpseFootOffset;
}

/** @brief 背景デモの初期化（3D共通設定・プレイヤー・足場ブロック・武器全解放） */
void TitleScene::InitializeDemo() {
    // 3D描画の共通設定を作り、カメラを闘技場の固定位置へ置く
    BuildRenderFoundation(dxCommon_, engine::Services().srvManager,
        { modelCommon_, objectCommon_, shadowManager_, camera_ });

    const TitleDemoTuning& tune = TitleDemoTune();
    demoCameraX_ = tune.cameraX;
    camera_->SetTranslate({ demoCameraX_, tune.cameraY, gameConstants::kCameraDistanceZ });

    // プレイヤーは闘技場の範囲から出ないようにして開始位置に置く
    player_ = std::make_unique<Player>();
    player_->Initialize(modelCommon_.get());
    player_->SetHorizontalBounds(tune.arenaMinX, tune.arenaMaxX);
    player_->SetPosition({ tune.startX, tune.groundY, 0.0f });
    player_->RefreshVisualTransforms();

    // パーティクルの設定と背景の天球
    particleManager_ = engine::Services().particles;
    sceneShared::CreateParticleGroupsFromJson(particleManager_, "Resources/particles/gameplay.json");
    SlashMark::GetInstance()->Initialize(spriteCommon_.get());

    skydome_ = CreateStageSky(modelCommon_.get(), camera_.get());

    // 床と背景のビルはレベルJSON（Resources/Levels/title.json）に置き、F2のステージエディタで編集する

    // 的は初期配置の表どおりに置き、番号ごとに揺れ・速さ・攻撃間隔をずらす
    demoEnemyWeapons_ = GameRules::GetInstance()->EnemyWeaponCandidates(false, WeaponType::kSword);
    demoFeel_.Initialize(dxCommon_, engine::Services().srvManager);
    demoBladeFlash_.Initialize(dxCommon_);
    const float enemyGroundY = DemoEnemyGroundY();
    demoDummies_.clear();
    int dummyIndex = 0;
    for (const TitleDemoInitialDummy& initial : tune.initialDummies) {
        const float order = static_cast<float>(dummyIndex);
        DemoDummy dummy;
        dummy.x = initial.x;
        dummy.airborne = initial.airborne;
        dummy.baseY = enemyGroundY + (dummy.airborne ? tune.dummyAirborneHeight : 0.0f);
        dummy.currentY = dummy.baseY;
        dummy.bobPhase = order * tune.dummyBobPhaseStep;
        dummy.bobSpeed = tune.dummyBobSpeedBase + order * tune.dummyBobSpeedStep;
        dummy.moveSpeed = tune.dummyMoveSpeedBase + order * tune.dummyMoveSpeedStep;
        dummy.attackCooldown = tune.dummyAttackCooldownBase + order * tune.dummyAttackCooldownStep;
        dummy.enemy = std::make_unique<EnemyEntity>();
        dummy.enemy->PrepareScriptedWeapons(modelCommon_.get(), {dummy.x, dummy.currentY, 0.0f}, demoEnemyWeapons_);
        SpawnDemoDummy(dummy);
        demoDummies_.push_back(std::move(dummy));
        ++dummyIndex;
    }
    // 狙い・攻撃・移動の進み具合を最初に戻す
    demoTargetIndex_ = 0;
    demoAttackTimer_ = 0.0f;
    demoTravelTimer_ = 0.0f;
    demoMoveTrickUsed_ = false;
    demoBackstepTimer_ = 0.0f;

    // デモでは全武器を披露するため、実際の解放状況は退避しておいて終了時に必ず戻す
    // （Reset()せずUnlockAll()すると装備選択には影響しない＝CONTINUE直前でも安全）
    weaponManagerSnapshot_ = WeaponManager::GetInstance()->SaveSnapshot();
    WeaponManager::GetInstance()->UnlockAll();
    demoWeaponIndex_ = 0;
    if (!WeaponManager::GetInstance()->GetList().empty()) {
        WeaponManager::GetInstance()->EquipForDemo(WeaponManager::GetInstance()->GetList()[0].type);
    }
}

/** @brief デモ1フレームぶんの判断材料と、プレイヤーに押させるボタン */
struct TitleScene::DemoFrame {
    float playerX = 0.0f; ///< このフレーム開始時のプレイヤーのX座標
    DemoDummy* target = nullptr; ///< 狙っている的（いなければnullptr）
    float targetDeltaX = 0.0f; ///< プレイヤーから的までのX方向の差
    bool hit = false;
    bool finisher = false;
    bool inRange = false; ///< 的が攻撃の間合いに入っているか
    bool walkingRight = false; ///< 右へ歩かせるか
    bool walkingLeft = false; ///< 左へ歩かせるか
    bool dodgeAwayFromTarget = false; ///< 回避を的から離れる向きに出すか
    std::array<bool, static_cast<size_t>(GameAction::kCount)> pressed {}; ///< 押させるボタン（GameActionの並び順）

    /** @brief ボタンを押す（on=falseで離す） */
    void Press(GameAction action, bool on = true) {
        pressed[static_cast<size_t>(action)] = on;
    }
    /** @brief ボタンを押させることにしたか */
    bool IsPressed(GameAction action) const {
        return pressed[static_cast<size_t>(action)];
    }
};

/** @brief 背景デモを1フレーム進める（Inputのアクションオーバーライドでプレイヤーを自動操作する） */
void TitleScene::UpdateDemo() {
    const TitleDemoTuning& tune = TitleDemoTune();
    const float arenaLeft = tune.arenaMinX + tune.arenaEdgeMargin;
    const float arenaRight = tune.arenaMaxX - tune.arenaEdgeMargin;
    // 倒された敵は戦闘範囲の外から個別に復帰する、ほかの状態は巻き戻さず、
    // タイトル表示中はひと続きの戦闘としてデモを動かし続ける
    demoEscalation_.Update(gameConstants::kFrameDeltaTime);
    RespawnDefeatedDummies(arenaLeft, arenaRight);

    // 敵を動かしてから、プレイヤーが狙う的と間合いを決める
    DemoFrame frame;
    frame.playerX = player_->GetPosition().x;
    UpdateDummyBehavior(frame.playerX);
    frame.target = SelectNearestDummy(frame.playerX);
    // 回避中は回避方向を向いたままにする、前転モーションのまま後ろへ動くと滑って見える
    if (frame.target != nullptr && !player_->IsDodging()) {
        player_->FaceTarget({ frame.target->x, frame.target->currentY, 0.0f });
    }
    frame.inRange = frame.target != nullptr && std::abs(frame.target->x - frame.playerX) <= tune.approachStopDistance;
    frame.targetDeltaX = frame.target != nullptr ? frame.target->x - frame.playerX : 0.0f;
    frame.walkingRight = frame.target != nullptr && !frame.inRange && frame.targetDeltaX > 0.0f;
    frame.walkingLeft = frame.target != nullptr && !frame.inRange && frame.targetDeltaX < 0.0f;

    // 移動の判断→攻撃の判断の順に押すボタンを決め、プレイヤーへ渡す
    DecideDemoMovement(frame);
    UpdateDemoAttack(frame);
    ApplyDemoInput(frame);

    player_->Update(input_);
    // 攻撃の踏み込みは通常移動のクランプ後に加算されるため、描画前にも舞台内へ収める
    Vector3 playerPosition = player_->GetPosition();
    playerPosition.x = std::clamp(playerPosition.x, arenaLeft, arenaRight);
    player_->SetPosition(playerPosition);
    player_->RefreshVisualTransforms();
    SeparateDummies();

    // 刃の軌跡と現在武器の手応えを先に更新してから命中演出を出す
    UpdateDemoWeaponEffects();
    if (frame.hit) {
        EmitDemoHitEffects(frame);
    }
    UpdateDummyVisuals();
    SlashMark::GetInstance()->Update(gameConstants::kFrameDeltaTime);

    // 闘技場を固定カメラで映して独立した敵の動きを見やすくする
    demoCameraX_ = tune.cameraX;
    camera_->SetTranslate({ demoCameraX_, tune.cameraY, gameConstants::kCameraDistanceZ });

    skydome_->Update(camera_.get());

    // 影の行列を更新して全部のモデルへ渡す
    shadowManager_->Update(objectCommon_->GetLightDirection());
    Object3d::SetLightViewProjection(shadowManager_->GetLightViewProjection());
}

/** @brief 最も近い生きている的を狙いに決める */
TitleScene::DemoDummy* TitleScene::SelectNearestDummy(float playerX) {
    // デモのプレイヤーは最も近い生存中の敵に反応する
    demoTargetIndex_ = -1;
    float closestDistance = FLT_MAX;
    for (int i = 0; i < static_cast<int>(demoDummies_.size()); ++i) {
        if (demoDummies_[i].defeated) {
            continue;
        }
        const float distance = std::abs(demoDummies_[i].x - playerX);
        if (distance < closestDistance) {
            closestDistance = distance;
            demoTargetIndex_ = i;
        }
    }
    return demoTargetIndex_ >= 0 ? &demoDummies_[demoTargetIndex_] : nullptr;
}

/** @brief 敵の攻撃の回避・攻撃間の後退・道中のジャンプや回避を決める */
void TitleScene::DecideDemoMovement(DemoFrame& frame) {
    const TitleDemoTuning& tune = TitleDemoTune();
    const float arenaLeft = tune.arenaMinX + tune.arenaEdgeMargin;
    const float arenaRight = tune.arenaMaxX - tune.arenaEdgeMargin;
    // 的がいない間は中央へ戻り、次の的をどちらから来ても迎えられるようにする
    if (frame.target == nullptr) {
        const float toCenter = (arenaLeft + arenaRight) * 0.5f - frame.playerX;
        frame.walkingRight = toCenter > tune.centerReturnDeadzone;
        frame.walkingLeft = toCenter < -tune.centerReturnDeadzone;
    }
    // 端の近くでは的から離れる向きへ下がらない（下がり続けて端に張り付くのを防ぐ）
    const bool retreatBlocked = frame.targetDeltaX < 0.0f
        ? frame.playerX > arenaRight - tune.wallAvoidDistance
        : frame.playerX < arenaLeft + tune.wallAvoidDistance;
    // 近くの敵が攻撃の当たる瞬間に入っていたら、的から離れる向きへ回避する（連続で回避しないよう待ち時間を置く）
    demoEnemyDodgeCooldown_ = (std::max)(0.0f,
        demoEnemyDodgeCooldown_ - gameConstants::kFrameDeltaTime);
    if (frame.target != nullptr && demoEnemyDodgeCooldown_ <= 0.0f && !retreatBlocked) {
        for (const auto& enemy : demoDummies_) {
            const bool incomingStrike = !enemy.defeated
                && enemy.attackAnimTimer > tune.incomingStrikeWindowStart && enemy.attackAnimTimer < tune.incomingStrikeWindowEnd
                && std::abs(enemy.x - frame.playerX) < tune.incomingStrikeRange;
            if (incomingStrike) {
                frame.Press(GameAction::kDodge);
                frame.dodgeAwayFromTarget = true;
                demoEnemyDodgeCooldown_ = tune.enemyDodgeCooldown;
                break;
            }
        }
    }
    demoBackstepTimer_ = retreatBlocked ? 0.0f : (std::max)(demoBackstepTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
    if (demoBackstepTimer_ > 0.0f) {
        // 対象から離れる方向へ短くステップする
        frame.walkingRight = frame.targetDeltaX < 0.0f;
        frame.walkingLeft = frame.targetDeltaX >= 0.0f;
    }
    if (!frame.walkingRight && !frame.walkingLeft) {
        return;
    }
    demoTravelTimer_ += gameConstants::kFrameDeltaTime;
    // 空中敵へ高度を合わせる時だけジャンプする、地上敵には回避接近を混ぜる
    /** @brief 的との距離と高さから接近アクションを選ぶ規則 */
    struct MoveTrick {
        bool (*applies)(const DemoDummy& target, float distance);
        GameAction action;
    };
    static constexpr MoveTrick kMoveTricks[] = {
        {
            [](const DemoDummy& t, float distance) {
                return t.airborne && distance <= TitleDemoTune().jumpToAirborneRange;
            }, GameAction::kJump
        },
        {
            [](const DemoDummy& t, float distance) {
                return !t.airborne && distance > TitleDemoTune().dodgeApproachMinDistance;
            }, GameAction::kDodge
        },
    };
    // 移動を始めて少し経ったら、1区間に1回だけ当てはまった接近アクションを出す
    if (!demoMoveTrickUsed_ && demoTravelTimer_ >= tune.moveTrickDelay && frame.target != nullptr) {
        for (const MoveTrick& trick : kMoveTricks) {
            if (trick.applies(*frame.target, std::abs(frame.targetDeltaX))) {
                frame.Press(trick.action);
                demoMoveTrickUsed_ = true;
                break;
            }
        }
    }
}

/** @brief 間合いに入った的へコンボを振り、命中演出を出して最後の段で撃破する */
void TitleScene::UpdateDemoAttack(DemoFrame& frame) {
    const TitleDemoTuning& tune = TitleDemoTune();
    DemoDummy* target = frame.target;
    const bool heightAligned = target != nullptr
        && (target->airborne
            || std::abs(player_->GetPosition().y - target->currentY) <= tune.hitHeightTolerance);
    if (target == nullptr || !frame.inRange || !heightAligned || demoBackstepTimer_ > 0.0f) {
        return;
    }
    // 一定間隔ごとの瞬間を攻撃1段として武器のコンボ段数まで数える
    demoAttackTimer_ += gameConstants::kFrameDeltaTime;
    const DemoCombo style = ComboFor(WeaponManager::GetInstance()->GetCurrent().type);
    const int attackCount = style.length;
    const float pulseInterval = (std::max)(tune.attackPulseInterval, gameConstants::kFrameDeltaTime);
    const int pulseIndex = static_cast<int>(demoAttackTimer_ / pulseInterval);
    const bool onPulseFrame = std::fmod(demoAttackTimer_, pulseInterval) < gameConstants::kFrameDeltaTime;
    if (onPulseFrame && pulseIndex < attackCount) {
        frame.Press(pulseIndex == style.skillStep ? GameAction::kSkill : GameAction::kAttack);
        frame.hit = true;
        frame.finisher = pulseIndex + 1 == attackCount;
        // 連打の合間に一歩引いて再接近させ、棒立ちコンボにならないようにする
        if (pulseIndex + 1 < attackCount && ((pulseIndex + demoTargetIndex_) % 2) != 0) {
            demoBackstepTimer_ = tune.backstepSeconds;
        }
    }
    // コンボを振り切ったら撃破する
    if (pulseIndex >= attackCount) {
        DefeatDemoTarget(frame);
    }
}

/** @brief 攻撃1段ぶんの命中演出を出す */
void TitleScene::EmitDemoHitEffects(const DemoFrame& frame) {
    if (!particleManager_ || frame.target == nullptr || !frame.target->enemy) {
        return;
    }
    // 攻撃の踏み込み途中で当たったら敵の踏み込みも止めてのけぞりを見せる
    frame.target->attackAnimTimer = 0.0f;
    frame.target->lungeOffset = 0.0f;
    auto& enemy = *frame.target->enemy;
    gamePlayScene::WeaponEnemyHit hit;
    hit.skill = frame.IsPressed(GameAction::kSkill);
    hit.melee = !hit.skill;
    hit.attack = player_->GetActiveMeleeAttack();
    hit.comboFinisher = frame.finisher && hit.melee;
    hit.blowAway = hit.comboFinisher || hit.skill;
    // 撃破の段数は台本で数えて命中ごとの白い光と硬直を敵に渡す
    enemy.TakeDamageScaled(0.0f);
    auto effects = WeaponEffects();
    effects.ApplyReaction(enemy, hit, false);
    effects.EmitWeaponEnemyHitEffects(enemy.GetPosition(), hit);
}

/** @brief 狙っていた的を撃破して退場させ、次の的と次の武器へ切り替える */
void TitleScene::DefeatDemoTarget(DemoFrame& frame) {
    const TitleDemoTuning& tune = TitleDemoTune();
    DemoDummy* target = frame.target;
    // 倒れた体が着地してから復帰までの時間を数える
    std::uniform_real_distribution<float> respawnDelayDist(tune.respawnDelayMin, tune.respawnDelayMax);
    target->defeated = true;
    target->respawnTimer = respawnDelayDist(demoRng_);
    target->enemy->TakeDamage(target->enemy->GetHp());
    target->enemy->DropCorpseTo(DemoEnemyGroundY(), false);
    WeaponEffects().EmitDefeat(target->enemy->GetPosition(), EnemyEffectLibrary::KindOf(*target->enemy));
    // 次の的へ向かうので、狙いと接近・攻撃の進み具合を最初に戻す
    demoTargetIndex_ = -1;
    demoAttackTimer_ = 0.0f;
    demoTravelTimer_ = 0.0f;
    demoMoveTrickUsed_ = false;
    // 敵を1体倒すたびに武器を切り替え、同じコンボを連続して見せない
    auto* wm = WeaponManager::GetInstance();
    const int weaponCount = wm->GetCount();
    if (weaponCount > 0) {
        demoWeaponIndex_ = (demoWeaponIndex_ + 1) % weaponCount;
        wm->EquipForDemo(wm->GetList()[demoWeaponIndex_].type);
    }
}

/** @brief 決めたボタンをInputのアクションオーバーライドへ書き込む */
void TitleScene::ApplyDemoInput(DemoFrame& frame) {
    frame.Press(GameAction::kMoveRight, frame.walkingRight);
    frame.Press(GameAction::kMoveLeft, frame.walkingLeft);
    // 回避は移動入力が無いと向いている方向の逆へ下がるので、進みたい側の移動入力も押して向きを決める
    if (frame.IsPressed(GameAction::kDodge)) {
        const bool moveRight = frame.dodgeAwayFromTarget ? frame.targetDeltaX < 0.0f : frame.targetDeltaX >= 0.0f;
        frame.Press(moveRight ? GameAction::kMoveRight : GameAction::kMoveLeft);
    }
    // 実機の入力に一切左右されないよう、全アクションを毎フレーム明示的に指定する
    for (size_t i = 0; i < frame.pressed.size(); ++i) {
        input_->SetActionOverride(static_cast<GameAction>(i), frame.pressed[i]);
    }
}

/** @brief 装備中の武器が常に出している軌跡を出す */
void TitleScene::UpdateDemoWeaponEffects() {
    auto effects = WeaponEffects();
    effects.UpdateWeaponTrail(0);
    const auto* wm = WeaponManager::GetInstance();
    const Vector4 weaponColor = wm->HasEquippedWeapon()
        ? ColorFromArray(wm->GetCurrent().effectColor)
        : HitEffectLibrary::GetInstance()->Color("unarmed_trail");
    demoFeel_.SetAwakened(player_->IsAwakened());
    demoFeel_.Update(*player_, weaponColor, camera_.get(), true);
    effects.EmitComboHitParticles(player_->GetPosition());
    effects.EmitWeaponSkillCastParticles(player_->GetPosition());
    demoBladeFlash_.Update(gameConstants::kFrameDeltaTime, camera_.get());
}

/** @brief デモの粒子と刃の描画先を渡す */
WeaponCombatEffects TitleScene::WeaponEffects() {
    return { player_.get(), particleManager_, nullptr, demoRng_, &demoEscalation_, &demoFeel_, demoBladeFlash_, camera_.get(), false };
}


} // namespace engine::game
