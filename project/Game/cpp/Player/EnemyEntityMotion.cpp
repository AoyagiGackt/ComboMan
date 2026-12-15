/**
 * @file EnemyEntityMotion.cpp
 * @brief ボスの技の動き（BossMotionFrame）を敵の体と手元の武器へ掛ける
 */
#include "EnemyEntity.h"
#include "AnimationBlendTuning.h"
#include "GameConstants.h"
#include "Matrix4x4.h"
#include "Skeleton.h"
#include <map>

namespace engine::game {
namespace {
constexpr const char* kKnightDirectory = "Resources/Knight/glTF";
constexpr const char* kKnightFile = "KnightCharacter.gltf";
/** @brief 騎士の模型に入っているアニメの名前（ほかの名前は読み込まない、読み込みで先頭のアニメに化けないように） */
constexpr const char* kKnightAnimationNames[] = {
    "Death", "Idle", "Idle_swordLeft", "Idle_swordRight", "Jump", "Roll", "Roll_sword",
    "Run", "Run_swordAttack", "Run_swordRight", "swordAttackJump", "Walking",
};
constexpr int kTranslationRow = 3; ///< 行列の平行移動が入っている行
} // namespace

/** @brief 今のフレームに技の動きを掛けられるか（倒れた・打ち上げられた・モンスターの見た目・ふだんの近接の振りの最中は掛けない） */
bool EnemyEntity::CanApplyMotion() const {
    const bool ownSwing = !scripted_ && attackState_ != nullptr && !attackState_->IsIdle();
    return motionActive_ && !defeated_ && !isLaunched_ && homeRunSpinTimer_ <= 0.0f && !monster_ && !ownSwing;
}

/** @brief 動きの側が下のアニメを決めているか */
bool EnemyEntity::MotionOwnsAnimation() const {
    return CanApplyMotion() && !motionFrame_.anim.empty();
}

/** @brief 騎士の模型のアニメを名前で探す */
const engine::graphics::Animation* EnemyEntity::FindKnightAnimation(const std::string& name) {
    static std::map<std::string, engine::graphics::Animation> sAnimations;
    const auto cached = sAnimations.find(name);
    if (cached != sAnimations.end()) {
        return &cached->second;
    }
    for (const char* known : kKnightAnimationNames) {
        if (name == known) {
            const auto inserted = sAnimations.emplace(name, engine::graphics::LoadAnimationFile(kKnightDirectory, kKnightFile, name));
            return &inserted.first->second;
        }
    }
    return nullptr;
}

/** @brief ボスの技の動きが指定したアニメを、今の体で探す（騎士の体なら騎士のアニメ、ほかは読み替えたアニメ） */
const engine::graphics::Animation* EnemyEntity::FindMotionAnimation(const std::string& name) const {
    return body_.knightMotions ? FindKnightAnimation(name) : enemyBody::FindMotionAnimation(body_, name);
}

/** @brief 技の動きで使う騎士のアニメを全部読み込んでおく（戦闘の途中で初めて読むと、素材の記録に載らずpakだけの配布版で読めない） */
void EnemyEntity::PreloadKnightAnimations() {
    for (const char* name : kKnightAnimationNames) {
        FindKnightAnimation(name);
    }
}

/** @brief 技の動きを掛けるのをやめた最初のフレームに、骨の曲げとアニメの速さを戻す */
void EnemyEntity::EndMotion() {
    if (!motionApplied_) {
        return;
    }
    motionApplied_ = false;
    // 膝をつく姿勢を掛け始めていたら、そちらのレイヤーと速さを残す
    if (!kneelPoseApplied_) {
        object_->SetPoseLayer(nullptr);
    }
    if (!defeated_) {
        object_->SetAnimSpeed(1.0f);
    }
    // 差し替えていたアニメは、次のふだんの更新で掛け直してもらう
    if (!motionAnimName_.empty()) {
        motionAnimName_.clear();
        motionAnimOverride_ = true;
    }
}

/** @brief 技の動きの体の部分を掛ける */
bool EnemyEntity::ApplyMotionBody() {
    if (!CanApplyMotion()) {
        EndMotion();
        return false;
    }
    const BossPose& pose = motionFrame_.pose;
    // 体の向き・傾き: ふだんの傾き（のけぞり等）に重ねる、前へ倒すのは向いている側へ倒すこと
    const float facingYaw = facingSign_ >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi;
    const Vector3 rotation = object_->GetRotation();
    object_->SetRotation({ rotation.x, facingYaw + facingSign_ * pose.spin, rotation.z - facingSign_ * pose.lean });
    Vector3 visualPos = VisualPosition();
    visualPos.y += pose.lift;
    object_->SetPosition(visualPos);
    // 骨の向き
    std::vector<ReachPoseLayer::Reach> reaches;
    reaches.reserve(pose.reaches.size());
    for (const BossMotionReach& reach : pose.reaches) {
        reaches.push_back({ reach.bone, reach.direction, reach.weight });
    }
    motionLayer_.SetReaches(reaches);
    object_->SetPoseLayer(&motionLayer_);
    // 下に流すアニメ（名前が変わった時だけ掛け直す、毎フレーム掛けると最初の姿勢で止まる）
    if (!motionFrame_.anim.empty()) {
        if (motionFrame_.anim != motionAnimName_) {
            const engine::graphics::Animation* animation = FindMotionAnimation(motionFrame_.anim);
            if (animation != nullptr) {
                object_->SetAnimation(*animation, AnimationBlendTuning::Get().bossMotionSeconds);
            }
            motionAnimName_ = motionFrame_.anim;
            motionAnimOverride_ = true;
        }
        object_->SetAnimSpeed(motionFrame_.animSpeed);
    } else if (!motionAnimName_.empty()) {
        // 動きの側がアニメを決めなくなったら、ふだんのアニメへ戻してもらう
        motionAnimName_.clear();
        object_->SetAnimSpeed(1.0f);
    }
    motionApplied_ = true;
    return true;
}

/** @brief 技の動きで武器を手元へ付ける（技の無い時も、走りなどのアニメの手に付ける） */
void EnemyEntity::PlaceMotionWeapon() {
    if (weaponDropped_) {
        return;
    }
    if (!motionApplied_) {
        AttachWeaponToHandBone();
        return;
    }
    const BossPose& pose = motionFrame_.pose;
    Vector3 position = {};
    const auto hand = object_->GetSkeleton().FindJointIndex(motionFrame_.handBone);
    if (motionFrame_.weaponOnHand && hand.has_value()) {
        // 手の骨のワールドの位置（骨の行列 × 体の行列 の平行移動）
        const Matrix4x4 world = Multiply(object_->GetSkeleton().GetJoint(*hand).skeletonSpaceMatrix, object_->GetWorldMatrix());
        position = { world.m[kTranslationRow][0], world.m[kTranslationRow][1], world.m[kTranslationRow][2] };
    } else {
        position = HandPosition(VisualPosition());
        position.y += pose.lift;
    }
    // 手元からのずれは、前を向いている側を +xとして足す
    position.x += facingSign_ * pose.weaponOffset.x * look_.scale;
    position.y += pose.weaponOffset.y * look_.scale;
    position.z += pose.weaponOffset.z * look_.scale;
    const float facingYaw = facingSign_ >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi;
    weaponObject_->SetPosition(position);
    weaponObject_->SetRotation({ 0.0f, facingYaw + facingSign_ * pose.spin + weaponBaseYaw_, -facingSign_ * pose.weaponAngle });
}

/** @brief 技の無い時に、手に持った武器の位置をアニメの手の骨へ合わせる（向きはそのまま） */
void EnemyEntity::AttachWeaponToHandBone() {
    // 倒れた後は浮かべて差し出す・膝つきは地面に突き立てるので触らない、モンスターの見た目は骨の形が違う
    if (defeated_ || monster_) {
        return;
    }
    const auto hand = object_->GetSkeleton().FindJointIndex(motionFrame_.handBone);
    if (!hand.has_value()) {
        return;
    }
    // 決まった位置に置くと走りのアニメで手だけが動き、武器が宙に浮いて見えるので、手の骨のワールドの位置へ付ける
    const Matrix4x4 world = Multiply(object_->GetSkeleton().GetJoint(*hand).skeletonSpaceMatrix, object_->GetWorldMatrix());
    weaponObject_->SetPosition({ world.m[kTranslationRow][0], world.m[kTranslationRow][1], world.m[kTranslationRow][2] });
}

/** @brief 見た目のずれを調べるための様子を返す */
EnemyEntity::VisualProbe EnemyEntity::ProbeVisuals() const {
    VisualProbe probe;
    probe.expectedBody = VisualPosition();
    // 技の動きは体を持ち上げるので、その分も足す
    if (motionApplied_) {
        probe.expectedBody.y += motionFrame_.pose.lift;
    }
    probe.monsterLook = monsterObject_ != nullptr; // 静止モデルで描く時だけ体の位置をそちらで測る
    probe.actualBody = monsterObject_ ? monsterObject_->GetTransform().translate : object_->GetPosition();
    probe.weaponPosition = weaponObject_->GetTransform().translate;
    probe.weaponScale = weaponObject_->GetTransform().scale;
    // 描いていない武器（武器を持たないモンスター・隠した武器）は、地形に刺さっていても見えないので調べない
    const bool weaponDrawn = (!monster_ || monsterHasWeapon_) && !weaponHidden_;
    // 撃破後は浮かべ終わってから調べる（演出で止めている間は倒れた時の手元に残り、上の足場に掛かって見えることがある）
    const bool offerRisen = defeated_ && !IsKneeling() && offerTimer_ >= kOfferRiseSeconds;
    probe.weaponResting = weaponDrawn && !weaponPulled_ && ((!defeated_ && weaponDropped_ && droppedWeaponLanded_) || offerRisen);
    // 撃破後は落とした所から浮かべて立てるので、寝ているのは生きている敵が落とした武器だけ
    probe.weaponLying = weaponDropped_ && droppedWeaponLanded_ && !defeated_;
    // 浮かべた武器は手に持っていた時より大きく見せるので、その倍率までは許す（膝つきの突き立ては止まっている扱いにしない）
    probe.restingWeaponMaxScale = weaponScale_ * kOfferScaleBoost;
    // AttachWeaponToHandBoneが手の骨へ付けるのと同じ条件の時だけ、手と武器の離れ具合を比べる
    probe.checkHand = !weaponDropped_ && !motionApplied_ && !defeated_ && !monster_;
    if (probe.checkHand) {
        const auto hand = object_->GetSkeleton().FindJointIndex(motionFrame_.handBone);
        probe.handFound = hand.has_value();
        if (hand.has_value()) {
            const Matrix4x4 world = Multiply(object_->GetSkeleton().GetJoint(*hand).skeletonSpaceMatrix, object_->GetWorldMatrix());
            probe.handPosition = { world.m[kTranslationRow][0], world.m[kTranslationRow][1], world.m[kTranslationRow][2] };
        }
    }
    return probe;
}

} // namespace engine::game
