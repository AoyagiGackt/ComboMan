/// @file Player.h
/// @brief プレイヤーキャラクターの物理・アクション・スタイルシステムを定義するファイル
#pragma once
#include "AfterImageRenderer.h"
#include "IPositionTarget.h"
#include "AutoComboAssist.h"
#include "Animation.h"
#include "CollisionConfig.h"
#include "ComboMotion.h"
#include "GameConstants.h"
#include "MeleeCombo.h"
#include "Model.h"
#include "Object3d.h"
#include "Skeleton.h"
#include "SkinCommon.h"
#include "SkinnedModel.h"
#include "SkinnedObject3d.h"
#include "PlayerTypes.h"
#include "PlayerWeaponVisuals.h"
#include "StaticModelOverride.h"
#include <algorithm>
#include <bitset>
#include <memory>
#include <vector>
namespace engine {
class Input;
}
namespace engine::graphics {
class ModelCommon;
}

namespace engine::game {
using engine::AABB;
using engine::Collider;
using engine::Input;
using engine::graphics::Model;
using engine::graphics::ModelCommon;
using engine::graphics::Object3d;
using engine::graphics::Skeleton;
using engine::graphics::SkinCommon;
using engine::graphics::SkinnedModel;
using engine::graphics::SkinnedObject3d;

enum class WeaponType; // Weapon.hで定義

/// @brief プレイヤーキャラクターを制御するクラス
/// @note スタイリッシュアクション（コンボ・ブリンク・固有技・覚醒乱舞）と
/// ローグライト用のスキル補正（SkillMods）を統合管理する
class Player : public IPositionTarget {
public:
    // ══════════════════════════════════════════════════════
    // 公開型とライフサイクル
    // ══════════════════════════════════════════════════════

    /// @brief ローグライトのスキルによる各種パラメータ補正を保持する構造体
    /// @note RunDataのスキル一覧をApplySkillMods()に渡して適用する
    struct SkillMods {
        float blinkDistMult = 1.0f; ///< ブリンク距離の倍率
        int comboMaxBonus = 0; ///< コンボ最大数への加算
        float fireIntervalMult = 1.0f; ///< 連射間隔の倍率（<1 = 速く）
        float gaugeChargeMult = 1.0f; ///< 覚醒ゲージ蓄積量の倍率
        float speedMult = 1.0f; ///< 移動速度の倍率
        float jumpMult = 1.0f; ///< ジャンプ力の倍率
        int juggleMaxBonus = 0; ///< 乱舞スラッシュ数への加算
    };

    /// @brief プレイヤーを初期化する
    /// @param modelCommon モデル共通設定のポインタ
    void Initialize(ModelCommon* modelCommon);

    /// @brief 入力に基づいてプレイヤーの物理とアクションを毎フレーム更新する
    /// @param input    入力マネージャー
    /// @param enemyPos 乱舞スラッシュのターゲット座標（デフォルトは原点）
    void Update(Input* input, const Vector3& enemyPos = { }, bool enemySolid = false, bool useStageFloor = false);

    /** @brief プレイヤーモデルを描画する */
    void Draw();

    /// @brief 見た目のトランスフォーム行列だけを再計算する（ゲームロジックは一切進めない）
    /// @note Object3dのUpdate()はカメラのVP行列込みで定数バッファを書くため、
    /// ステージエディタ中など本体Updateを止めたままカメラだけ動く状況でこれを呼ばないと
    /// 古いカメラ行列のまま描画されて、モデルが画面に張り付いて見える
    void RefreshVisualTransforms();
    /**
     * @brief 演出用に、入力と物理を進めずに見た目だけを通常どおり進める（向き・待機/落下のアニメ・武器の付け方）
     * @param airborne 宙にいるならtrue（落下のアニメにする）
     * @param bodyRotation 向きの回転に足す体の回転（ラジアン、xを負にすると後ろへのけぞる）
     * @param moving 歩行アニメを選ぶならtrue（既定は待機）
     * @note 開始演出の降下など、シーンが位置を直接動かしている間に毎フレーム呼ぶ
     */
    void UpdateCinematicPose(bool airborne, const Vector3& bodyRotation = {}, bool moving = false);
    /** @brief 入口演出用に本体の倍率と本体・装備の透明度を設定する */
    void SetPortalAppearance(float scale, float alpha);
    /** @brief やられ演出を始める（攻撃モーションを打ち切り、武器を手から放して構えないアニメにする） */
    void BeginDefeatPose();
    /** @brief 手放した近接武器の位置とZ軸回りの回転を決める（BeginDefeatPoseの後、UpdateCinematicPoseの前に毎フレーム呼ぶ） */
    void SetDroppedWeaponPose(const Vector3& position, float spinZ);
    /** @brief 演出中のアニメの再生速度（1=通常、0で止める、倒れたまま動かなくする時は0） */
    void SetCinematicAnimationSpeed(float speed);
    /** @brief 演出の間だけ、加算モーションの代わりに掛けるポーズレイヤー（nullptrで加算モーションへ戻す、レイヤーは呼び出し側が持ち続ける） */
    void SetCinematicPoseLayer(const engine::graphics::IPoseLayer* layer);
    /** @brief 本体と持ち物の色とリムライトの色を決める（演出用の分身を黒く見せる時など、UpdateVisualStateを通さない時だけ残る） */
    void SetAppearanceTint(const Vector4& color, const Vector3& rimColor);
    /** @brief 見た目の向きに足す縦軸回りの角度（ラジアン、闘技場で横へ回り込む時に進む方を向かせる、当たり判定の向きは変えない） */
    void SetVisualYawOffset(float radians) {
        visualYawOffset_ = radians;
    }
    /**
     * @brief 次の更新の始めに横へずらす量を足す（ボスの吸い込みなど、外から引っ張る時に使う）
     * @note ずらした後の壁や床との当たりは、いつもどおりResolveBlockCollisionが解く
     */
    void AddExternalShiftX(float dx) {
        externalShiftX_ += dx;
    }
    /** @brief 外から位置を決めている間（ブランコにつかまっている間など）、重力で溜まる落ちる速さを捨てる */
    void HoldInAir() {
        StopVerticalMotion();
    }
    /**
     * @brief つかまっていた物から飛び出す
     * @param jumpScale ふつうのジャンプの強さに掛ける倍率
     * @param extraVelocityY 足す縦の速さ（1フレームに進む量、揺れの勢いを乗せる時に使う）
     * @note 空中にいる扱いにしてジャンプした合図を出す、横の勢いは場面がAddExternalShiftXで足す
     */
    void LeapFromHold(float jumpScale, float extraVelocityY);
    /** @brief 左右の移動入力が無くても走りのアニメにするか（闘技場で横へ回り込んでいる間） */
    void SetStrafeMoving(bool moving) {
        strafeMoving_ = moving;
    }
    /** @brief 手に持つ近接武器の握りの回転に足す角度（ラジアン、演出用の分身の持ち方を直す時に使う） */
    void SetHeldWeaponGripOffset(const Vector3& radians) {
        heldGripOffset_ = radians;
    }
    /**
     * @brief 戦わずに歩くだけの状態にするか（マップを移動する時）
     * @note 武器を持たず（手にも構えにも出さない）、攻撃・回避・持ち替えを受け付けず、走りの代わりに歩く、ジャンプはできる
     */
    void SetExplorationMode(bool exploring) {
        explorationMode_ = exploring;
    }
    /**
     * @brief 乱舞中でない時、渡した敵のどれとも一定距離以上重ならないようX座標を押し出す
     * @note プレイヤーが敵を押しのけず、敵の手前で止まるようにする（地形との判定ResolveBlockCollisionより前に呼ぶ）
     */
    void ResolveEnemyOverlaps(const std::vector<Vector3>& enemyPositions);

    /// @brief ステージ上のsolidブロックとの当たり判定を解決する（Update()の後に毎フレーム呼ぶ）
    /// @param blocks StageEditor::GetSolidColliders()等で得たワールドAABB一覧
    /// @note 上に乗れば着地・横から当たれば壁として押し出す、ブロックを動かせば次フレームから追従する
    void ResolveBlockCollision(const std::vector<AABB>& blocks);
    /** @brief 武器投げの入力、飛行と地形への衝突を進める */
    void UpdateWeaponThrow(Input* input, const std::vector<AABB>& blocks);
    /** @brief 命中した投擲を終了し投げた時の威力を返す */
    float ConsumeWeaponThrowHit(const AABB& target);
    /** @brief fromからtoXへ横に投げた物が、地形とステージの端の手前で止まる横位置を返す */
    float ClampThrowX(const Vector3& from, float toX, float radius) const;
    /** @brief 投げた物の位置が地形の中に埋まっているか */
    bool IsThrowBuried(const Vector3& position) const;
    /** @brief 捨てて投げた武器がこのフレームに壁で止まったら、その位置を返して知らせを消す */
    bool ConsumeWeaponThrowWallHit(Vector3& outPosition);
    /** @brief 壊すために投げた武器が残り時間の中で飛んでいるか、壁に当たるか時間切れでfalseになる */
    bool HasWeaponInFlight() const { return weaponThrow_.secondsLeft > 0.0f; }
    /** @brief 投げた武器の今のワールド座標、HasWeaponInFlightがfalseの間は最後に止まった位置のまま */
    const Vector3& GetWeaponThrowPosition() const { return weaponThrow_.position; }
    /** @brief 演出へ移る時に飛行中の武器を消す */
    void ClearWeaponThrow() { weaponThrow_ = {}; }
    /** @brief 演出へ移る時に回避や連撃の残像を消す（演出の間は見た目の更新が止まり、残像が薄れずに残るため） */
    void ClearAfterImages() { afterImageRenderer_.Clear(); }
    /**
     * @brief 指定した位置の真下にある床へ立った時の位置を返す（足元より下で一番高いブロックの上面に足を合わせる）
     * @return 真下に床が無ければ、指定した位置をそのまま返す
     * @note 開始演出の着地点など、物理を進めずに床へ立たせたい時に使う
     */
    Vector3 FindStandingPosition(const Vector3& position, const std::vector<AABB>& blocks) const;

    /** @brief 乱舞フェーズを強制終了する（外部から撃破時などに呼ぶ） */
    void EndRampage();
    /**
     * @brief 次のUpdate()で乱舞が向かう相手の位置を渡す（渡さなければUpdate()のenemyPosを使う）
     * @note 1回のUpdate()にだけ効く、毎フレームUpdate()の前に呼ぶ
     */
    void SetRampageTarget(const Vector3& target) {
        rampageData_.target = target;
        rampageData_.hasTarget = true;
    }

    /** @brief 武器奪取の刺突モーションを頭から再生する（外部トリガー用、既存の斬撃を流用） */
    void PlayStealStab();
    /** @brief 持っている武器が砕けた時に、振っている途中のコンボと技を打ち切る */
    void CancelAttacksForWeaponBreak();
    /**
     * @brief 床を抜けて落ちた時に、指定した所へ置き直す（落ちる速さ・前のフレームの位置・技の途中の動きも消す）
     * @param position 置き直す位置
     */
    void PlaceAfterFallRescue(const Vector3& position);

    Player();
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    /// @brief ローグライトのスキル補正を適用する
    /// @param mods RunDataのスキル一覧から計算した補正値
    void ApplySkillMods(const SkillMods& mods) {
        skillMods_ = mods;
    }

    /** @brief 体の中心のワールド座標、立っている時は足元から体の半分の高さだけ上 */
    Vector3 GetPosition() const override {
        return pos_;
    }
    /** @brief スポーン位置を上書きする（Initialize直後に呼ぶこと） */
    void SetPosition(const Vector3& pos) override {
        pos_ = pos;
    }
    /** @brief ResetFrameFlagsで覚えたこのフレームの移動前の位置からのずれ横と縦だけで奥行きは常に0 */
    Vector3 GetFrameDisplacement() const {
        return { pos_.x - prevFrameX_, pos_.y - prevFrameY_, 0.0f };
    }
    /** @brief 横に動ける範囲をワールドのXで決める、移動・回避・ワープ・押し出しの行き先はこの範囲に丸める */
    void SetHorizontalBounds(float minX, float maxX);
    /// @brief 水面のY座標を設定する（WaterPool::GetSurfaceY()の値を渡す）
    /// @note 呼ばない場合は水中判定が無効のまま（水なしステージ用のデフォルト）
    void SetWaterLevel(float waterLevelY) {
        waterLevel_ = waterLevelY;
    }
    /** @brief 静的モデル（GetModel）を本体と同じ所に置く時の位置と倍率（切断の破片を本体に重ねる時など） */
    void GetStaticModelPlacement(Vector3& outPosition, float& outScale) const;
    /** @brief 残像・分身演出用の静的モデル（ボーンなし、現在のフォームの見た目）のポインタを返す */
    Model* GetModel() const {
        return rig_->staticModel;
    }

    /// @brief プレイヤーの現在位置からAABBコライダーを生成して返す
    /// @return 当たり判定に使用するCollider
    Collider GetCollider() const;
    /// @brief 被弾時の無敵時間を開始する
    /// @note 敵の攻撃判定がヒットした際にGamePlayScene側から呼ぶ
    void OnHit();
    /** @brief 被弾直後の無敵時間中、または回避の無敵中かどうかを返す */
    bool IsInvincible() const {
        return invincibleTimer_ > 0.0f || dodge_.active || warp_.active;
    }

    // ── 回避（前後ステップ、全区間無敵、コンボからキャンセル可）──
    /// @brief 回避ボタンの押下を先行入力として記憶する
    /// @param input 入力マネージャー
    /// @note ヒットストップ中はUpdate()が呼ばれず押下が捨てられるため、シーン側から毎フレーム（停止中も）呼ぶ
    /// 記憶した押下はplayer_params.jsonのdodgeBufferFramesの間だけ有効で、次にUpdate()が回った時に回避として消費される
    void BufferDodgeInput(Input* input);
    /** @brief 回避モーション中か（この間は敵の攻撃を受けない） */
    bool IsDodging() const {
        return dodge_.active;
    }
    /** @brief このフレームに回避を開始したか */
    bool JustDodged() const {
        return HasFrameEvent(FrameEvent::kDodged);
    }
    /// @brief 直近の回避で連続回避（スパム）が何回続いているかを返す
    /// @note 0なら間隔を空けた回避、2以上は危険のない場面での連打とみなしてスタイル評価を下げる材料にする
    int GetDodgeSpamCount() const {
        return dodge_.spamCount;
    }
    /// @brief 回避中に敵の攻撃を紙一重で避けた（ジャスト回避）ことを1回だけ成立させる
    /// @return 今回の回避でまだ報酬を受け取っていなければtrue（呼び出し側が加点・演出を行う）
    bool ConsumeJustDodge();
    /// @brief ジャスト回避直後の強化窓を開く（この間の攻撃は威力が上がる、回避を攻めの起点にするため）
    /// @param seconds 強化が続く秒数
    void BeginJustDodgeWindow(float seconds) {
        dodge_.justDodgeWindowTimer = (std::max)(dodge_.justDodgeWindowTimer, seconds);
    }
    /** @brief BeginJustDodgeWindowで開いた強化の時間が残っているか、毎フレームの更新で0まで減る */
    bool IsJustDodgeWindowActive() const {
        return dodge_.justDodgeWindowTimer > 0.0f;
    }

    // ── テレポート斬り（機動アクション、通常時は覚醒ゲージ少量消費+クールタイム、
    //    覚醒中はゲージ消費なし・距離延長・クールタイム短縮の強化版）──
    /** @brief テレポート中か（この間は敵の攻撃を受けない） */
    bool IsWarping() const {
        return warp_.active;
    }

    /// @brief 現在の武器と覚醒状態から攻撃ダメージ倍率を返す（覚醒中はweapons.jsonのawakened.damageMult）
    /// @note 素手・非覚醒時は1.0
    float GetAwakenedDamageMult() const;
    /** @brief 現在の武器と覚醒状態から固有技の判定範囲倍率を返す（非覚醒時は1.0） */
    float GetAwakenedSkillRadiusMult() const;
    /** @brief 現在の武器と覚醒状態からノックバック倍率を返す（非覚醒時は1.0） */
    float GetAwakenedKnockbackMult() const;

    /** @brief 足場か床に着いているか、着地の判定は縦の速さが0以下で足場の上面に届いた時だけtrueになる */
    bool IsOnGround() const {
        return onGround_;
    }
    /** @brief 攻撃の姿勢のプレビュー（とどめの演出などで取らせる姿勢）が残っているか */
    bool IsPreviewPoseActive() const {
        return previewWeaponActive_ || previewAnim_ != nullptr;
    }
    /** @brief 空中で出したコンボの段が着地するまで次の段へ進まず待っているか */
    bool IsComboWaitingForLanding() const {
        return meleeCombo_.WaitingForLanding();
    }
    /** @brief きりもみの段でないのに、体を回す行列が残っているか */
    bool HasStaleDrillRoll() const;
    /** @brief 見た目の種類を-1自動、0通常、1覚醒のどれかに固定する、範囲外の値は端に丸める */
    void SetVisualPreset(int preset) {
        visualPreset_ = std::clamp(preset, -1, 1);
    }
    /** @brief 見た目の種類、-1は覚醒しているかで毎フレーム自動に選ぶ */
    int GetVisualPreset() const {
        return visualPreset_;
    }
    /** @brief 差し替え用の静的モデル（とテクスチャ）を設定する、texturePathを省略すると白テクスチャになる */
    void SetStaticVisualModel(const std::string& modelPath, const std::string& texturePath = "");
    /** @brief 差し替えの見た目のモデルのパス、差し替えていない時は空 */
    const std::string& GetStaticVisualModelPath() const {
        return staticOverride_.GetModelPath();
    }
    /** @brief 差し替えの見た目のテクスチャのパス、差し替えていない時は空 */
    const std::string& GetStaticVisualTexturePath() const {
        return staticOverride_.GetTexturePath();
    }
    /** @brief このフレームにジャンプしたかを返す */
    bool JustJumped() const {
        return HasFrameEvent(FrameEvent::kJumped);
    }
    /** @brief このフレームに着地したかを返す */
    bool JustLanded() const {
        return HasFrameEvent(FrameEvent::kLanded);
    }
    /** @brief このフレームに水へ入ったかを返す */
    bool JustEnteredWater() const {
        return HasFrameEvent(FrameEvent::kEnteredWater);
    }
    /** @brief このフレームに水から出たかを返す */
    bool JustExitedWater() const {
        return HasFrameEvent(FrameEvent::kExitedWater);
    }

    /** @brief 覚醒ゲージの現在値を返す（0.0〜1.0） */
    float GetAwakenGauge() const {
        return awaken_.gauge;
    }
    /** @brief 覚醒中か、時間か覚醒ゲージのどちらかが尽きると自動で解ける */
    bool IsAwakened() const {
        return awaken_.isAwakened;
    }

    /// @brief 攻撃が実際に命中した際にシーン側の当たり判定から呼び、覚醒ゲージを加算する
    /// @note 空振りでは溜まらないよう、振った瞬間ではなく命中確定フレームで呼ぶこと
    /// @param amount 加算量（skillMods_.gaugeChargeMult込みで計算される）
    void ChargeAwakenGauge(float amount);
    /** @brief オートコンボを設定に関係なく一時的に止める（コンボ練習の間など、保存している設定は変えない） */
    void SetAutoComboSuppressed(bool suppressed) {
        autoComboSuppressed_ = suppressed;
    }

    // スタイル技フラグ（その1フレームだけtrue）
    /** @brief このフレームにコンボの攻撃が当たったかを返す */
    bool JustComboHit() const {
        return HasFrameEvent(FrameEvent::kComboHit);
    }
    /** @brief このフレームのコンボヒットが覚醒中の追加ヒット（多段の2発目以降）か */
    bool JustComboExtraHit() const {
        return HasFrameEvent(FrameEvent::kComboExtraHit);
    }
    /** @brief このフレームのコンボヒットが、当たりの前の連続突きの1回か（追加ヒットとしても数える） */
    bool JustComboFlurryHit() const {
        return HasFrameEvent(FrameEvent::kComboFlurryHit);
    }
    /** @brief このフレームに武器の持ち替え攻撃が当たったかを返す */
    bool JustWeaponSwitchHit() const {
        return HasFrameEvent(FrameEvent::kWeaponSwitchHit);
    }
    /** @brief 今のコンボの段を返す（1始まり、打ち上げ技は0） */
    int GetComboStep() const {
        return comboStep_;
    }
    /** @brief このフレームに近接攻撃の段を振り始めたかを返す */
    bool JustStartedSwing() const {
        return HasFrameEvent(FrameEvent::kSwingStarted);
    }
    /** @brief このフレームに覚醒したかを返す */
    bool JustAwakened() const {
        return HasFrameEvent(FrameEvent::kAwakened);
    }
    /** @brief 最後に入力した左右の向きを返す（+1=右、-1=左） */
    float GetLastDirX() const {
        return lastDirX_;
    }
    /** @brief 指定位置の方向へ向きだけ強制的に振り向かせる（ロックオン中、移動入力に関係なく敵の方を向かせる用） */
    void FaceTarget(const Vector3& targetPos) {
        lastDirX_ = (targetPos.x >= pos_.x) ? 1.0f : -1.0f;
    }
    /** @brief スキル補正込みのコンボ最大数を返す（現在の武器の地上コンボ段数基準） */
    int GetComboMax() const;

    /// @brief 進行中の近接攻撃の定義を返す（攻撃していなければnullptr）
    /// @note JustComboHit()のフレームにダメージ・ノックバック・打ち上げ・技IDの参照に使う
    const MeleeAttackDef* GetActiveMeleeAttack() const {
        return meleeCombo_.GetActive();
    }
    /** @brief 近接コンボの段を出している最中か、コンボが終わるか打ち切られるとfalse */
    bool IsMeleeAttacking() const {
        return meleeCombo_.IsAttacking();
    }
    /** @brief 固有技の連撃（剣舞など）を自動で出し切っている最中か（武器の疲労の対象外にする判定に使う） */
    bool IsSkillSequenceActive() const {
        return meleeCombo_.IsSequenceActive();
    }
    /// @brief 現在表示中の近接武器の手元ワールド座標を返す（武器トレイル演出用）
    /// @note 武器が表示されていない場合はプレイヤーの胸元あたりの位置を返す
    Vector3 GetActiveWeaponWorldPosition() const;
    /**
     * @brief 手に持っている近接武器の種類と、武器モデル空間→ワールドの行列を返す（刃の軌跡演出用）
     * @param outType   表示中の武器の種類
     * @param outMatrix 武器モデルのローカル座標に掛けるとワールド座標になる行列
     * @return 武器を手のボーンに持っている時だけtrue（非表示・投擲中はfalse）
     */
    bool GetHeldWeaponTransform(WeaponType& outType, Matrix4x4& outMatrix) const;
    /**
     * @brief 手に持つ近接武器（合体の相棒も）の、手に付けた後のワールド行列に掛ける補正を決め、すぐ付け直す（演出で武器が床へめり込まないように起こす時に使う）
     * @param correction ワールド座標で掛ける行列（単位行列で補正なし）
     */
    void SetHeldWeaponWorldCorrection(const Matrix4x4& correction);
    /** @brief 手に持つ近接武器の補正をなくす（付け直しは次に姿を更新した時） */
    void ClearHeldWeaponWorldCorrection() {
        weaponVisuals_.ClearCorrection();
    }

    /**
     * @brief 近接の段を指定時刻の姿勢で見せる（モーション編集のプレビュー用）
     * @param attack         見せる段
     * @param normalizedTime 段の経過割合（0〜1）
     * @note Update()を呼ばずに見た目だけを評価する、ヒット・前進・入力は一切発生しない
     */
    void PreviewMeleePose(const MeleeAttackDef* attack, float normalizedTime);
    /**
     * @brief 指定した武器を持たせて、近接の段を指定時刻の姿勢で見せる（コマンド表の見本用）
     * @param attack         見せる段（nullptrならプレビューを終える）
     * @param normalizedTime 段の経過割合（0〜1）
     * @param weapon         手に持たせて見せる武器（装備中の武器は変えない）
     */
    void PreviewMeleePose(const MeleeAttackDef* attack, float normalizedTime, WeaponType weapon);
    /** @brief 近接のプレビューを終えて攻撃していない状態へ戻す */
    void EndMeleePreview();
    /** @brief 残像を除いて本体と持っている武器だけを描く（コマンド表の見本用） */
    void DrawBodyAndWeapons();
    /**
     * @brief 見本のプレビュー中だけ、見た目の位置を本当の位置からずらす（踏み込み・空中の段を見せる）
     * @note 当たり判定や本当の位置は変えない、EndMeleePreview()で0に戻る
     */
    void SetPreviewOffset(const Vector3& offset) {
        previewOffset_ = offset;
    }
    /** @brief 加算モーションの保存キー（今表示しているリグのモデルファイル名） */
    const char* GetMotionRigId() const {
        return rig_->motionRigId;
    }
    /** @brief 加算モーションの掛かり具合（確認表示用）、トラック数と、そのうちリグにボーンが見つかった数 */
    void GetMotionLayerStats(int& outTracks, int& outApplied) const {
        outTracks = motionLayer_.GetLastTrackCount();
        outApplied = motionLayer_.GetLastAppliedCount();
    }
    /** @brief 今表示しているリグのスケルトン（ボーン一覧の表示用） */
    const engine::graphics::Skeleton& GetRigSkeleton() const {
        return rig_->object->GetSkeleton();
    }


    // スペースキー スピン連射
    /** @brief このフレームにスピン連射の弾を出したかを返す */
    bool JustSpinShot() const {
        return HasFrameEvent(FrameEvent::kSpinShot);
    }
    /** @brief 空中の回転角が逆さと見なす範囲に入っているか、回転が0に戻るとfalse */
    bool IsUpsideDown() const {
        return isUpsideDown_;
    }
    /** @brief 空中での回転角を返す（度、0=正立、180=逆さ） */
    float GetSpinAngle() const {
        return spinAngle_;
    }

    // 固有技（スペースキー、武器種別ごと、Dagger/Hammer/Ballは上のJust～ を使う）
    /** @brief このフレームに大剣・ハンマーの大地砕きが出たかを返す */
    bool JustGreatswordSlam() const {
        return HasFrameEvent(FrameEvent::kGreatswordSlam);
    }
    /** @brief グレートソード: 投げ回転斬りで大剣が静止し渦を巻いている最中か（飛行中・帰還中はfalse） */
    bool IsGreatswordSpinning() const;
    /** @brief このフレームに投げた大剣の渦の多段ヒットが出たかを返す */
    bool JustGreatswordSpinHit() const {
        return HasFrameEvent(FrameEvent::kGreatswordSpinHit);
    }
    /** @brief このフレームに大剣を投げたかを返す（発射の演出用） */
    bool JustGreatswordThrown() const {
        return HasFrameEvent(FrameEvent::kGreatswordThrown);
    }
    Vector3 GetGreatswordThrowPos() const; ///< 投げた大剣が静止している位置（渦の中心）
    /** @brief このフレームに斧の突進が出たかを返す */
    bool JustAxeCharge() const {
        return HasFrameEvent(FrameEvent::kAxeCharge);
    }
    bool IsAxeEnraged() const; ///< アックス: 突進後の怒り強化中か
    /** @brief アックスの怒り強化中に攻撃力へ掛けるべき倍率を返す（強化中でなければ1.0） */
    float GetAxeRageMult() const;
    /** @brief このフレームに鎌の回転を始めたかを返す */
    bool JustScytheSpin() const {
        return HasFrameEvent(FrameEvent::kScytheSpin);
    }
    /** @brief このフレームに固有技の攻撃判定が出たか（叩きつけ・スピン連射・鎌の回転・斧の突進のどれか） */
    bool JustWeaponSkillHit() const;

    // 覚醒乱舞（Sword + 覚醒 + L）
    /** @brief 乱舞の状態に入っているか、この間は通常の移動の入力を受け付けない */
    bool IsRampaging() const {
        return rampage_->IsActive();
    }
    /** @brief このフレームに覚醒乱舞を始めた（相手へ突進し始めた）か */
    bool JustStartedRampage() const {
        return HasFrameEvent(FrameEvent::kRampageStarted);
    }
    /** @brief 覚醒乱舞の、相手へ突進している途中か（打ち上げる前） */
    bool IsRampageDashing() const {
        return rampage_->IsActive() && !rampage_->IsJuggling();
    }
    /** @brief このフレームに乱舞の突進が届いて敵を打ち上げたか、次のフレームの初めに消える */
    bool JustLaunched() const {
        return HasFrameEvent(FrameEvent::kLaunched);
    }
    /** @brief このフレームに乱舞の一撃を出したかを返す */
    bool JustRampageHit() const {
        return HasFrameEvent(FrameEvent::kRampageHit);
    }
    /** @brief このフレームに乱舞の最後の一撃を出したかを返す */
    bool JustRampageFinish() const {
        return HasFrameEvent(FrameEvent::kRampageFinish);
    }
    /** @brief 今の乱舞で空中で斬った回数、上限は調整値の上限と習得した技の上乗せの合計 */
    int GetJuggleCount() const {
        return rampageData_.juggleSlashCount;
    }

    // フィニッシャースラッシュ（覚醒ゲージ満タン + F）
    /** @brief このフレームに締めの斬撃（フィニッシャー）を出したかを返す */
    bool JustFinisherSlash() const {
        return HasFrameEvent(FrameEvent::kFinisherSlash);
    }
    /** @brief フィニッシャーの溜めの最中か、溜めの間は移動と覚醒を受け付けず溜め終わると一閃のモーションへ移る */
    bool IsFinisherCharging() const {
        return finisher_.charging;
    }

private:
    playerTypes::DodgeState dodge_; ///< 回避の状態
    playerTypes::WarpState warp_; ///< テレポート斬りの状態
    playerTypes::AwakenState awaken_; ///< 覚醒の状態
    playerTypes::RampageData rampageData_; ///< 覚醒乱舞の途中の値
    playerTypes::FinisherState finisher_; ///< フィニッシャーの溜めの状態
    /** @brief 装備を現在のボーンへ付け直して武器の行列を更新する */
    void UpdateAttachedWeapons();

    // ══════════════════════════════════════════════════════
    // 物理設定と状態データ
    // ══════════════════════════════════════════════════════
    // ゲームプレイの調整値はResources/Config/player_params.json（PlayerTuning）が持つ
    // ここに残す定数は判定の許容誤差と見た目だけ

    static constexpr Vector3 kDefaultSpawnPosition = { 8.0f, 0.4f, 0.0f };
    static constexpr float kBodyHalfExtent = 0.5f; ///< 当たり判定はpos_を中心とした1x1x1
    // 通常ステージの左右端はStageEditorのsolid配置物で制御する
    float minX_ = -1000.0f;
    float maxX_ = 1000.0f;

    // 水中判定（水なしステージでは無効化された状態のままにする）
    static constexpr float kWaterLevelDisabled = -1.0f;

    Vector3 pos_ = kDefaultSpawnPosition;
    float waterLevel_ = kWaterLevelDisabled; // SetWaterLevel()で上書きされるまで水中判定は無効
    float velocityY_ = 0.0f;
    float groundVisualCorrection_ = 0.0f; // 実ブロック床と通常地面の高さ差を見た目だけへ反映
    bool useStageFloor_ = false; // 配置床がある場合は固定高さの地面で着地させない
    bool onGround_ = true;
    int visualPreset_ = -1; // -1=自動、0=Alien、1=Mech
    bool prevOnGround_ = true;
    float prevFrameX_ = 0.0f; ///< このフレームの移動前のX（壁にめり込んだ時に、入ってきた側へ押し戻すのに使う）
    float prevFrameY_ = 0.0f; ///< このフレームの移動前のY（床の上面を上から越えたかを見る、速さから逆算すると空中攻撃で速さを弱めた分ずれる）

    bool inWater_ = false;
    bool prevInWater_ = false;

    // 1フレームだけ立つ出来事（毎フレーム冒頭でまとめて消す、シーン側はJust～()で読む）
    enum class FrameEvent {
        kJumped,
        kLanded,
        kEnteredWater,
        kExitedWater,
        kDodged,
        kComboHit,
        kComboExtraHit,
        kComboFlurryHit,
        kWeaponSwitchHit,
        kAwakened,
        kSpinShot,
        kGreatswordSlam,
        kGreatswordSpinHit,
        kGreatswordThrown,
        kAxeCharge,
        kScytheSpin,
        kLaunched,
        kRampageHit,
        kRampageFinish,
        kFinisherSlash,
        kSwingStarted,
        kRampageStarted,
        kCount
    };
    std::bitset<static_cast<size_t>(FrameEvent::kCount)> frameEvents_;
    /** @brief このフレームの出来事の印を立てる（onがfalseなら消す） */
    void SetFrameEvent(FrameEvent e, bool on = true) {
        frameEvents_.set(static_cast<size_t>(e), on);
    }
    /** @brief このフレームにその出来事が起きたか、ResetFrameFlagsでフレームの初めに全部消える */
    bool HasFrameEvent(FrameEvent e) const {
        return frameEvents_.test(static_cast<size_t>(e));
    }

    // 被弾後の無敵時間
    float invincibleTimer_ = 0.0f;

    // 回避（レーン制なので前後のみ、移動入力があればその方向、無ければ向きの逆へバックステップ）

    // テレポート斬り（向いている方向へ短距離ワープする機動アクション、全区間無敵、コンボからキャンセル可）

    // 向き（最後に入力した横方向+1=右-1=左）
    float lastDirX_ = 1.0f;
    playerTypes::WeaponThrow weaponThrow_;
    playerTypes::ThrowTerrain throwTerrain_; ///< 投げた武器を止める地形
    /** @brief 飛行中の武器の移動区間が指定した半径で当たれば投擲を終える */
    float ConsumeWeaponThrowHit(const AABB& target, float radius);
    float visualYawOffset_ = 0.0f; ///< 見た目の向きだけに足す角度
    bool strafeMoving_ = false; ///< 横へ回り込んでいて走りのアニメにするか
    float externalShiftX_ = 0.0f; ///< 次の更新の始めに横へずらす量（AddExternalShiftXで足して使ったら0に戻す）
    bool explorationMode_ = false; ///< 戦わずに歩くだけの状態か（マップを移動する時）
    Vector3 heldGripOffset_ { }; ///< 近接武器の握りの回転に足す角度
    /** @brief 見た目の縦軸回りの向き（左右の向きにSetVisualYawOffsetの角度を足したもの） */
    float FacingYaw() const {
        return (lastDirX_ >= 0.0f ? gameConstants::kHalfPi : -gameConstants::kHalfPi) + visualYawOffset_;
    }

    // 覚醒ゲージ

    // スタイル技（L / Kキー）
    bool weaponSwitchAttackPending_ = false;
    bool weaponSwitchAttackActive_ = false;
    float weaponSwitchWindow_ = 0.0f;
    int comboStep_ = 0;

    // 近接コンボ（武器タイプ別の段・タイミング・スイングはMeleeCombo.cppのテーブルが持つ）
    MeleeComboController meleeCombo_;
    AutoComboAssist autoCombo_; ///< オプションのオートコンボ（GameSettings::autoComboを毎フレーム反映）
    bool autoComboSuppressed_ = false; ///< trueの間はオートコンボを設定に関係なく止める（コンボ練習中）
    /// 段ごとの加算モーション（両リグのSkinnedObject3dが参照するので、リグより先に宣言して長く生存させる）
    ComboMotionLayer motionLayer_;
    float stanceWeight_ = 0.0f; ///< 武器の構えの効き具合（技の間は0へ、振り終えると1へ寄せる）
    /** @brief 今の段と経過割合を加算モーションのレイヤーへ渡す（リグを評価する直前に呼ぶ） */
    void SyncMotionLayer();
    /** @brief きりもみ中だけ、胸の高さを軸に向いている方向のまわりで体を回す（それ以外は通常の位置・回転に戻す） */
    void ApplyDrillRoll();
    /** @brief 持っている武器の構えを、技を振っていない間だけ重ねる（技の間は素早く薄める） */
    void SyncStanceLayer(bool attacking);
    /** @brief フィニッシャーの溜めで取る構え（持っている武器の地上の最後の段、武器が無ければnullptr） */
    const MeleeAttackDef* FinisherChargePose() const;
    /** @brief フィニッシャーの溜めの進み具合（0で溜め始め、1で溜めきった） */
    float FinisherChargeProgress() const;
    const engine::graphics::Animation* previewAnim_ = nullptr; ///< プレビュー中に設定済みのベースアニメ（毎フレームのクリップ複製を避ける）
    /** @brief プレビューで差し替えた攻撃の姿勢から、今の接地・構えに合った移動系のアニメへ入り直す */
    void LeavePreviewAnimation();
    bool previewWeaponActive_ = false; ///< プレビュー中に装備とは別の武器を持たせているか
    WeaponType previewWeapon_ { }; ///< プレビュー中に持たせている武器
    Vector3 previewOffset_ { }; ///< プレビュー中だけ見た目の位置に足すずれ
    float launchFollowTimer_ = 0.0f; ///< 打ち上げ直後の追撃ジャンプ強化の残り秒数

    // 体の空中回転（ボールの固有技で使う、度、0=正立、180=逆さ）
    bool isUpsideDown_ = false;
    float spinAngle_ = 0.0f;

    // 固有技で共通の水平ダッシュ（瞬間移動に見えないよう、開始位置→目標位置へ短時間でイージング移動する）
    // ヒット判定は移動完了フレームで発生させること
    using DashMotion = playerTypes::DashMotion;
    /** @brief 現在位置からworldDeltaXぶん先（minX_/maxX_でクランプ）へダッシュを開始する */
    void BeginDash(DashMotion& dash, float worldDeltaX);
    /** @brief ダッシュを1フレーム進める（pos_.xを更新）、ちょうど完了したフレームだけtrueを返す */
    bool AdvanceDash(DashMotion& dash);

    // 覚醒乱舞（Sword + 覚醒 + L）

    // リムライト（本体・手持ち武器で共通）
    static constexpr Vector3 kRimColor = { 0.4f, 0.9f, 1.0f };
    static constexpr float kRimPower = 2.5f;
    static constexpr float kRimIntensity = 1.2f;
    static constexpr float kFinisherRimBoost = 3.0f; // フィニッシャーの溜めが深まるほど足すリムの強さ

    // ブロックとの当たり判定の許容値
    static constexpr float kTopCrossTolerance = 0.01f; // 上面を跨いだとみなす高さの誤差
    static constexpr float kSideOverlapMargin = 0.05f; // 側面判定で上下の縁を無視する幅
    static constexpr float kStackedBlockGap = 0.05f; // 床のすぐ上に積まれたブロックとみなす隙間（これより離れた浮いたブロックの下でも床に立てる）
    static constexpr float kLandingSnapTolerance = 0.05f; // 上面へ吸着させる高さの許容

    // 体の旋回（度）
    static constexpr float kFullTurnDegrees = 360.0f;
    static constexpr float kUpsideDownMinDegrees = 90.0f; // この範囲の角度では逆さとみなす
    static constexpr float kUpsideDownMaxDegrees = 270.0f;

    // スキル補正（ローグライト）
    SkillMods skillMods_;

    // Physics Stateパターン
    // 水中/水上で横移動・重力・ジャンプの処理を切り替える
    /** @brief 環境ごとの移動と重力処理を抽象化する物理状態 */
    class IPhysicsState {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IPhysicsState() = default;
        /** @brief 水中・地上それぞれの移動と重力を1フレーム進める */
        virtual void Update(Player& player, Input* input) const = 0;
    };
    /** @brief 地上環境の移動と重力処理を適用する物理状態 */
    class GroundedPhysicsState;
    /** @brief 水中環境の浮力と移動処理を適用する物理状態 */
    class UnderwaterPhysicsState;
    /** @brief 水中かどうかに合った物理状態を返す */
    static const IPhysicsState& GetPhysicsState(bool inWater);

    // Rampage Stateパターン
    // 覚醒乱舞の進行フェーズ（未発動/打ち上げ/空中追撃）ごとに攻撃入力の意味と
    // 毎フレームの物理更新内容を切り替える
    /** @brief 覚醒乱舞の段階固有処理を抽象化する状態 */
    class IRampageState {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IRampageState() = default;
        /** @brief 乱舞の段階ごとに攻撃入力を扱う */
        virtual void HandleAttackInput(Player& player, Input* input, const Vector3& enemyPos) const = 0;
        /** @brief 乱舞の段階ごとにプレイヤーの動きを進める */
        virtual void UpdatePhysics(Player& player, const Vector3& enemyPos) const = 0;
        /** @brief 乱舞中か（未発動状態だけfalse） */
        virtual bool IsActive() const {
            return true;
        }
        /** @brief 空中追撃の段階か */
        virtual bool IsJuggling() const {
            return false;
        }
    };
    /** @brief 覚醒乱舞を開始していない通常状態 */
    class InactiveRampageState;
    /** @brief 覚醒乱舞の打ち上げ段階を処理する状態 */
    class LaunchRampageState;
    /** @brief 覚醒乱舞の空中追撃段階を処理する状態 */
    class JuggleRampageState;
    // 各段階の共有インスタンス（段階はステートレスで、状態クラスの定義はPlayerRampageStates.cppに閉じる）
    static const IRampageState& InactiveRampage();
    /** @brief 打ち上げ中の共有インスタンスを返す */
    static const IRampageState& LaunchRampage();
    /** @brief 空中連撃中の共有インスタンスを返す */
    static const IRampageState& JuggleRampage();
    const IRampageState* rampage_ = &InactiveRampage(); ///< 覚醒乱舞の進行フェーズ

    // 覚醒残像
    AfterImageRenderer afterImageRenderer_;

    // アウトラインパス後に通常描画PSOへ戻すために保持（Player::Draw()で使用）
    ModelCommon* modelCommon_ = nullptr;
    StaticModelOverride staticOverride_; ///< 見た目の差し替えモデル（差し替えている間は本体と武器の代わりに描く）

    // スキンメッシュ描画の共通設定（両フォームのリグで共有）
    std::unique_ptr<SkinCommon> skinCommon_;

    // 見た目1体ぶんのリグ、通常時と覚醒中でモデルごと差し替えるため、
    // アニメーションや武器アタッチ先ボーン名などモデル依存の情報をセットで持つ
    // （アセットパス・アニメ名の定義はCharacterVisuals.hのkNormalRigVisual / kAwakenedRigVisual）
    /** @brief 通常/覚醒フォーム1体ぶんのモデル・アニメーション・武器アタッチ用ボーン名一式 */
    using CharacterRig = playerTypes::CharacterRig;
    CharacterRig normalRig_; ///< 通常フォーム
    CharacterRig awakenedRig_; ///< 覚醒フォーム（メカ）
    CharacterRig* rig_ = &normalRig_; ///< 現在表示中のリグ（覚醒の開始/終了で切り替え）

    // Weapon Behavior Strategyパターン
    // 武器種別ごとのスペースキー挙動（固有技の連撃・投げ回転斬り・滞空ホバーなど）を切り替える
    // 技ごとのクールタイムや進行中の状態は各Behaviorが持ち、Playerには下の固有技から使う操作だけで触る
    /** @brief 装備武器ごとの固有技を抽象化するStrategy（プレイヤー1人につき武器種ぶんのインスタンスを持つ） */
    class IWeaponBehavior {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IWeaponBehavior() = default;
        /** @brief 装備している間だけ毎フレーム呼ぶ（固有技の入力と発生） */
        virtual void Update(Player& player, Input* input) = 0;
        /**
         * @brief 装備に関係なく毎フレーム呼ぶ（クールタイムの消化、手元を離れた技の進行）
         * @param cooldownStep このフレームに減らすクールタイム（覚醒中の短縮込み）
         */
        virtual void Tick(Player&, Input*, float cooldownStep) {
            (void)cooldownStep;
        }
        /** @brief 回避・ワープで踏み込み系の動きを打ち切る */
        virtual void Interrupt() { }
        /** @brief 武器を持ち替えた時に進行中の技をすべて仕切り直す */
        virtual void OnUnequipped() {
            Interrupt();
        }
        /** @brief 着地した（空中で使い切る技の回数を戻す） */
        virtual void OnLanded() { }
        /** @brief 武器が手元を離れていて近接コンボを出せない状態か */
        virtual bool IsDisarmed() const {
            return false;
        }
        /**
         * @brief 手元を離れて飛んでいる武器の見た目の位置と回転
         * @return 飛んでいる間だけtrue（持ち替え後も描き続ける）
         */
        virtual bool GetThrownPose(Vector3& outPosition, float& outSpinZ) const {
            (void)outPosition;
            (void)outSpinZ;
            return false;
        }
        /** @brief 攻撃ボタンで通常コンボの代わりに覚醒乱舞を始めるか */
        virtual bool StartsRampage(const Player&) const {
            return false;
        }
        /** @brief 固有技の連撃の締めで地面を叩き衝撃波を出すか */
        virtual bool SlamsOnSkillFinish() const {
            return false;
        }
        /** @brief 体の空中回転を保ったままにするか、falseならこのフレームで正立に戻す */
        virtual bool KeepsSpin(const Player&) const {
            return false;
        }
    };
    /** @brief 固有技の連撃（剣舞・百裂突き・大車輪など）を出すStrategy */
    class SkillSequenceBehavior;
    /** @brief 短剣: 地上は固有技の連撃、空中は1回だけの空中ダッシュ */
    class DaggerBehavior;
    /** @brief ボール: スピン連射と空中回転 */
    class BallBehavior;
    /** @brief 大剣: 投げ回転斬り */
    class GreatswordBehavior;
    /** @brief 鎌: 滞空ホバー */
    class ScytheBehavior;
    /** @brief 斧: バーサーク突進 */
    class AxeBehavior;
    /** @brief 武器種ごとのBehaviorの実体一式（定義はPlayerWeaponBehaviors.cpp） */
    struct WeaponBehaviorSet;
    std::unique_ptr<WeaponBehaviorSet> weaponBehaviors_;
    /** @brief 武器の種類に対応する振る舞いを返す */
    IWeaponBehavior& BehaviorFor(WeaponType type);
    /** @brief 武器の種類に対応する振る舞いを返す（読み取り専用） */
    const IWeaponBehavior& BehaviorFor(WeaponType type) const;
    /** @brief 全武器のBehaviorの踏み込み系の動きを打ち切る（回避・ワープ用） */
    void InterruptWeaponSkills();
    /** @brief 全武器のBehaviorの進行中の技を仕切り直す（持ち替え用） */
    void ResetWeaponSkills();
    /** @brief 全武器のBehaviorのクールタイムと、手元を離れた技を進める */
    void TickWeaponSkills(Input* input, float cooldownStep);
    /** @brief 着地を全武器のBehaviorへ知らせる */
    void NotifyWeaponSkillsLanded();

    // 固有技から使う操作（Behaviorはこれらを通してPlayerに触る）
    /** @brief 空中で縦の速度を止める */
    void StopVerticalMotion() {
        velocityY_ = 0.0f;
    }
    /** @brief 落下速度をminVelocityYより速くならないよう抑える */
    void LimitFallSpeed(float minVelocityY) {
        velocityY_ = (std::max)(velocityY_, minVelocityY);
    }
    /** @brief 今のリグの指定クリップを攻撃モーションとして再生する */
    void PlaySkillAnim(engine::graphics::Animation CharacterRig::* clip, float speed);
    /** @brief 体を空中で回す（1周したら0へ戻す） */
    void AddSpin(float degrees);
    /** @brief 投げた武器などを浮かせる高さの位置（足元のpos_から胸の高さへ上げた位置） */
    Vector3 GetSkillHoldPosition() const;
    /** @brief ステージの左右端に収めたX座標 */
    float ClampToStageX(float x) const {
        return std::clamp(x, minX_, maxX_);
    }
    /** @brief 習得した技による強化の倍率と上乗せの値、移動・跳躍の速さ・コンボの段数・乱舞の回数に掛かる */
    const SkillMods& GetSkillMods() const {
        return skillMods_;
    }

    /**
     * @brief Spaceが押され、クールタイムが明けていれば、武器の固有技の連撃を始める
     * @param input           入力
     * @param type            武器タイプ（連撃表の選択に使う）
     * @param cooldown        その武器の固有技クールタイム（始めたらcooldownSecondsを入れる）
     * @param cooldownSeconds 次に出せるまでの秒数
     * @return 連撃を始めたらtrue
     */
    bool TryStartSkillSequence(Input* input, WeaponType type, float& cooldown, float cooldownSeconds);

    // 手に持つ近接武器・合体の素材の見た目（何を持たせるかはAttachActiveWeaponsが毎フレーム決めて渡す）
    PlayerWeaponVisuals weaponVisuals_;

    float portalAlpha_ = 1.0f; ///< 入口演出時の輪郭の透明度
    bool weaponsDropped_ = false; ///< やられ演出で武器を手放したか（手に付けず）
    Vector3 droppedWeaponPosition_ {}; ///< 手放した近接武器の位置（やられ演出が毎フレーム決める）
    float droppedWeaponSpin_ = 0.0f; ///< 手放した近接武器のZ軸回りの回転

    // Anim Stateパターン
    // 移動系のアニメーション状態ごとに、遷移した瞬間に再生するモーションを切り替える
    /** @brief アニメーション状態ごとのモーション選択を抽象化する状態 */
    class IAnimState {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IAnimState() = default;
        /** @brief この状態へ遷移した瞬間に対応するモーションを再生する */
        virtual void Enter(Player& player, bool hold, bool isMoving) const = 0;
    };
    /** @brief 立ち姿勢のモーションを再生する状態 */
    class IdleAnimState;
    /** @brief 走りモーションを再生する状態 */
    class RunAnimState;
    /** @brief ジャンプモーションを再生する状態 */
    class JumpAnimState;
    /** @brief 泳ぎモーションを再生する状態 */
    class SwimAnimState;
    /** @brief 攻撃モーション再生中の状態（モーションはPlayAttackAnim側で設定済み） */
    class AttackAnimState;
    // 各状態の共有インスタンス（状態の定義はPlayerVisuals.cppに閉じる）
    static const IAnimState& IdleAnim();
    /** @brief 走りアニメーションの共有インスタンスを返す */
    static const IAnimState& RunAnim();
    /** @brief ジャンプアニメーションの共有インスタンスを返す */
    static const IAnimState& JumpAnim();
    /** @brief 泳ぎアニメーションの共有インスタンスを返す */
    static const IAnimState& SwimAnim();
    /** @brief 攻撃アニメーションの共有インスタンスを返す */
    static const IAnimState& AttackAnim();
    const IAnimState* animState_ = &IdleAnim(); ///< 再生中のアニメーション状態
    bool animHold_ = false; ///< 武器持ちバリエーション（IdleHold/RunHold）を再生中か
    float attackAnimTimer_ = 0.0f; ///< 攻撃モーションの残り再生秒数（0以下で通常状態へ復帰）

    // フィニッシャー 静止集中 → 一閃

    /** @brief 左右の移動入力ぶんstepだけ横へ動かして向きを更新する */
    void ApplyHorizontalInput(Input* input, float step);
    /** @brief 押している左右の向き（-1/+1、押していなければ0、両方なら左を優先） */
    float GetHeldMoveDirection(Input* input) const;

    /**
     * @brief 移動・接地状況から再生すべきアニメーション状態を切り替える
     * @param isMoving 左右に移動しているか
     * @param airborne 宙にいるか（ふだんは接地状態の逆、演出中は演出側が決める）
     */
    void UpdateAnimationState(bool isMoving, bool airborne);

    /** @brief 攻撃モーションを頭から再生して再生し切るまで状態遷移をロックする */
    void PlayAttackAnim(const engine::graphics::Animation& anim, float speed);
    /**
     * @brief 近接の段を始める（土台は構えの待機アニメにして振りの動きは段ごとの加算モーションだけで付ける）
     * @note 共通の斬りアニメを土台にすると、加算が終わった後の動きがどの武器も同じに見えるため、段の長さで土台も終える
     */
    void PlayMeleeStepAnim(const MeleeAttackDef& attack);

    // Update()分割ヘルパー（呼び出し順に定義、詳細はPlayer.cpp参照）
    /** @brief 毎フレーム冒頭でJust～系の単発フラグ（ジャンプ・着地・被弾等）を全てリセットする */
    void ResetFrameFlags();
    /// @brief 回避入力の受付と回避移動の進行を処理する
    /// @param input 入力マネージャー
    /// @note 近接コンボ中でも受け付けてコンボを打ち切る（武器切替キャンセルと並ぶ逃げ道）
    /// フィニッシャー溜め中・乱舞中・水中は受け付けない
    void HandleDodge(Input* input);
    /// @brief テレポート斬り入力の受付とワープ移動の進行を処理する
    /// @param input 入力マネージャー
    /// @note 覚醒ゲージがplayer_params.jsonのwarpGaugeCost未満の時は通常時は発動しない（覚醒中はゲージ消費なしで発動可）
    /// 近接コンボ中でも受け付けてコンボを打ち切る回避と同じくフィニッシャー溜め中・乱舞中・水中は受け付けない
    void HandleWarp(Input* input);
    /** @brief 今ワープを始められるか（妨げる状態でなく、ゲージかクールタイムの条件を満たしているか） */
    bool CanStartWarp() const;
    /** @brief ロックオンを押しながら、向いている方（ロック中は敵の方）へ移動入力しているか */
    bool IsWarpChordHeld(Input* input) const;
    /** @brief 回避・ワープの水平移動を1フレーム進め、移動時間に達したかを返す */
    bool AdvanceHorizontalMove(float& timer, float duration, float startX, float targetX);
    /// @brief 数字キー/十字キーによる武器スロット切り替えを処理する
    /// @param input 入力マネージャー
    void HandleStyleSwitch(Input* input);
    /** @brief 上昇中に頭がブロックの下面を横切っていたら、下面の直下へ戻して上昇を止める */
    void StopAtCeiling(const std::vector<AABB>& blocks);
    /** @brief このフレームにブロックの上面へ上から着いたか（上がってくる床への浅い食い込みも着地と数える） */
    bool LandsOnTop(const AABB& b, float feetYBeforeResolve) const;
    /** @brief ブロックの上に立った時に体が収まるすき間があるか（積んだ壁の継ぎ目には乗らないようにする） */
    bool HasClearanceAbove(const AABB& candidate, const std::vector<AABB>& blocks) const;
    /** @brief 床の中に沈んでいたら上面へ戻す */
    void RecoverFromSinking(const std::vector<AABB>& blocks);
    /** @brief 1フレームで壁を丸ごと越えていたら、越えた壁の手前で止める */
    void StopAtPassedWall(const std::vector<AABB>& blocks);
    /** @brief 側面から重なっているブロックの外へ横に押し出す */
    void PushOutOfSides(const std::vector<AABB>& blocks, float feetYBeforeResolve);
    /** @brief 足元付近に上面があるブロックのうち一番高い物へ着地させる */
    void LandOnBlocks(const std::vector<AABB>& blocks, float feetYBeforeResolve);
    /** @brief 振っている段の開始・命中・踏み込み・滞空を処理する */
    void UpdateMeleeStep(const MeleeAttackDef& atk);
    /// @brief 近接攻撃コンボ・打ち上げ・乱舞（Lキー）の入力受付とコンボ進行を処理する
    /// @param input 入力マネージャー
    /// @param enemyPos 乱舞攻撃のターゲット座標
    void HandleMeleeCombat(Input* input, const Vector3& enemyPos);
    /// @brief フィニッシャースラッシュ（Fキー）の発動条件判定と、静止溜め→解放までの進行を処理する
    /// @param input 入力マネージャー
    void HandleFinisherSlash(Input* input);
    /// @brief スペースキーによる武器固有技（ダッシュ斬り・間合い外し・大地砕き等）の入力とクールダウンを処理する
    /// @param input 入力マネージャー
    void HandleWeaponSkill(Input* input);
    /// @brief 覚醒乱舞の現フェーズに応じた突進/追撃物理を進め、ヒットフレームで斬撃モーションを再生する
    /// @param enemyPos 乱舞スラッシュのターゲット座標
    void UpdateRampagePhysics(const Vector3& enemyPos);
    /// @brief 覚醒の発動判定（Rキー）とゲージ消費、時間切れ/ゲージ切れによる覚醒終了を処理する
    /// @param input 入力マネージャー
    void UpdateAwakenState(Input* input);
    /// @brief 乱舞中でない時、敵と一定距離以上重ならないようX座標を押し出す
    /// @param enemyPos 押し出し判定に使う敵の座標
    void ResolveEnemyOverlap(const Vector3& enemyPos);
    /** @brief 水面Yとの比較で入水/出水を判定して入水時は落下速度を減衰させる */
    void UpdateWaterState();
    /// @brief 覚醒残像・アニメーション状態・プレイヤー色などUpdate()末尾の表示関連処理をまとめて更新する
    /// @param input 入力マネージャー（移動入力の参照に使用）
    void UpdateVisualState(Input* input);
    /** @brief 現在のスタイルに対応する近接武器を、手のボーンへ追従させる */
    void AttachActiveWeapons();
};

} // namespace engine::game
