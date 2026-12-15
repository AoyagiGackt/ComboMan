/**
 * @file EnemyEntity.cpp
 * @brief 武器を持つ敵（EnemyEntity）の動き方・攻撃の状態・被弾・描画の実装
 */
#include "EnemyEntity.h"
#include "AnimationBlendTuning.h"
#include "EngineContext.h"
#include "BossExecutionTuning.h"
#include "CharacterVisuals.h"
#include "GameConstants.h"
#include "GravityBody.h"
#include "GroundSupport.h"
#include "ModelManager.h"
#include "TimeManager.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
using namespace engine::graphics;

namespace engine::game {
namespace {

/** @brief 敵が持つ武器種ごとの攻撃の性質（時間とダメージはEnemyTuningのどの項目を使うか） */
struct EnemyAttackProfile {
    bool melee; ///< 近接で殴るか（falseなら投擲＝遠隔）
    float BasicEnemyTuning::* telegraph; ///< 予備動作の長さ
    float BasicEnemyTuning::* recovery; ///< 攻撃後の隙
    int BasicEnemyTuning::* damage; ///< 与えるダメージ
};
constexpr EnemyAttackProfile kStandardAttack = { true, &BasicEnemyTuning::attackTelegraph, &BasicEnemyTuning::attackInterval, &BasicEnemyTuning::attackDamage };
constexpr EnemyAttackProfile kDaggerAttack = { true, &BasicEnemyTuning::daggerTelegraph, &BasicEnemyTuning::daggerRecovery, &BasicEnemyTuning::attackDamage };
constexpr EnemyAttackProfile kSpearAttack = { false, &BasicEnemyTuning::spearTelegraph, &BasicEnemyTuning::spearRecovery, &BasicEnemyTuning::attackDamage };
constexpr EnemyAttackProfile kHeavyAttack = { true, &BasicEnemyTuning::heavyTelegraph, &BasicEnemyTuning::heavyRecovery, &BasicEnemyTuning::heavyAttackDamage };
constexpr EnemyAttackProfile kThrowAttack = { false, &BasicEnemyTuning::attackTelegraph, &BasicEnemyTuning::attackInterval, &BasicEnemyTuning::attackDamage };
// WeaponTypeの並び順
constexpr EnemyAttackProfile kAttackProfiles[] = {
    kStandardAttack, // Sword
    kSpearAttack, // Spear
    kHeavyAttack, // Hammer
    kDaggerAttack, // Dagger
    kThrowAttack, // Ball
    kStandardAttack, // Greatsword
    kStandardAttack, // Scythe
    kHeavyAttack, // Axe
};

/** @brief 武器の種類に合った敵の攻撃パラメーターを表から返す */
const EnemyAttackProfile& AttackProfileOf(WeaponType type) {
    const size_t index = static_cast<size_t>(type);
    return index < std::size(kAttackProfiles) ? kAttackProfiles[index] : kStandardAttack;
}

constexpr const char* kDefaultMeleeImpact = "enemy_swing"; // 動き方に手応えの指定が無い時の名前

/** @brief 動き方の距離の値が負なら共通の値を使う */
float OrBase(float value, float base) {
    return value >= 0.0f ? value : base;
}


}

/** @brief 動き方を基本の敵にして攻撃状態を待機に戻して初期化する */
EnemyEntity::EnemyEntity()
    : archetype_(&FindArchetype("basic")) {
    ResetAttackState();
}

/** @brief 近接で殴ってくる敵か（槍とボールは投擲＝遠隔扱い） */
bool EnemyEntity::IsMeleeAttacker() const {
    return fightStyle_->ResolveMelee(AttackProfileOf(weaponType_).melee);
}

/** @brief 武器の動き方に距離があればそれを無ければ共通の距離を返す */
float EnemyEntity::GetMeleeReach() const {
    return OrBase(fightStyle_->reach, EnemyTuning::GetInstance()->Basic().meleeReach);
}

/** @brief 武器の動き方に手応えの指定が無ければ既定の名前を返す */
const char* EnemyEntity::GetMeleeImpactName() const {
    return fightStyle_->impact.empty() ? kDefaultMeleeImpact : fightStyle_->impact.c_str();
}

/** @brief 攻撃がヒットした際に与えるダメージ量を返す */
int EnemyEntity::GetAttackDamage() const {
    // 倍率を掛けても、当たったのに無傷にはならないよう最低1にする
    const int base = EnemyTuning::GetInstance()->Basic().*AttackProfileOf(weaponType_).damage;
    return (std::max)(1, static_cast<int>(std::round(static_cast<float>(base) * damageScale_)));
}

//  Archetype（敵の動き方）


/** @brief 地上で武器を使って攻撃する基本の敵の動き方 */
class EnemyEntity::BasicArchetype : public IArchetype {
public:
    /** @brief 基本の敵の色を返す */
    Vector4 Color() const override {
        return kDefaultArchetypeColor;
    }
    /** @brief 装備の色に代えて動き方ごとの色を使用するか返す */
    bool HasOwnColor() const override {
        return false;
    }
};
/** @brief 持ち場の高さで浮遊する敵の動き方 */
class EnemyEntity::FlyingArchetype : public IArchetype {
public:
    /** @brief 飛ぶ敵の色を返す */
    Vector4 Color() const override {
        return kFlyingColor;
    }
    /** @brief 持ち場の高さで浮遊する動き方か返す */
    bool Hovers() const override {
        return true;
    }
};
/** @brief 自分から攻撃せず周囲の味方を回復する敵の動き方 */
class EnemyEntity::HealerArchetype : public IArchetype {
public:
    /** @brief 回復役の敵の色を返す */
    Vector4 Color() const override {
        return kHealerColor;
    }
    /** @brief 自分から攻撃を開始する動き方か返す */
    bool Attacks() const override {
        return false;
    }
    /** @brief 周囲の味方を回復する動き方か返す */
    bool HealsAllies() const override {
        return true;
    }
};


/** @brief 名前に対応する動き方を返す（未知の名前はbasic） */
const EnemyEntity::IArchetype& EnemyEntity::FindArchetype(const std::string& name) {
    static const BasicArchetype kBasic;
    static const FlyingArchetype kFlying;
    static const HealerArchetype kHealer;
    static const std::pair<const char*, const IArchetype*> kArchetypes[] = {
        { "basic", &kBasic },
        { "flying", &kFlying },
        { "healer", &kHealer },
    };
    for (const auto& [archetypeName, archetype] : kArchetypes) {
        if (name == archetypeName) {
            return *archetype;
        }
    }
    return kBasic;
}

/** @brief 動き方の名前（レベルJSONのspawnType）が空を飛ぶ動き方か（エディタの配置チェック用） */
bool EnemyEntity::IsFlyingArchetype(const std::string& archetype) {
    return FindArchetype(archetype).Hovers();
}

/** @brief 敵の動き方（"basic" "flying" "healer"）を設定して動き方ごとの色に塗る */
void EnemyEntity::SetArchetype(const std::string& archetype) {
    archetype_ = &FindArchetype(archetype);
    SetColor(archetype_->Color());
}

/** @brief モデルを生成しワールド座標を設定して初期化する */
void EnemyEntity::Initialize(ModelCommon* modelCommon, const Vector3& startPos, WeaponType weaponType, bool stageBoss, const std::string& monsterKind) {
    pos_ = startPos;
    // 出てきたフレームにUpdate()を通らず壁の判定へ来ても、原点から動いてきたと見なさないよう、動く前の位置もここにそろえる
    previousX_ = startPos.x;
    spawnX_ = startPos.x;
    spawnY_ = startPos.y;
    weaponType_ = weaponType;
    // ステージのボスは技ごとの動きを別に持つので、武器で決まる雑魚の動き方は使わない
    fightStyle_ = stageBoss ? &EnemyFightStyle::Neutral() : &EnemyFightStyle::For(weaponType);
    SelectPattern();
    ResetAttackState();
    attackTimer_ = 0.0f;
    justFiredAttack_ = false;

    // 体は持っている武器とボスかどうかで選ぶ（生成した後に差し替えると描画中の資源を捨てることになるので、ここで決める）
    body_ = enemyBody::Choose(weaponType, stageBoss);
    // 骨付きの体を持つモンスターは、静止モデルの初期姿勢のまま出ないよう、その体を最初から選ぶ
    if (const EnemyVisualTuning* monsterLook = monsterKind.empty() ? nullptr : EnemyTuning::GetInstance()->FindVisual(monsterKind)) {
        if (const EnemyBodyDef* monsterBody = monsterLook->body.empty() ? nullptr : enemyBody::Find(monsterLook->body)) {
            body_ = *monsterBody;
        }
    }
    // 斬った時の破片に使う、休みの姿勢の形
    model_ = engine::Services().models->GetOrLoad(modelCommon, body_.shape, body_.texture);
    skinCommon_ = SkinnedObject3d::CreateSharedCommon(modelCommon);
    animatedModel_ = engine::Services().models->GetOrLoadSkinned(
        modelCommon->GetDxCommon(), body_.ModelPath(), body_.texture);
    object_ = std::make_unique<SkinnedObject3d>();
    object_->Initialize(skinCommon_.get());
    object_->SetModel(animatedModel_);
    object_->SetSkeleton(enemyBody::CreateSkeleton(body_));
    idleAnimation_ = enemyBody::LoadAnimation(body_, body_.idle);
    runAnimation_ = enemyBody::LoadAnimation(body_, body_.run);
    attackAnimation_ = enemyBody::LoadAnimation(body_, body_.attack);
    // ボスの技の動きが使うアニメもここで先に読んでおく
    if (body_.knightMotions) {
        PreloadKnightAnimations();
    } else {
        enemyBody::PreloadMotionAnimations(body_);
    }
    // 最初は待機のアニメ（AIを止めた開始演出の間に、走るアニメのまま足踏みしないように）
    object_->SetAnimation(idleAnimation_);
    animationState_ = VisualAnim::kIdle;
    object_->SetEnableLighting(true);
    object_->SetScale({ kBodyScale * body_.scale, kBodyScale * body_.scale, kBodyScale * body_.scale });
    object_->SetPosition(VisualPosition());
    object_->Update();

    // 手に持たせる武器の見た目は、プレイヤーが手に入れた時と同じモデルにする（落とした物と手に入る物の見た目をそろえる）
    // 表に無い種類は表の先頭（剣）を使う
    const HeldWeaponVisual* visual = &kHeldWeaponVisuals[0];
    for (const HeldWeaponVisual& candidate : kHeldWeaponVisuals) {
        if (candidate.type == weaponType) {
            visual = &candidate;
            break;
        }
    }
    // 大きさはプレイヤーの手に持つ大きさに比率を掛け、向きの補正もプレイヤーと同じにする
    weaponScale_ = { visual->gripScale.x * kEnemyWeaponScaleRatio, visual->gripScale.y * kEnemyWeaponScaleRatio,
        visual->gripScale.z * kEnemyWeaponScaleRatio };
    baseWeaponScale_ = weaponScale_;
    weaponBaseYaw_ = visual->gripRotate.y;
    weaponModel_ = engine::Services().models->GetOrLoad(modelCommon, visual->modelPath, visual->texturePath);
    weaponObject_ = std::make_unique<Object3d>();
    weaponObject_->Initialize(modelCommon);
    weaponObject_->SetModel(weaponModel_);
    weaponObject_->SetEnableLighting(true);
    weaponObject_->SetScale(HeldWeaponScale());
    PlaceWeapon(VisualPosition());
    weaponObject_->SetRotation({ 0.0f, (facingSign_ >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi) + weaponBaseYaw_, kWeaponRestTilt });
    weaponObject_->Update();
}

/** @brief ノックバック・踏み込み・構え・歩きのどれかで横へ動かす（歩いたらtrue） */
bool EnemyEntity::UpdateHorizontalMove(float playerX) {
    const BasicEnemyTuning& tuning = EnemyTuning::GetInstance()->Basic();
    // 横移動: ノックバック中はその勢いで滑り、そうでなければ条件付きでプレイヤーへ歩く
    bool walkedThisFrame = false;
    walkDirX_ = 0.0f;
    if (std::abs(knockVelX_) > kKnockbackStopSpeed) {
        pos_.x += knockVelX_ * (slowTimer_ > 0.0f ? tuning.knockbackSlowMultiplier : 1.0f);
        knockVelX_ *= tuning.knockbackDecay;
    } else if (dashTimer_ > 0.0f) {
        const float stepTime = pattern_ ? (std::min)(dashTimer_, gameConstants::kFrameDeltaTime) : gameConstants::kFrameDeltaTime;
        pos_.x += dashSpeed_ * stepTime;
        dashTimer_ -= gameConstants::kFrameDeltaTime;
    } else if (preparation_ != Preparation::kNone) {
        const float step = pattern_->HoldStep(*this, playerX);
        pos_.x += step;
        walkedThisFrame = step != 0.0f;
        walkDirX_ = walkedThisFrame ? std::copysign(1.0f, step) : 0.0f;
    } else if (!defeated_ && !isLaunched_ && !IsInHitstun() && attackState_->IsIdle()) {
        // 予備動作/攻撃中やノックバック中は歩かせない、プレイヤーが持ち場に近づいてくるまでは待機して
        // 近づいてきたら間合いの外にいる間だけ追うが、持ち場から離れすぎたら止まる（全員が団子にならないように）
        // 持ち場に縛らない敵（戦いが始まったステージのボス）は、どこまでも追う（壁と足場の端はシーンが止める）
        const bool playerNearPost = chaseUnleashed_ || std::abs(playerX - spawnX_) <= tuning.aggroRange;
        const bool withinLeash = chaseUnleashed_ || std::abs(pos_.x - spawnX_) < tuning.leashDistance;
        const float dx = playerX - pos_.x;
        // プレイヤーが高い所にいる時は、壁を登れるよう間合いの中でも近づく
        const bool playerAbove = hasTargetHeight_ && targetY_ - pos_.y > tuning.climbChaseHeight;
        const float stopDistance = playerAbove ? tuning.climbChaseStopDistance : OrBase(fightStyle_->stopDistance, tuning.engageRange);
        const float speed = tuning.approachSpeed * fightStyle_->approachSpeedScale * speedScale_ * statusSpeedScale_;
        const float keepAwayStep = speed * fightStyle_->keepAwaySpeedScale;
        if (playerNearPost && withinLeash && std::abs(dx) > stopDistance) {
            walkDirX_ = dx > 0.0f ? 1.0f : -1.0f;
            pos_.x += walkDirX_ * speed;
            walkedThisFrame = true;
        } else if (playerNearPost && !playerAbove && ShouldKeepAway(dx, keepAwayStep)) {
            // 長い武器の敵は懐に入られたら下がり、自分の間合いで次の攻撃を出す
            walkDirX_ = dx > 0.0f ? -1.0f : 1.0f;
            pos_.x += walkDirX_ * keepAwayStep;
            walkedThisFrame = true;
        }
    }
    return walkedThisFrame;
}

/** @brief 打ち上げ中の落下と、飛ぶ種類の上下の揺れを進める */
void EnemyEntity::UpdateVerticalMove() {
    const BasicEnemyTuning& tuning = EnemyTuning::GetInstance()->Basic();
    // 打ち上げ中だけ重力で落として着地したら着地した瞬間として知らせる
    if (isLaunched_) {
        airComboTimer_ = (std::max)(airComboTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
        const float gravity = airComboTimer_ > 0.0f ? tuning.gravity * tuning.airComboGravityScale : tuning.gravity;
        // 床に着く直前の落ちる速さ（速く落ちてきた吹き飛びは床で跳ねる）
        const float fallSpeed = -(velY_ - gravity);
        // ceilingYは天井の下面なので、頭がそこで止まるよう体の高さの分だけ下で止める（足元で止めると頭が天井に埋まり、端の壁の上も越えてしまう）
        const float headroomY = (std::max)(tuning.ceilingY - WallBodyHeight(EnemyTuning::GetInstance()->Separation().wallBandTop), launchOriginY_);
        if (ApplyGravityAndClampY(pos_.y, velY_, gravity, launchOriginY_, headroomY, kCeilingBounceFactor)
            && !TryFloorBounce(fallSpeed)) {
            isLaunched_ = false;
            justLanded_ = true;
        }
    }
    // 非打ち上げ中の高さはUpdateTerrain()が地形に合わせる

    // 飛ぶ種類は出現位置の高さを中心に上下にゆらゆらさせる
    // （打ち上げや急降下でずれた高さから一気に戻すと瞬間移動に見えるので、のけぞり中はその場に留め、明けたら少しずつ戻す）
    if (archetype_->Hovers() && !isLaunched_ && !defeated_ && !IsInHitstun()) {
        const float hoverY = spawnY_ + std::sin(archetypeTimer_ * tuning.flyingBobSpeed) * tuning.flyingBobAmplitude;
        pos_.y += (hoverY - pos_.y) * kHoverReturnRate;
    }
}

/** @brief 攻撃・走り・立ちのどれを見せるかを決めてアニメを切り替える */
void EnemyEntity::UpdateLocomotionAnimation(bool walkedThisFrame) {
    // 攻撃動作が最優先、次に接近歩行の走り、どちらでもなければ立ち姿勢
    // （歩行中にIdleのままだと棒立ちで滑って見える）
    const VisualAnim desiredAnimationState = !attackState_->IsIdle() ? VisualAnim::kAttack
        : walkedThisFrame                                                      ? VisualAnim::kRun
                                                                               : VisualAnim::kIdle;
    // ボスの技の動きが下のアニメを決めている間は切り替えない（外れた時は掛け直す）
    const bool reapplyAnimation = desiredAnimationState != animationState_ || motionAnimOverride_;
    if (!defeated_ && !MotionOwnsAnimation() && reapplyAnimation) {
        motionAnimOverride_ = false;
        const bool toAttack = desiredAnimationState == VisualAnim::kAttack;
        object_->SetAnimation(toAttack                      ? attackAnimation_
                : desiredAnimationState == VisualAnim::kRun ? runAnimation_
                                                            : idleAnimation_,
            toAttack ? AnimationBlendTuning::Get().attackSeconds : AnimationBlendTuning::Get().locomotionSeconds);
        animationState_ = desiredAnimationState;
    }
}

/** @brief 体の傾きと武器の角度を今の状態から決めてモデルへ反映する */
void EnemyEntity::UpdatePose() {
    // 体の傾きと武器の角度: 撃破後は倒れた姿勢、のけぞり中は反らせ、それ以外は攻撃の状態に合わせる
    // 倒れたら寝かせる（膝をつくボスは少し前へ傾けるだけ）
    const float defeatedLean = IsKneeling() ? BossExecutionTuningStore::Get().kneel.bodyLean : kDefeatedBodyLean;
    float bodyLean = defeated_ ? facingSign_ * defeatedLean : 0.0f;
    float weaponSwing = defeated_ ? facingSign_ * kDefeatedWeaponTilt : kWeaponRestTilt;
    if (!defeated_ && !isLaunched_) {
        if (IsInHitstun()) {
            // 硬直が残っているほど大きく反らせ、明けるにつれて構えへ戻す
            const float leanRatio = (std::min)(hitstunTimer_ / kHitstunLeanFullSeconds, 1.0f);
            bodyLean = kHitstunBodyLean * leanRatio;
            weaponSwing = kHitstunWeaponSwing;
        } else {
            attackState_->ApplyPose(bodyLean, weaponSwing);
        }
    }
    if (homeRunSpinTimer_ > 0.0f) {
        // 打ち飛ばされている間は縦に回転しながら飛ぶ
        homeRunSpinTimer_ = (std::max)(homeRunSpinTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
        homeRunSpinAngle_ += kHomeRunSpinSpeed;
        bodyLean += homeRunSpinAngle_;
    }
    // 向きと傾きをモデルへ反映する（落とした武器は寝かせて回す）
    const float facingYaw = facingSign_ >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi;
    object_->SetRotation({ 0.0f, facingYaw, bodyLean });
    if (weaponDropped_) {
        weaponObject_->SetRotation({ 0.0f, facingYaw + droppedWeaponSpin_ + weaponBaseYaw_, kDroppedWeaponLieTilt });
    } else {
        weaponObject_->SetRotation({ 0.0f, facingYaw + weaponBaseYaw_, weaponSwing });
    }
}

/** @brief 物理・アニメーションを毎フレーム更新する */
void EnemyEntity::Update(float playerX) {
    // 吹き飛んで壁を突き抜けたかをResolveBlownAwayで調べるため、動く前の横位置を残す
    previousX_ = pos_.x;
    // ヒットストップ中はプレイヤーと同じく世界ごと止める（止めないと吹き飛びだけが先に進んで手応えが薄れる）
    // 敵の時間の通り道だけが止まっている間（斬った後の間）も、同じように止まった見た目にする
    if (engine::Services().time->IsChannelStopped(timeChannel::kEnemies)) {
        UpdateDuringHitStop();
        return;
    }
    UpdateRimPulse(gameConstants::kFrameDeltaTime);
    hitStopShakeFrame_ = 0;
    if (IsScripted()) {
        UpdateScripted();
        return;
    }
    // この敵の時間だけ遅い間は、進めないフレームを止まった時と同じ見た目の更新だけにする
    if (SkipFrameForTimeSlow()) {
        UpdateDuringHitStop();
        return;
    }

    // 各タイマーを1フレーム進める（減速とのけぞりは0で止める）
    archetypeTimer_ += gameConstants::kFrameDeltaTime;
    justLanded_ = false;
    slowTimer_ = (std::max)(slowTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
    hitstunTimer_ = (std::max)(hitstunTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
    // 殴られた・打ち上げられた・倒れた時は、のけぞりが明けてから続きを滑らないよう踏み込みも飛び退きも打ち切る
    if (defeated_ || isLaunched_ || IsInHitstun()) {
        dashTimer_ = 0.0f;
    }

    // 撃破後は倒れた時の向きを保ち、プレイヤーの移動に反応しない
    if (!defeated_ && !PassesThroughPlayer()) {
        facingSign_ = (playerX >= pos_.x) ? 1.0f : -1.0f;
    }

    const bool walkedThisFrame = UpdateHorizontalMove(playerX);

    UpdateVerticalMove();

    // 本体・落とした武器・手持ちの武器の位置を反映して攻撃できる種類なら攻撃の状態を進める
    const Vector3 visualPos = VisualPosition();
    object_->SetPosition(visualPos);
    UpdateDroppedWeapon();
    PlaceWeapon(visualPos);

    if (climbing_) {
        // 登っている間は攻撃を始めない（壁に向かって振らないように）
        justFiredAttack_ = false;
        justStartedTelegraph_ = false;
    } else if (archetype_->Attacks()) {
        UpdateAttack(playerX);
    } else {
        ResetAttackState();
        justFiredAttack_ = false;
    }

    UpdateLocomotionAnimation(walkedThisFrame);

    UpdatePose();

    UpdateBodyAppearance();
    UpdateOfferedWeapon(true);

    // ボスの技の動きは体の行列を作る前に掛け、武器は体の行列ができてから手元へ付ける
    ApplyMotionBody();
    object_->Update();
    PlaceMotionWeapon();
    weaponObject_->Update();
    SyncMonsterVisual(true);
}

/** @brief 攻撃ステートマシンを毎フレーム進める（Update()から呼ぶ） */
void EnemyEntity::UpdateAttack(float playerX) {
    justFiredAttack_ = false;
    justStartedTelegraph_ = false;

    // 打ち上げ中/撃破後はステートマシンを止め、丸腰の演出中に攻撃が発生しないようにする
    if (defeated_ || isLaunched_) {
        return;
    }
    // 硬直中は攻撃の進行ごと止める（殴られながら平然と攻撃を続けないように）
    if (IsInHitstun()) {
        return;
    }

    if (preparation_ != Preparation::kNone) {
        pattern_->Prepare(*this, playerX);
        return;
    }
    attackTimer_ -= gameConstants::kFrameDeltaTime;
    if (attackTimer_ > 0.0f) {
        return;
    }

    attackState_->Advance(*this, EnemyTuning::GetInstance()->Basic(), playerX);
}

//  Attack State（攻撃の進行フェーズ）
/** @brief 攻撃間隔とプレイヤーとの距離が条件を満たすまで待機する状態 */
class EnemyEntity::IdleAttackState : public IAttackState {
public:
    void Advance(EnemyEntity& enemy, const BasicEnemyTuning& tuning, float playerX) const override;
    /** @brief 待機中は体の傾きと武器の振りを変えない */
    void ApplyPose(float&, float&) const override { }
    /** @brief 待機状態かを返す */
    bool IsIdle() const override {
        return true;
    }
};
/** @brief 予備動作を表示して攻撃の発生を待つ状態 */
class EnemyEntity::TelegraphAttackState : public IAttackState {
public:
    void Advance(EnemyEntity& enemy, const BasicEnemyTuning& tuning, float playerX) const override;
    /** @brief 予備動作の体の傾きと武器の振りかぶりを設定する */
    void ApplyPose(float& bodyLean, float& weaponSwing) const override {
        bodyLean = kTelegraphBodyLean;
        weaponSwing = kTelegraphWeaponSwing;
    }
    /** @brief 予備動作の状態かを返す */
    bool IsTelegraph() const override {
        return true;
    }
};
/** @brief 攻撃判定を発生させ、持続時間の終了後に待機へ戻る状態 */
class EnemyEntity::ActiveAttackState : public IAttackState {
public:
    void Advance(EnemyEntity& enemy, const BasicEnemyTuning& tuning, float playerX) const override;
    /** @brief 攻撃中の体の傾きと武器の振りを設定する */
    void ApplyPose(float& bodyLean, float& weaponSwing) const override {
        bodyLean = kActiveBodyLean;
        weaponSwing = kActiveWeaponSwing;
    }
};
/** @brief 台本の合図を本編の攻撃姿勢へ写す */
void EnemyEntity::SetScriptedAttackPhase(bool preparing, bool striking) {
    if (IsInHitstun() || (!preparing && !striking)) {
        ResetAttackState();
        return;
    }
    if (preparing) {
        attackState_ = &AttackStateOf<TelegraphAttackState>();
    } else {
        if (attackState_ != &AttackStateOf<ActiveAttackState>()) {
            PlayScriptedAttackAnimation();
        }
        attackState_ = &AttackStateOf<ActiveAttackState>();
    }
}
/** @brief プレイヤーが攻撃開始の間合いに入ったら予備動作へ移る */
void EnemyEntity::IdleAttackState::Advance(EnemyEntity& enemy, const BasicEnemyTuning& tuning, float playerX) const {
    // 遠隔の敵は持ち場基準の索敵距離、近接の敵は自分からの間合いで攻撃開始を判定する
    // （遠くの敵が延々と素振り・発砲を繰り返さないように、近接敵は届く距離でしか振らない）
    const float range = OrBase(enemy.fightStyle_->attackRange, tuning.meleeAttackRange);
    const bool inStartRange = enemy.IsMeleeAttacker()
        ? std::abs(playerX - enemy.pos_.x) <= (enemy.pattern_ ? enemy.pattern_->StartRange(range) : range)
        : std::abs(playerX - enemy.spawnX_) <= tuning.aggroRange;
    if (!inStartRange) {
        enemy.attackTimer_ = 0.0f;
        return;
    }
    const float seconds = tuning.*AttackProfileOf(enemy.weaponType_).telegraph * enemy.fightStyle_->telegraphScale;
    if (enemy.pattern_) {
        ++enemy.attackCount_;
        enemy.pattern_->Begin(enemy, playerX, seconds);
    } else {
        enemy.BeginTelegraph(seconds);
    }
}

/** @brief 型によらず予告を開始したフレームに一度だけ表示を要求する */
void EnemyEntity::BeginTelegraph(float seconds) {
    preparation_ = Preparation::kNone;
    attackState_ = &AttackStateOf<TelegraphAttackState>();
    justStartedTelegraph_ = true;
    attackTimer_ = seconds;
}
/** @brief 予備動作が終わったので攻撃を出す状態へ移る */
void EnemyEntity::TelegraphAttackState::Advance(EnemyEntity& enemy, const BasicEnemyTuning& tuning, float) const {
    if (enemy.pattern_ && enemy.pattern_->Cancel(enemy)) {
        return;
    }
    enemy.attackState_ = &AttackStateOf<ActiveAttackState>();
    enemy.attackTimer_ = tuning.attackActive;
    enemy.justFiredAttack_ = true;
    // 向きはプレイヤーへ合わせてあるので、その向きへ踏み込みながら出す
    if (enemy.pattern_) {
        enemy.pattern_->Lunge(enemy);
    } else {
        enemy.StartDash(enemy.facingSign_ * enemy.fightStyle_->lungeDistance, enemy.fightStyle_->lungeSeconds);
    }
}
/** @brief 攻撃が終わったので硬直時間を設定して待機へ戻る */
void EnemyEntity::ActiveAttackState::Advance(EnemyEntity& enemy, const BasicEnemyTuning& tuning, float) const {
    if (enemy.pattern_ && enemy.pattern_->Chain(enemy)) {
        return;
    }
    enemy.attackState_ = &AttackStateOf<IdleAttackState>();
    enemy.attackTimer_ = tuning.*AttackProfileOf(enemy.weaponType_).recovery * enemy.fightStyle_->recoveryScale;
    // 素早い武器は当てたらすぐ離れて、反撃を受けにくくする
    enemy.StartDash(-enemy.facingSign_ * enemy.fightStyle_->retreatDistance, enemy.fightStyle_->retreatSeconds);
}
/** @brief 現在の攻撃状態の共有インスタンスを返す */
template <class T>
const EnemyEntity::IAttackState& EnemyEntity::AttackStateOf() {
    static const T kInstance;
    return kInstance;
}
/** @brief クールダウン状態へ戻す（被弾・打ち飛ばし・回復役など、攻撃を中断する時に使う） */
void EnemyEntity::ResetAttackState() {
    preparation_ = Preparation::kNone;
    remainingHits_ = 0;
    feintPending_ = false;
    holdElapsed_ = 0.0f;
    if (pattern_) {
        justStartedTelegraph_ = false;
        justFiredAttack_ = false;
    }
    attackState_ = &AttackStateOf<IdleAttackState>();
    dashTimer_ = 0.0f;
}

/** @brief 指定した秒数で動き切る速さを決めて踏み込みか飛び退きを始める */
void EnemyEntity::StartDash(float distance, float seconds) {
    if (distance == 0.0f || seconds <= 0.0f) {
        return;
    }
    dashSpeed_ = distance / seconds;
    dashTimer_ = seconds;
}

/** @brief 間合いを取る武器の敵が今のフレームに下がってよいかを返す */
bool EnemyEntity::ShouldKeepAway(float dx, float step) const {
    // 攻撃を待つ間だけ下がる、待ち終わったら今の間合いで振る
    if (fightStyle_->keepAwayDistance <= 0.0f || attackTimer_ <= 0.0f || std::abs(dx) >= fightStyle_->keepAwayDistance) {
        return false;
    }
    if (chaseUnleashed_) {
        return true;
    }
    const float nextX = pos_.x + (dx > 0.0f ? -step : step);
    return std::abs(nextX - spawnX_) < EnemyTuning::GetInstance()->Basic().leashDistance;
}
/** @brief モデルを描画する */
void EnemyEntity::Draw() {
    if (!visible_) {
        return;
    }
    if (!bodyHidden_) {
        if (monsterObject_) {
            monsterObject_->Draw();
        } else {
            object_->Draw();
        }
    }
    // 装備のある敵は体を隠しても落とした武器や回収待ちの武器を描く
    if ((!monster_ || monsterHasWeapon_) && (!bodyHidden_ || weaponDropped_ || defeated_) && !weaponHidden_) {
        weaponObject_->Draw();
    }
}
/** @brief 見た目を騎士からモンスターのモデルに差し替える（動き・攻撃・被弾の挙動は騎士と同じものを使う） */
void EnemyEntity::SetMonsterVisual(ModelCommon* modelCommon, const std::string& kind) {
    const EnemyVisualTuning* def = EnemyTuning::GetInstance()->FindVisual(kind);
    if (def == nullptr) {
        return;
    }
    monster_ = true;
    // 骨付きの体はInitializeで選んで作ってあるので、静止モデルは作らずその体のアニメで描く
    if (def->body.empty() || body_.id != def->body) {
        monsterObject_ = std::make_unique<Object3d>();
        monsterObject_->Initialize(modelCommon);
        monsterObject_->SetModel(engine::Services().models->GetOrLoad(modelCommon, def->model, def->texture));
        monsterObject_->SetEnableLighting(true);
        monsterScale_ = def->scale;
    }
    SetBodyScale(1.0f);
    monsterBodyHalfWidth_ = def->bodyHalfWidth;
    monsterBodyHeight_ = def->bodyHeight;
    monsterYawOffset_ = def->yawOffset;
    monsterDepthOffset_ = def->depthOffset;
    monsterKind_ = kind;
    // 素材の色をそのまま見せる（回復役だけは緑で見分けられるようにする）
    SetColor(IsHealer() ? kHealerColor : kDefaultArchetypeColor);
    SyncMonsterVisual(false);
}
/** @brief 騎士の本体に計算した位置・向き・大きさ・色を、モンスターの見た目へ写す */
void EnemyEntity::SyncMonsterVisual(bool advanceBob) {
    if (!monsterObject_) {
        return;
    }
    if (advanceBob) {
        monsterBobTimer_ += gameConstants::kFrameDeltaTime;
    }
    // 素材は静止モデルなので、生きている間はその場で小さく弾ませて動きを足す
    // 床より下へ沈まないよう、足元から上へだけ弾ませる
    constexpr float kHalf = 0.5f;
    const float bob = defeated_ ? 0.0f : (1.0f + std::sin(monsterBobTimer_ * kMonsterBobSpeed)) * kHalf * kMonsterBobAmplitude;
    const Vector3 bodyPos = object_->GetPosition();
    // 大きい体は見た目だけ奥へずらして重なったプレイヤーが体の中に隠れて消えたように見えないようにする
    monsterObject_->SetPosition({ bodyPos.x, bodyPos.y + bob, bodyPos.z + monsterDepthOffset_ });
    Vector3 rotation = object_->GetRotation();
    rotation.y += monsterYawOffset_;
    monsterObject_->SetRotation(rotation);
    monsterObject_->Update();
}
/** @brief AIを止めている間（ポーズ・開始演出など）も、向きだけは指定したX座標の方へ合わせる */
void EnemyEntity::FaceTowardX(float targetX) {
    if (defeated_) {
        return;
    }
    facingSign_ = (targetX >= pos_.x) ? 1.0f : -1.0f;
    const float facingYaw = facingSign_ >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi;
    // 体の傾きなど他の軸はそのまま、向き（Y軸回転）だけを差し替える
    Vector3 bodyRotation = object_->GetRotation();
    bodyRotation.y = facingYaw;
    object_->SetRotation(bodyRotation);
    if (weaponObject_ && !weaponDropped_) {
        Vector3 weaponRotation = weaponObject_->GetTransform().rotate;
        weaponRotation.y = facingYaw + weaponBaseYaw_;
        weaponObject_->SetRotation(weaponRotation);
    }
}
} // namespace engine::game
