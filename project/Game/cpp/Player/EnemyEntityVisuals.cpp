/** @file EnemyEntityVisuals.cpp
 * @brief 敵の装備位置とヒットストップ中の見た目更新
 */
#include "EnemyEntity.h"
#include "AnimationBlendTuning.h"
#include "BossExecutionTuning.h"
#include "EnemyTuning.h"
#include "SceneVisualTuning.h"
#include "GameConstants.h"
#include "MeshSliceEffect.h"
#include <algorithm>
#include <cmath>
#include <utility>
namespace engine::game {
/** @brief 表示中の体のモデルと描画変換を破片に引き継ぐ */
void EnemyEntity::StartSlice(engine::graphics::MeshSliceEffect& effect, uint32_t seed, bool explosive) const {
    if (monsterObject_) {
        const auto& transform = monsterObject_->GetTransform();
        effect.Start(monsterObject_->GetModel(), transform.translate, transform.scale, seed, explosive, transform.rotate, bodyColor_);
    } else {
        effect.Start(model_, object_->GetPosition(), object_->GetScale(), seed, explosive, object_->GetRotation(), bodyColor_);
    }
}

/** @brief 脈動する縁の強さだけを描画モデルへ反映する */
void EnemyEntity::UpdateRimPulse(float dt) {
    if (const auto intensity = look_.AdvancePulse(rimPhase_, dt)) {
        object_->SetRimIntensity(*intensity);
        weaponObject_->SetRimIntensity(*intensity);
        if (monsterObject_) {
            monsterObject_->SetRimIntensity(*intensity);
        }
    }
}

/** @brief 装備と配置に応じて体と武器の描画を初期化する */
void EnemyEntity::ApplySpawnLook(bool hasWeapon, bool stageBoss) {
    monsterHasWeapon_ = monster_ && hasWeapon;
    look_ = EnemyLook::Create(weaponType_, hasWeapon, stageBoss);
    baseColor_ = look_.BodyColor(weaponBaseColor_);
    SetBodyColor(baseColor_);
    SetBodyScale(1.0f);
    weaponScale_ = baseWeaponScale_ * look_.scale;
    weaponObject_->SetScale(HeldWeaponScale());
    if (stageBoss) {
        SetRimGlow(look_.rimColor, look_.rimPower, look_.rimIntensity);
    }
}

/** @brief 体格に合わせて足元から手元までの距離を決める */
Vector3 EnemyEntity::HandPosition(const Vector3& foot) const {
    return { foot.x + facingSign_ * kWeaponOffsetX * look_.scale, foot.y + kWeaponOffsetY * look_.scale, foot.z + kWeaponOffsetZ * look_.scale };
}

/** @brief 体格と一時的な膨らみを人型とモンスターの描画倍率へ写す */
void EnemyEntity::SetBodyScale(float punch) {
    const float ratio = look_.scale * punch;
    const float scale = kBodyScale * body_.scale * ratio;
    object_->SetScale({ scale, scale, scale });
    if (monsterObject_) {
        const float monsterSize = monsterScale_ * ratio;
        monsterObject_->SetScale({ monsterSize, monsterSize, monsterSize });
    }
}

/** @brief 通常時は生成時の体色と大きさを保ち、一時的な演出が終わる時に戻す */
void EnemyEntity::UpdateBodyAppearance() {
    const bool transient = hitFlashTimer_ > 0.0f || healFlashTimer_ > 0.0f || IsTelegraphing();
    if (!transient && !defeated_ && !restoreAppearance_) {
        return;
    }
    restoreAppearance_ = transient || defeated_;
    hitFlashTimer_ = (std::max)(hitFlashTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
    const float flash = hitFlashTimer_ / kHitFlashDuration;
    const float warn = IsTelegraphing() ? kTelegraphTintStrength : 0.0f;
    /** @brief 予備動作と被弾と回復の色を基準色に重ねる */
    const auto effectColor = [&](const Vector4& base, bool advanceHeal) {
        if (defeated_) {
            return kDefeatedColor;
        }
        Vector4 color = Lerp(Lerp(base, kTelegraphTint, warn), kHitFlashColor, flash);
        color.w = base.w;
        return ApplyHealGlow(color, advanceHeal);
    };
    SetBodyColor(effectColor(baseColor_, true));
    weaponObject_->SetColor(effectColor(weaponBaseColor_, false));
    const float punch = 1.0f + kHitScalePunch * flash;
    if (object_->GetScale().x != kBodyScale * body_.scale * (look_.scale * punch)) {
        SetBodyScale(punch);
    }
}

/** @brief 落とした武器を地面まで落とし寝かせた姿勢で置く */
void EnemyEntity::UpdateDroppedWeapon() {
    if (!weaponDropped_ || droppedWeaponLanded_) {
        return;
    }
    droppedWeaponVelY_ -= kDroppedWeaponGravity;
    droppedWeaponPos_.y += droppedWeaponVelY_;
    droppedWeaponSpin_ += kDroppedWeaponSpinPerFrame;
    if (droppedWeaponPos_.y <= droppedWeaponGroundY_) {
        droppedWeaponPos_.y = droppedWeaponGroundY_;
        droppedWeaponLanded_ = true;
    }
}

/** @brief 見た目を置く位置（位置は床の上面からcorpseFootOffsetだけ上に置いているので、その分だけ下げて足元を床にそろえる） */
Vector3 EnemyEntity::VisualPosition() const {
    // 膝をついたボスは、膝が床に付くまで沈め、肩で息をするように小さく上下させる
    if (IsKneeling()) {
        const BossKneelTuning& kneel = BossExecutionTuningStore::Get().kneel;
        const float breath = std::sin(offerTimer_ * kneel.breathSpeed) * kneel.breathAmount;
        return { pos_.x, pos_.y - EnemyTuning::GetInstance()->Basic().corpseFootOffset - kneel.sink * look_.scale + breath, pos_.z };
    }
    // 倒れた体は床に寝かせた時にめり込まないよう浮かせてあるので、下げない
    if (defeated_) {
        const float clearance = EnemyTuning::GetInstance()->Basic().corpseFootOffset;
        return { pos_.x, pos_.y + clearance * (look_.scale - 1.0f), pos_.z };
    }
    return { pos_.x, pos_.y - EnemyTuning::GetInstance()->Basic().corpseFootOffset, pos_.z };
}

/** @brief 武器の位置を本体の手元（落としていれば落とした場所）へ合わせる */
void EnemyEntity::PlaceWeapon(const Vector3& bodyPos) {
    if (weaponDropped_) {
        weaponObject_->SetPosition(droppedWeaponPos_);
        return;
    }
    weaponObject_->SetPosition(HandPosition(bodyPos));
}

/** @brief 武器を奪いに行く位置（落とした武器があればそこ、倒れていれば寝た体の真ん中、それ以外は足元） */
Vector3 EnemyEntity::GetWeaponPickupPosition() const {
    if (weaponDropped_) {
        return droppedWeaponPos_;
    }
    if (!defeated_) {
        return pos_;
    }
    // 体は足元を軸にZ軸まわりへ倒れるので、立っていた時の体の真ん中を同じだけ回した位置を使う
    const float lean = object_->GetRotation().z;
    return { pos_.x - std::sin(lean) * kCorpseCenterHeight, pos_.y + std::cos(lean) * kCorpseCenterHeight, pos_.z };
}

/** @brief 撃破後、まだ吸い寄せていない武器を回収位置の上へ浮かべて回して光らせる */
void EnemyEntity::UpdateOfferedWeapon(bool advance) {
    if (!defeated_ || weaponPulled_) {
        return;
    }
    if (advance) {
        offerTimer_ += gameConstants::kFrameDeltaTime;
    }
    // 膝をつくボスは武器を浮かべず、地面に突き立てたまま光らせる
    if (IsKneeling()) {
        if (!kneelPoseApplied_) {
            ApplyKneelPose();
        }
        PlaceKneelWeapon();
        return;
    }
    // 手元（落ちた武器なら落ちた場所）から、回収位置の上へ勢いよく上がって減速する
    const float rise = (std::min)(offerTimer_ / kOfferRiseSeconds, 1.0f);
    const float eased = 1.0f - (1.0f - rise) * (1.0f - rise);
    const Vector3 from = weaponObject_->GetTransform().translate;
    const Vector3 base = GetWeaponPickupPosition();
    const float hover = std::sin(offerTimer_ * kOfferHoverSpeed) * kOfferHoverAmplitude;
    // 真上に天井があれば、その下に収める（ふだんは回収位置より下げないが、低い足場の下では刺さらないよう回収位置より下げてでも天井の下に収める）
    // 回収位置が低い段差の中にあれば、段差の上面より上に浮かべる（天井の下に収める方を優先する）
    const float offerY = (std::min)((std::max)({ base.y + kOfferHeight + hover, base.y, offerFloorY_ }), offerCeilingY_);
    const Vector3 to = { hasOfferX_ ? offerX_ : base.x, offerY, base.z };
    weaponObject_->SetPosition({ from.x + (to.x - from.x) * eased, from.y + (to.y - from.y) * eased, from.z + (to.z - from.z) * eased });
    weaponObject_->SetRotation({ kOfferTilt, offerTimer_ * kOfferSpinSpeed, 0.0f });
    const float scale = 1.0f + (kOfferScaleBoost - 1.0f) * eased;
    weaponObject_->SetScale({ weaponScale_.x * scale, weaponScale_.y * scale, weaponScale_.z * scale });
    // 撃破後の灰色ではなく、白と淡い青の間で明滅させて拾えることを目立たせる
    constexpr float kHalf = 0.5f;
    const float pulse = kHalf + kHalf * std::sin(offerTimer_ * kOfferPulseSpeed);
    weaponObject_->SetColor({
        kOfferDimColor.x + (1.0f - kOfferDimColor.x) * pulse,
        kOfferDimColor.y + (1.0f - kOfferDimColor.y) * pulse,
        kOfferDimColor.z + (1.0f - kOfferDimColor.z) * pulse,
        kOfferDimColor.w });
}

/** @brief 膝をつく姿勢（ボーンの曲げ・ゆっくりの待機アニメ）を掛け始める */
void EnemyEntity::ApplyKneelPose() {
    const BossKneelTuning& kneel = BossExecutionTuningStore::Get().kneel;
    std::vector<ReachPoseLayer::Reach> reaches;
    reaches.reserve(kneel.reaches.size());
    for (const KneelReach& reach : kneel.reaches) {
        reaches.push_back({ reach.bone, reach.direction, reach.weight });
    }
    kneelLayer_.SetReaches(reaches);
    object_->SetPoseLayer(&kneelLayer_);
    // 倒れた瞬間の攻撃の姿勢で固まらないよう、待機アニメをゆっくり流して息づかいを見せる
    object_->SetAnimation(idleAnimation_, AnimationBlendTuning::Get().kneelSeconds);
    object_->SetAnimSpeed(kneel.animSpeed);
    animationState_ = VisualAnim::kIdle;
    kneelPoseApplied_ = true;
}

/** @brief 膝をついている間、武器を体の前の地面に突き立てて明滅させる */
void EnemyEntity::PlaceKneelWeapon() {
    const BossKneelTuning& kneel = BossExecutionTuningStore::Get().kneel;
    const float facingYaw = facingSign_ >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi;
    weaponObject_->SetPosition({ pos_.x + facingSign_ * kneel.weaponOffset.x * look_.scale, pos_.y + kneel.weaponOffset.y * look_.scale, pos_.z + kneel.weaponOffset.z * look_.scale });
    weaponObject_->SetRotation({ 0.0f, facingYaw + weaponBaseYaw_, kneel.weaponTilt });
    // 地面に突き立てる武器は手に持っていた物なので、持っていた時の大きさのまま
    weaponObject_->SetScale(HeldWeaponScale());
    // 撃破後の灰色ではなく、白と淡い青の間で明滅させて抜き取れることを目立たせる
    constexpr float kHalf = 0.5f;
    const float pulse = kHalf + kHalf * std::sin(offerTimer_ * kneel.weaponPulseSpeed);
    weaponObject_->SetColor({
        kneel.weaponDimColor.x + (1.0f - kneel.weaponDimColor.x) * pulse,
        kneel.weaponDimColor.y + (1.0f - kneel.weaponDimColor.y) * pulse,
        kneel.weaponDimColor.z + (1.0f - kneel.weaponDimColor.z) * pulse,
        kneel.weaponDimColor.w });
}

/** @brief ヒットストップ中の1フレーム（物理・AIを止め、被弾直後なら本体を左右に震わせて描画行列だけ更新する） */
void EnemyEntity::UpdateDuringHitStop() {
    // 1フレームだけ立つフラグは停止前のフレームでシーン側が読み終えているため、停止明けに二重に拾われないよう落とす
    justLanded_ = false;
    justFiredAttack_ = false;
    justStartedTelegraph_ = false;

    Vector3 visualPos = VisualPosition();
    if (hitFlashTimer_ > 0.0f) {
        // 殴られた敵だけを白く光らせたまま左右に小刻みに震わせる
        restoreAppearance_ = true;
        ++hitStopShakeFrame_;
        visualPos.x += (hitStopShakeFrame_ % 2 == 0 ? 1.0f : -1.0f) * kHitStopShakeAmplitude;
        SetBodyColor(defeated_ ? kDefeatedColor : kHitFlashColor);
        weaponObject_->SetColor(defeated_ ? kDefeatedColor : kHitFlashColor);
        SetBodyScale(1.0f + kHitScalePunch);
    }
    // ボスの技の動きで持ち上げていたら、止まっている間もその高さを保つ
    if (motionApplied_) {
        visualPos.y += motionFrame_.pose.lift;
    }
    object_->SetPosition(visualPos);
    PlaceWeapon(visualPos);

    // アニメーションも止めたまま行列だけ更新する（カメラ揺れで画面に張り付かないように）
    const float animSpeed = object_->GetAnimSpeed();
    object_->SetAnimSpeed(0.0f);
    object_->Update();
    object_->SetAnimSpeed(animSpeed);
    // 技の動きの最中は武器を手元に付けたままにする
    PlaceMotionWeapon();
    UpdateOfferedWeapon(false);
    weaponObject_->Update();
    SyncMonsterVisual(false);
}

/** @brief 位置だけ再計算する（AI/物理は一切進めない、StageEditor等が外部からpos_を書き換えた後の追従用） */
void EnemyEntity::RefreshVisualTransforms() {
    const Vector3 visualPos = VisualPosition();
    object_->SetPosition(visualPos);
    object_->Update();
    // 手に持つ武器も体へ付け直す（付け直さないと、開始演出などで止めている間は作った時の位置に残り、手ぶらに見える）
    if (!defeated_) {
        PlaceWeapon(visualPos);
        PlaceMotionWeapon();
        weaponObject_->Update();
    } else if (IsKneeling() && !weaponPulled_) {
        PlaceKneelWeapon();
        weaponObject_->Update();
    }
    SyncMonsterVisual(false);
}

/** @brief HPを回復する（増えた時は体を一瞬緑に光らせ、回復されたことを見た目で伝える） */
void EnemyEntity::Heal(int amount) {
    if (defeated_) {
        return;
    }
    const int before = hp_;
    hp_ = (std::min)(hp_ + amount, maxHp_);
    if (hp_ > before) {
        healFlashTimer_ = EnemyTuning::GetInstance()->Basic().healFlashSeconds;
    }
}

/** @brief 体と武器のふちを光らせる（味方のボスを敵と見分けるために使う） */
void EnemyEntity::SetRimGlow(const Vector3& color, float power, float intensity) {
    const bool enabled = intensity > 0.0f;
    // 騎士の体・モンスターの見た目・手の武器のどれも同じ光にする
    auto apply = [&](auto& object) {
        object.SetRimColor(color);
        object.SetRimPower(power);
        object.SetRimIntensity(intensity);
        object.SetEnableRim(enabled);
    };
    apply(*object_);
    if (monsterObject_) {
        apply(*monsterObject_);
    }
    if (weaponObject_) {
        apply(*weaponObject_);
    }
}

/** @brief 回復されて光っている間、渡した色を緑へ寄せて返す（時間を進めるのはUpdateだけ） */
Vector4 EnemyEntity::ApplyHealGlow(const Vector4& color, bool advance) {
    const BasicEnemyTuning& tuning = EnemyTuning::GetInstance()->Basic();
    if (healFlashTimer_ <= 0.0f || tuning.healFlashSeconds <= 0.0f) {
        return color;
    }
    if (advance) {
        healFlashTimer_ = (std::max)(healFlashTimer_ - gameConstants::kFrameDeltaTime, 0.0f);
    }
    // 光り始めが一番強く時間とともに元の色へ戻す
    const float glow = healFlashTimer_ / tuning.healFlashSeconds;
    const Vector4& green = tuning.healFlashColor;
    return { color.x + (green.x - color.x) * glow, color.y + (green.y - color.y) * glow, color.z + (green.z - color.z) * glow, color.w };
}

/** @brief AIを止めて外から動かす間のアニメを、動いているかで待機か走りに合わせる */
void EnemyEntity::PlayHeldAnimation(bool moving) {
    if (defeated_ || MotionOwnsAnimation()) {
        return;
    }
    const VisualAnim desired = moving ? VisualAnim::kRun : VisualAnim::kIdle;
    if (desired != animationState_ || motionAnimOverride_) {
        object_->SetAnimation(moving ? runAnimation_ : idleAnimation_, AnimationBlendTuning::Get().locomotionSeconds);
        animationState_ = desired;
        motionAnimOverride_ = false;
    }
}

/** @brief 台本で動かしている時に、攻撃の見た目を頭から出す（味方のボスの攻撃に使う） */
void EnemyEntity::PlayScriptedAttackAnimation() {
    if (defeated_ || MotionOwnsAnimation()) {
        return;
    }
    object_->SetAnimation(attackAnimation_, AnimationBlendTuning::Get().attackSeconds);
    animationState_ = VisualAnim::kAttack;
    motionAnimOverride_ = false;
}

/** @brief 台本で動かす間の1フレーム（位置・向き・武器の位置を見た目へ反映するだけで、AIと物理は進めない） */
void EnemyEntity::UpdateScripted() {
    // 攻撃の合図は台本の側が出すので、自前の攻撃は始めない
    justLanded_ = false;
    justFiredAttack_ = false;
    justStartedTelegraph_ = false;
    knockVelX_ = 0.0f;
    UpdateBodyAppearance();
    hitstunTimer_ = (std::max)(0.0f, hitstunTimer_ - gameConstants::kFrameDeltaTime);
    UpdatePose();
    const Vector3 visualPos = VisualPosition();
    object_->SetPosition(visualPos);
    PlaceWeapon(visualPos);
    // ボスの技の動きは体の行列を作る前に掛け、武器は体の行列ができてから手元へ付ける
    ApplyMotionBody();
    object_->Update();
    PlaceMotionWeapon();
    weaponObject_->Update();
    // モンスターの見た目にも位置と向きを写す（写さないと急降下などで見た目だけその場に残り、体力バーや当たりとずれる）
    SyncMonsterVisual(true);
}
/** @brief 装備ごとに体と武器の描画資源を用意する */
void EnemyEntity::PrepareScriptedWeapons(ModelCommon* common, const Vector3& position, const std::vector<WeaponType>& weapons) {
    for (WeaponType type : weapons) {
        auto [slot, inserted] = preparedWeapons_.try_emplace(type);
        if (inserted) {
            Initialize(common, position, type);
            std::swap(static_cast<EnemyEquipmentVisuals&>(*this), slot->second);
        }
    }
}

/** @brief 使い回す敵の体力と姿勢を戻して台本の位置に置く */
void EnemyEntity::SpawnScripted(WeaponType weapon, const Vector3& position, bool airborne, float playerX) {
    auto& equipment = static_cast<EnemyEquipmentVisuals&>(*this);
    if (object_) {
        std::swap(equipment, preparedWeapons_.at(weaponType_));
    }
    std::swap(equipment, preparedWeapons_.at(weapon));
    weaponType_ = weapon;
    fightStyle_ = &EnemyFightStyle::For(weapon);
    SelectPattern();
    ResetAttackState();
    SetMaxHp(GetMaxHp());
    SetScripted(true);
    SetPosition(position);
    spawnX_ = position.x;
    spawnY_ = position.y;
    isLaunched_ = false;
    blownAway_ = false;
    justLanded_ = false;
    justFiredAttack_ = false;
    justStartedTelegraph_ = false;
    knockVelX_ = velY_ = hitFlashTimer_ = hitstunTimer_ = 0.0f;
    healFlashTimer_ = slowTimer_ = timeSlowTimer_ = timeSlowAccumulator_ = airComboTimer_ = 0.0f;
    timeSlowScale_ = 1.0f;
    statusSpeedScale_ = 1.0f;
    wallBouncesLeft_ = 0;
    floorBouncesLeft_ = 0;
    bouncePending_ = false;
    restoreAppearance_ = false;
    offerCeilingY_ = kNoOfferCeiling;
    offerFloorY_ = kNoOfferFloor;
    hasOfferX_ = false;
    homeRunSpinAngle_ = 0.0f;
    elementStatus_ = {};
    visible_ = true;
    bodyHidden_ = false;
    SetArchetype(airborne ? "flying" : "basic");
    ApplySpawnLook(true, false);
    ApplyFieldWeaponColor();
    SetScriptedFacing(playerX >= position.x ? 1.0f : -1.0f);
    PlayHeldAnimation(false);
    UpdatePose();
    RefreshVisualTransforms();
}

/** @brief 道中の装備色を武器種に合わせる */
void EnemyEntity::ApplyFieldWeaponColor() {
    if (HasArchetypeColor()) {
        return;
    }
    // 武器モデルに掛ける色を種類ごとに選ぶ
    // WeaponTypeの並び順と一致させる
    static constexpr Vector4 InitialActorsVisualSettings::* kEnemyColorByWeapon[] = {
        &InitialActorsVisualSettings::swordEnemyColor, // Sword
        &InitialActorsVisualSettings::spearEnemyColor, // Spear
        &InitialActorsVisualSettings::heavyEnemyColor, // Hammer
        &InitialActorsVisualSettings::daggerEnemyColor, // Dagger
        &InitialActorsVisualSettings::swordEnemyColor, // Ball
        &InitialActorsVisualSettings::swordEnemyColor, // Greatsword
        &InitialActorsVisualSettings::swordEnemyColor, // Scythe
        &InitialActorsVisualSettings::heavyEnemyColor, // Axe
    };
    const size_t index = static_cast<size_t>(weaponType_);
    const auto& colors = SceneVisualTuning::InitialActors();
    SetWeaponColor(index < std::size(kEnemyColorByWeapon) ? colors.*kEnemyColorByWeapon[index] : colors.swordEnemyColor);
}
} // namespace engine::game
