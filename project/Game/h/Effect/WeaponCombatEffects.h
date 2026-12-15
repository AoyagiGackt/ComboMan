/** @file WeaponCombatEffects.h
 * @brief 武器が敵に当たった時と敵を倒した時の演出を、本編とタイトルのデモで共通に出すクラスを定義するファイル
 */
#pragma once

#include "ElementEffect.h"
#include "GamePlaySceneTypes.h"

namespace engine::graphics {
class Camera;
class BladeFlashEffect;
}

namespace engine::game {
class Player;
class CameraShaker;
class HitEscalation;
class ComboFeelDirector;

/** @brief プレイヤーと敵の姿勢から共通の武器演出を出す */
class WeaponCombatEffects {
    using WeaponEnemyHit = gamePlayScene::WeaponEnemyHit;
public:
    /** @brief 戦闘場面が所有する描画先を借りる */
    WeaponCombatEffects(Player* player, engine::graphics::ParticleManager* particles, CameraShaker* shaker,
        std::mt19937& rng, HitEscalation* escalation, ComboFeelDirector* feel,
        engine::graphics::BladeFlashEffect& blades, engine::graphics::Camera* camera, bool allowFeedback = true)
        : player_(player), pm_(particles), shaker_(shaker), rng_(rng), hitEscalation_(escalation),
          comboFeel_(feel), bladeFlash_(blades), camera_(camera), allowFeedback_(allowFeedback) {}
    /** @brief 敵に攻撃が当たった位置へ星・リング・火花を出す（どの攻撃が敵に入ったかを敵側で見せる） */
    void EmitEnemyHitEffect(const Vector3& enemyPos, const Vector4& color, float strength,
        int extraBurstCount, float ringRadius);
    /** @brief 属性名ごとの追加命中演出を出す（近接・固有技で共通） */
    void EmitElementalHitEffect(const WeaponData& weapon, const Vector3& enemyPos, int comboStep);
    /** @brief 属性名ごとの追加命中演出を出す（近接・固有技で共通） */
    void EmitElementalHitEffect(const std::string& element, const Vector4& color, const Vector3& enemyPos, float scale);
    /** @brief UpdateStyleTechniqueParticles()の下請け 格闘コンボヒット時の斬撃・属性パーティクルを発生させる */
    void EmitComboHitParticles(const Vector3& ppos);
    /** @brief 連続突きの1回ごとに、前へ伸びる穂先の残像を高さを変えて出す（重なって穂先の壁に見える） */
    void EmitFlurryStreaks(const Vector3& ppos);
    /** @brief 近接が当たった時の武器ごとの演出と音 */
    void EmitWeaponStyleHit(const Vector3& position, bool finisher);
    /** @brief コンボの締めが当たった瞬間に、足元から床を這って広がる衝撃と、武器の色の残り火を出す（画面を光らせずに重さを出す） */
    void EmitComboFinisherAccent(const Vector3& position);
    /** @brief UpdateStyleTechniqueParticles()の下請け 武器固有技（ダガー以外）発動時に技ごとの見た目を出す */
    void EmitWeaponSkillCastParticles(const Vector3& ppos);
    /** @brief 固有技が決まった瞬間の共通演出（閃光・停止・揺れ・刃の明滅・大きな弾け）を当たり外れに関係なく出す */
    void EmitWeaponSkillImpact(const Vector3& center, const Vector4& color, bool slashLine);
    /** @brief 近接コンボのモーション中、装備武器の色で手元にトレイル残像を発生させ続ける */
    void UpdateWeaponTrail(int rank);
    /** @brief 近接モーション中、武器の先から属性ごとの粒子を零す（火の粉・水滴・冷気など） */
    void EmitWeaponElementAura(const std::string& element, const Vector4& color, const Vector3& weaponPos);
    /** @brief 属性エフェクトに渡す粒子の発生先・乱数・プレイヤーの向き・刃の位置をまとめる */
    ElementEffectContext ElementContext();
    /** @brief 攻撃していない間に武器へ属性をまとわせるか（覚醒中か、スタイルランクが高い時に確率で） */
    bool ShouldEmitIdleAura(int rank);
    /** @brief 道中の敵への命中位置に武器と属性の演出を重ねる */
    void EmitWeaponEnemyHitEffects(const Vector3& enemyPos, const gamePlayScene::WeaponEnemyHit& hit);
    /** @brief 近接の硬直時間を段から求める */
    static float MeleeHitstunSeconds(const MeleeAttackDef* attack);
    /** @brief 敵に段ごとの吹き飛びと硬直を与える */
    void ApplyReaction(EnemyEntity& enemy, const WeaponEnemyHit& hit, bool skillSequence);
    /** @brief 撃破位置に共通の破片と敵種別の粒子を出す */
    void EmitDefeat(const Vector3& pos, const std::string& kind);
private:
    Player* player_; ///< 武器と姿勢を見るプレイヤー
    engine::graphics::ParticleManager* pm_; ///< 粒子を出す先
    CameraShaker* shaker_; ///< カメラの揺れ（揺らさない場面ではnullptr）
    std::mt19937& rng_; ///< 演出のばらつきに使う乱数
    HitEscalation* hitEscalation_; ///< 当て続けた数で演出を強める物
    ComboFeelDirector* comboFeel_; ///< 刃の軌跡と締めの手応え
    engine::graphics::BladeFlashEffect& bladeFlash_; ///< 刃の明滅
    engine::graphics::Camera* camera_; ///< 演出の向きを決めるカメラ
    bool allowFeedback_ = true; ///< 効果音・画面フラッシュ・ヒットストップと振動を出すか
};

} // namespace engine::game
