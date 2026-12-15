/**
 * @file EnemyEntity.h
 * @brief ローグライトの戦闘で使用する汎用敵エンティティを定義するファイル
 */
#pragma once
#include "Animation.h"
#include "BossMotion.h"
#include "EnemyBodyTuning.h"
#include "CollisionConfig.h"
#include "EnemyTuning.h"
#include "EnemyLookTuning.h"
#include "EnemyFightStyle.h"
#include "IEnemyEntity.h"
#include "Model.h"
#include "ModelCommon.h"
#include "Object3d.h"
#include "ReachPoseLayer.h"
#include "SkinCommon.h"
#include "SkinnedModel.h"
#include "SkinnedObject3d.h"
#include "Vector4.h"
#include "Weapon.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <vector>
namespace engine::graphics {
class MeshSliceEffect;
}
namespace engine::game {
using engine::graphics::Model;
using engine::graphics::ModelCommon;
using engine::graphics::Object3d;
using engine::graphics::SkinCommon;
using engine::graphics::SkinnedModel;
using engine::graphics::SkinnedObject3d;

/** @brief 武器の属性で敵に残る状態（燃焼・凍結など）、中身はシーンが属性の設定から入れて、毎フレーム進める */
struct EnemyElementStatus {
    std::string element; ///< 属性名（空なら状態なし）
    Vector4 color = { 1.0f, 1.0f, 1.0f, 1.0f }; ///< 演出の色
    float remaining = 0.0f; ///< 残りの秒数
    float tickTimer = 0.0f; ///< 次の継続ダメージまでの秒数
    float emitTimer = 0.0f; ///< 次に状態の粒を出すまでの秒数

    /** @brief 属性の状態が残っているか、残り秒数が尽きるか属性名が空なら状態なし */
    bool IsActive() const {
        return remaining > 0.0f && !element.empty();
    }
};

/** @brief 武器と一緒に切り替える体と装備の描画資源 */
class EnemyEquipmentVisuals {
    friend class EnemyEntity;
    /** @brief 表示アニメーションの種類（攻撃ステートと歩行状態の組み合わせから決まる） */
    enum class VisualAnim {
        kIdle, ///< 立ち姿勢
        kRun, ///< 接近歩行中の走り
        kAttack, ///< 予備動作〜攻撃中
    };

    static constexpr Vector3 kDefaultWeaponScale = { 0.14f, 0.14f, 0.14f };
    // 本体・武器のモデル実体はModelManagerが所有・共有する（同種の敵/同じ武器なら読み込みは1回だけで済む）
    Model* model_ = nullptr;
    std::unique_ptr<SkinCommon> skinCommon_;
    SkinnedModel* animatedModel_ = nullptr;
    std::unique_ptr<SkinnedObject3d> object_;
    engine::graphics::Animation idleAnimation_;
    engine::graphics::Animation runAnimation_;
    engine::graphics::Animation attackAnimation_;
    EnemyBodyDef body_; ///< 使っている体（enemy_bodies.jsonから生成時に選んだもの）
    VisualAnim animationState_ = VisualAnim::kAttack;
    Model* weaponModel_ = nullptr;
    std::unique_ptr<Object3d> weaponObject_;
    Vector3 weaponScale_ = kDefaultWeaponScale; ///< 落とした・浮かべた武器の大きさ（手に持つ間は体の模型の倍率を掛ける）
    float weaponBaseYaw_ = 0.0f; ///< 武器のモデルの向きの補正（ハンマーや鎌のように、刃がプレイヤーと同じ向きになるよう回す角度）
    Vector3 baseWeaponScale_ = kDefaultWeaponScale;
};

/**
 * @brief ローグライト戦闘シーンで使用する汎用の敵エンティティクラス
 * @note HP管理・打ち上げ物理・撃破判定を提供する
 * SetMaxHp()で種別（Normal/Elite/Boss）ごとのHPを設定してから使用すること
 */
class EnemyEntity : public IEnemyEntity, private EnemyEquipmentVisuals {
public:
    EnemyEntity();
    /** @brief 台本で使う候補の描画資源を開始時にそろえる */
    void PrepareScriptedWeapons(ModelCommon* common, const Vector3& position, const std::vector<WeaponType>& weapons);
    /** @brief 用意済みの体と装備に切り替えて指定位置へ復帰する */
    void SpawnScripted(WeaponType weapon, const Vector3& position, bool airborne, float playerX);
    /** @brief 台本の踏み込みに合わせて予備動作と攻撃の姿勢を選ぶ */
    void SetScriptedAttackPhase(bool preparing, bool striking);
    /**
     * @brief モデルを生成してワールド座標を設定して初期化する
     * @param modelCommon モデル共通設定
     * @param startPos    初期ワールド座標
     * @param weaponType  持たせる武器（体はenemy_bodies.jsonで武器ごとに選ぶ）
     * @param stageBoss   ステージのボスか（ボスの体を使う）
     */
    void Initialize(ModelCommon* modelCommon, const Vector3& startPos,
        WeaponType weaponType = WeaponType::kSword, bool stageBoss = false, const std::string& monsterKind = {});

    /**
     * @brief 物理・アニメーションを毎フレーム更新する
     * @param playerX プレイヤーのワールドX座標（自分から見た左右どちらを向くか判定するために使う）
     * @note 接地中（!isLaunched_）の高さはここでは変えない、地形に合わせた高さの変更はUpdateTerrain()が行う
     */
    void Update(float playerX);

    /** @brief プレイヤーの高さを教える（高い所にいるなら近づいて壁を登る、Update()の前に呼ぶ） */
    void SetTargetHeight(float y) {
        targetY_ = y;
        hasTargetHeight_ = true;
    }

    /**
     * @brief 地形に合わせて高さを変える（壁を登る・段差に乗る・足場から落ちる）
     * @param solids 地形のブロック（敵の体を含まない）
     * @note Update()で歩いた後、壁からの押し出しの前に呼ぶ
     */
    void UpdateTerrain(const std::vector<engine::AABB>& solids);
    /**
     * @brief 段差を登らない敵（ステージのボスなど）の体の真ん中が段差の中に入っていたら、近い方の横の外へ出す
     * @param solids 地形のブロック（敵の体を含まない）
     * @note 深く入り込むと壁からの押し出しは上下に重なっただけとみなして押し出さないので、ここで出す
     */
    void PushOutOfEmbeddedBlocks(const std::vector<engine::AABB>& solids);
    /** @brief 飛ぶ種類が上下の動きで足場に入った時、浅い方（上か下）へ押し出す（UpdateTerrainから呼ぶ） */
    void PushHoverOutOfBlocksVertically(const std::vector<engine::AABB>& solids);
    /**
     * @brief 飛ぶ種類が足場の下に入り込んだ時、横につながった足場の近い方の端へ少しずつずらす（真上が塞がれて元の高さへ戻れないため）
     * @param block 上から塞いでいる足場
     * @param solids 当たり判定の一覧（つながった足場を探す）
     * @param halfWidth 体の半分の幅
     */
    void SlideOutFromUnderBlock(const engine::AABB& block, const std::vector<engine::AABB>& solids, float halfWidth);
    /** @brief 撃破後に浮かべる武器の横の位置と上下の範囲を、壁・天井・段差に刺さらないように決める */
    void PlaceOfferClearOfTerrain(const std::vector<engine::AABB>& solids);
    /**
     * @brief 高さyでxが箱の中にあれば、近い方の箱の横の外へずらしたxを返す（どの箱の中でもなければそのまま）
     * @param z 奥行き（2.5Dなので箱の奥行きの範囲に入っている物だけ見る）
     */
    static float StepOutOfBlocksX(float x, float y, float z, const std::vector<engine::AABB>& solids);

    /**
     * @brief 吹き飛ばされた敵が、壁を突き抜けたり屋根の上などの届かない所へ行ったら倒す
     * @param solids 地形のブロック（敵の体を含まない、閉じた扉も含む）
     * @return この呼び出しで倒した時true
     * @note Update()の後、UpdateTerrain()と壁からの押し出しの前に呼ぶ（押し出されると突き抜けたか分からなくなる）
     */
    bool ResolveBlownAway(const std::vector<engine::AABB>& solids);

    /**
     * @brief 宙にいる間（打ち上げ・跳ねる）の上下を地形に合わせる（頭が上の箱に当たったら止め、着地する高さを真下の床にする）
     * @param solids 地形のブロック（敵の体を含まない、閉じた扉も含む）
     * @note 宙にいる間はUpdateTerrain()が高さを見ないので、StopAtWallsEnteredThisFrame()の後に呼ぶ
     */
    void ResolveAirborneTerrain(const std::vector<engine::AABB>& solids);

    /**
     * @brief 落としている途中の武器を地形に合わせる（箱の中で手を離れたら体の上へ戻して上の箱で止め、真下の床に置く）
     * @param solids 地形のブロック（敵の体を含まない、閉じた扉も含む）
     * @note 倒れた体や台本で動く敵も含め、毎フレーム呼ぶ
     */
    void ResolveDroppedWeaponTerrain(const std::vector<engine::AABB>& solids);

    /**
     * @brief 跳ねて近づく（スライムなど、被弾の吹き飛びとは別なので、壁や高い所で止まっても倒れない）
     * @param dirX   跳ぶ向き（+1で +X）
     * @param speedX 横の強さ（コンボの締めの吹き飛びと同じ単位）
     * @param speedY 上の強さ（打ち上げと同じ単位）
     */
    void Hop(float dirX, float speedX, float speedY);

    /** @brief 持ち場に縛らずプレイヤーを追うか（戦いが始まったステージのボス、離れて安全地帯にされないように） */
    void SetChaseUnleashed(bool unleashed) {
        chaseUnleashed_ = unleashed;
    }

    /**
     * @brief このフレームの横の動きで新しく壁へ入った・壁をまたいだ敵を、来た側の壁際で止める（勢いも消す）
     * @param solids 地形のブロック（敵の体を含まない、閉じた扉も含む）
     * @return 壁際で止めた時true
     * @note ResolveBlownAway()の後、UpdateTerrain()の前に呼ぶ、前のフレームから埋まっていた壁は壁からの押し出しに任せる
     */
    bool StopAtWallsEnteredThisFrame(const std::vector<engine::AABB>& solids);

    /** @brief 壁と当たる体の横幅の半分を返す（モンスターは素材の大きさに合わせる） */
    float WallBodyHalfWidth(float fallback) const override {
        return monsterBodyHalfWidth_ > 0.0f ? monsterBodyHalfWidth_ : fallback;
    }
    /** @brief 壁と当たる体の高さを返す（モンスターは素材の大きさに合わせる） */
    float WallBodyHeight(float fallback) const override {
        // 見た目を大きくしている敵（ステージのボス）は、頭の高さも同じ倍率で高くして天井にめり込ませない
        return monsterBodyHeight_ > 0.0f ? monsterBodyHeight_ : fallback * look_.scale;
    }

    /**
     * @brief 敵の動き方（"basic" "flying" "healer"）を設定して動き方ごとの色に塗る
     * @note 名前を見るのはここだけで、以降の振る舞いの違いは動き方のクラスに任せる（未知の名前はbasic扱い）
     */
    void SetArchetype(const std::string& archetype);
    /** @brief 動き方の名前（レベルJSONのspawnType）が空を飛ぶ動き方か（エディタの配置チェック用） */
    static bool IsFlyingArchetype(const std::string& archetype);
    /**
     * @brief 近接で殴ってくる敵か（武器の既定では槍とボールが投擲＝遠隔扱い、enemy_fight_styles.jsonのattackで変えられる）
     * @note 近接敵は間合いに入るまで攻撃を始めず、発生時は自分の前方だけに判定を出す（GamePlayScene側）
     */
    bool IsMeleeAttacker() const;
    /** @brief 回り込みの移動中だけプレイヤーとの押し離しを解除する */
    bool PassesThroughPlayer() const override { return preparation_ == Preparation::kCrossing; }
    /** @brief 周りの味方を回復する回復役か */
    bool IsHealer() const {
        return archetype_->HealsAllies();
    }
    /** @brief 持ち場の高さで浮遊し続ける飛行型か */
    bool IsFlying() const {
        return archetype_->Hovers();
    }
    /** @brief flying/healerやモンスターなど、武器色で塗り替えず自前の色で見分けさせる敵か */
    bool HasArchetypeColor() const {
        return archetype_->HasOwnColor() || IsMonster();
    }

    /**
     * @brief 見た目を騎士からモンスターのモデルに差し替える（動き・攻撃・被弾の挙動は騎士と同じものを使う）
     * @param modelCommon モデル共通設定
     * @param kind        "Slime" "Bat" "Dragon" "Skeleton"のいずれか（未知の名前なら騎士のまま）
     * @note 武器は持たないので手元の武器モデルは描画しない
     */
    void SetMonsterVisual(ModelCommon* modelCommon, const std::string& kind);
    /** @brief モンスターの見た目か */
    bool IsMonster() const {
        return monster_;
    }
    /** @brief モンスターの種類の名前（enemy_params.jsonのvisualsの名前、モンスターでなければ空） */
    const std::string& GetMonsterKind() const {
        return monsterKind_;
    }

    /** @brief 最終装備と配置の指定から生成時の見た目を設定する */
    void ApplyFieldWeaponColor();
    /** @brief 装備と配置に応じた見た目を設定する */
    void ApplySpawnLook(bool hasWeapon, bool stageBoss);
    /** @brief 経過時間に応じてボスの縁の光を更新する */
    void UpdateRimPulse(float dt);
    /** @brief 体格の倍率、武器の種類とステージのボスかでenemy_looks.jsonの値から決まり体と武器の大きさと手元の位置に掛かる */
    float GetVisualScale() const { return look_.scale; }

    /** @brief モデルを描画する */
    void Draw();

    /** @brief 所持武器を識別するための表示色を設定する（被弾フラッシュが明けた後に戻る基準色になる） */
    void SetColor(const Vector4& color) {
        baseColor_ = look_.BodyColor(color);
        SetBodyColor(baseColor_);
        SetWeaponColor(color);
    }
    /** @brief 武器の元の色を決める、被弾の光や属性の色はこの色を元に毎フレーム混ぜる */
    void SetWeaponColor(const Vector4& color) {
        weaponBaseColor_ = color;
        if (weaponObject_) {
            weaponObject_->SetColor(color);
        }
    }

    /**
     * @brief 体と武器のふちを光らせる（味方のボスを敵と見分けるために使う）
     * @param color 光の色
     * @param power 鋭さ（大きいほど細いふち）
     * @param intensity 強さ（0以下なら光らせない）
     */
    void SetRimGlow(const Vector3& color, float power, float intensity);

    /**
     * @brief 上方向の初速を与えて打ち上げる
     * @param velY 上方向速度（正の値）
     */
    void Launch(float velY);
    /**
     * @brief 近接コンボのヒットに対する吹き飛び・打ち上げを与える
     * @param knockDirX  水平ノックバック（向き×強さ）
     * @param knockY     打ち上げ量（閾値を超えると打ち上げ）
     * @param switchPull 武器切替ヒットの吸い寄せか
     * @param playerX    プレイヤーのワールドX座標
     * @param finisher   コンボの締めか（途中の段は間合いに留め、締めだけ大きく吹き飛ばす）
     */
    void ApplyComboReaction(float knockDirX, float knockY, bool switchPull,
        float playerX, bool finisher = false);
    /**
     * @brief 被弾硬直を与える（硬直中は歩かず攻撃も進めず、のけぞった姿勢になる）
     * @param seconds         硬直時間（既に長い硬直が残っていれば延長しない）
     * @param interruptAttack 予備動作・攻撃中の動作を潰して待機へ戻すか
     */
    void ApplyHitstun(float seconds, bool interruptAttack);
    /** @brief 被弾の硬直の秒数が残っているか、硬直は重なると長い方を残す */
    bool IsInHitstun() const {
        return hitstunTimer_ > 0.0f;
    }
    /** @brief 打ち上げられてから床に着くまでの間か、着地したフレームでfalseになる */
    bool IsLaunched() const {
        return isLaunched_;
    }

    /**
     * @brief 大技の締めで斜め上へ大きく打ち飛ばして回転させながら飛ばす（撃破済みでも飛ばす）
     * @param dirX 打ち飛ばす向き（+1/-1）
     * @note 持っていた武器は打たれたその場に落とす
     */
    void ApplyHomeRun(float dirX);
    /** @brief 持っている武器をその場に落とす（以後は本体から離れて地面に転がる） */
    void DropWeapon();
    /** @brief 武器を落としたか、SetMaxHpで敵を出し直すと持っている状態へ戻る */
    bool HasDroppedWeapon() const {
        return weaponDropped_;
    }
    /** @brief 武器を奪いに行く位置（落とした武器があればそこ、倒れていれば寝た体の真ん中、それ以外は足元） */
    Vector3 GetWeaponPickupPosition() const;

    /** @brief 自動テストの監視が見た目のずれを調べるための様子 */
    struct VisualProbe {
        Vector3 expectedBody {}; ///< 当たりの位置から決めた体の置き場所
        Vector3 actualBody {}; ///< 体のモデルが実際に置かれた位置
        bool monsterLook = false; ///< モンスターの見た目か（上下に揺れて奥へずれるので横だけ比べる）
        bool checkHand = false; ///< 武器を手の骨に付けているはずか（技の動きの最中・倒れた後・落とした後はfalse）
        bool handFound = false; ///< 手の骨が見つかったか
        Vector3 handPosition {}; ///< 手の骨の位置
        Vector3 weaponPosition {}; ///< 武器のモデルの位置
        Vector3 weaponScale {}; ///< 武器のモデルの大きさ
        bool weaponResting = false; ///< 武器が止まって見えているか（生きている敵が落として床に落ち着いた・撃破後に浮かべ終わった）
        bool weaponLying = false; ///< 武器を床に横に寝かせているか（先が上を向いていない）
        Vector3 restingWeaponMaxScale {}; ///< 止まっている武器（落とした・浮かべた）が取ってよい一番大きい大きさ（手に持つ間だけの倍率が残っていないかを見る）
    };
    /** @brief 見た目のずれを調べるための様子を返す */
    VisualProbe ProbeVisuals() const;
    /**
     * @brief 落とした武器を指定位置へ寄せる（武器回収の吸い込み演出用）
     * @param target 寄せる先
     * @param rate   1フレームで寄せる割合（0〜1）
     */
    void PullDroppedWeaponToward(const Vector3& target, float rate);
    /** @brief 倒れた時に、武器を地面に突き立てて膝をつくか（ステージのボスだけtrueにする、武器も落とさなくなる） */
    void SetKneelOnDefeat(bool kneel) {
        kneelOnDefeat_ = kneel;
    }
    /** @brief 倒れて膝をついているか（とどめの演出を始められる状態か） */
    bool IsKneeling() const {
        return kneelOnDefeat_ && defeated_ && !weaponDropped_ && !monster_;
    }
    /** @brief 武器を描かないようにするか（とどめで武器を抜き取られた後に隠す） */
    void SetWeaponHidden(bool hidden) {
        weaponHidden_ = hidden;
    }
    /** @brief 属性で残った状態（燃焼・凍結など）を読み書きする */
    EnemyElementStatus& ElementStatus() {
        return elementStatus_;
    }
    /** @brief 属性の状態で歩く速さに掛ける倍率を設定する（1で元どおり） */
    void SetStatusSpeedScale(float scale) {
        statusSpeedScale_ = scale;
    }
    /**
     * @brief 属性の状態による継続ダメージを与える（端数は持ち越し、HPは1より下げない）
     * @note 倒す処理（膝つき・とどめ・武器を落とす）は攻撃が当たった時の流れに任せるため、継続ダメージでは倒さない
     */
    void TakeStatusDamage(float amount) {
        if (defeated_ || hp_ <= 1) {
            return;
        }
        damageCarry_ += (std::max)(amount, 0.0f);
        const int whole = (std::min)(static_cast<int>(damageCarry_), hp_ - 1);
        damageCarry_ -= static_cast<float>(whole);
        hp_ -= whole;
    }

    /** @brief 指定秒数だけ行動を遅くする */
    void ApplySlow(float seconds) {
        slowTimer_ = (std::max)(slowTimer_, seconds);
    }

    /**
     * @brief この敵の時間だけを遅くする（歩き・攻撃・吹き飛び・アニメのすべて、台本で動かしている間は遅くしない）
     * @param seconds 遅くする長さ（秒）
     * @param scale 遅い間に進める割合（0〜1）
     */
    void ApplyTimeSlow(float seconds, float scale);
    /** @brief ApplyTimeSlowによる遅れの秒数が残っているか */
    bool IsTimeSlowed() const {
        return timeSlowTimer_ > 0.0f;
    }
    /** @brief 横へ飛んでいる速さ（1フレームの距離、右が正） */
    float GetKnockVelX() const {
        return knockVelX_;
    }
    /** @brief 横へ飛んでいる速さを決め直す（ほかの敵に当たって勢いが落ちた時など） */
    void SetKnockVelX(float velocity) {
        knockVelX_ = velocity;
    }
    /** @brief 打ち上げか締めの大きな吹き飛びを受けて、まだ落ち着いていないか */
    bool IsBlownAway() const {
        return blownAway_;
    }
    /**
     * @brief このフレームまでに壁か床で跳ね返っていれば、その場所を受け取って知らせを消す
     * @param position 跳ね返った位置
     * @param onWall 壁ならtrue、床ならfalse
     * @return 跳ね返っていればtrue
     */
    bool ConsumeBounce(Vector3& position, bool& onWall);

    /** @brief 予備動作が明けて弾を撃ち出す瞬間のフレームだけtrue（弾の発射トリガー用） */
    bool JustFiredAttack() const {
        return justFiredAttack_;
    }
    /** @brief 予備動作に入った瞬間のフレームだけtrue（シーン側が警告演出を出して回避のタイミングを読めるようにする） */
    bool JustStartedTelegraph() const {
        return justStartedTelegraph_;
    }
    /** @brief 予備動作中か（本体を警告色に寄せる等、攻撃が来ることを見た目で伝えるために使う） */
    bool IsTelegraphing() const {
        return attackState_->IsTelegraph() && !defeated_ && !isLaunched_;
    }

    /** @brief 攻撃がヒットした際に与えるダメージ量を返す */
    int GetAttackDamage() const;

    /** @brief 近接の攻撃が前方へ届く距離、持っている武器の動き方で変わる */
    float GetMeleeReach() const;

    /** @brief 近接が当たった時に鳴らす手応えの名前（hit_effects.jsonのimpacts）、重い武器ほど強く揺らすために分ける */
    const char* GetMeleeImpactName() const;

    /** @brief この敵だけの強さの倍率を設定する（エディタで作った敵の種類から、HPはSetMaxHpに渡す側がGetHpScale()を掛ける） */
    void SetStatScales(float hpScale, float damageScale, float speedScale) {
        hpScale_ = hpScale;
        damageScale_ = damageScale;
        speedScale_ = speedScale;
    }
    /** @brief エディタで作った敵の種類から入る体力の倍率、1で基本の体力のまま */
    float GetHpScale() const {
        return hpScale_;
    }

    /**
     * @brief ダメージを与えるHPが0以下になると撃破状態になる
     * @param dmg 与えるダメージ量（デフォルト1）
     */
    void TakeDamage(int dmg = 1) {
        if (defeated_) {
            return;
        }
        hitFlashTimer_ = kHitFlashDuration; // 白く光って一瞬膨らむ（当たった手応えを見た目でも返す）
        hp_ -= dmg;
        if (hp_ <= 0) {
            hp_ = 0;
            defeated_ = true;
            InterruptPattern();
            // 撃破後もUpdate自体は落下・吸収演出のため続くが、歩行アニメだけはその場で完全停止する
            if (object_) {
                object_->SetAnimSpeed(0.0f);
            }
        }
    }

    /**
     * @brief 端数を含むダメージを与える（1未満の端数は次のヒットへ持ち越す）
     * @param amount 与えるダメージ量（疲労で減った近接ダメージなど）
     * @note 端数しか溜まっていないヒットでも被弾フラッシュは出す（当たったこと自体は伝える）
     */
    void TakeDamageScaled(float amount) {
        if (defeated_) {
            return;
        }
        damageCarry_ += (std::max)(amount, 0.0f);
        const int whole = static_cast<int>(damageCarry_);
        damageCarry_ -= static_cast<float>(whole);
        if (whole > 0) {
            TakeDamage(whole);
        } else {
            hitFlashTimer_ = kHitFlashDuration;
        }
    }

    /**
     * @brief 最大HPを設定して現在HPをリセットする
     * @param v 設定する最大HP値
     */
    void SetMaxHp(int v) {
        maxHp_ = v;
        hp_ = v;
        damageCarry_ = 0.0f;
        weaponDropped_ = false;
        weaponPulled_ = false;
        offerTimer_ = 0.0f;
        homeRunSpinTimer_ = 0.0f;
        defeated_ = false;
        corpseFallStarted_ = false;
        corpseFloorY_.reset();
        corpsePulled_ = false;
        kneelPoseApplied_ = false;
        weaponHidden_ = false;
        motionActive_ = false;
        motionApplied_ = false;
        motionAnimOverride_ = motionAnimOverride_ || !motionAnimName_.empty();
        motionAnimName_.clear();
        if (object_) {
            object_->SetAnimSpeed(1.0f);
            object_->SetPoseLayer(nullptr);
        }
        // 浮かべた時に大きくした武器を手に持つ大きさへ戻す
        if (weaponObject_) {
            weaponObject_->SetScale(weaponDropped_ ? weaponScale_ : HeldWeaponScale());
        }
    }

    /** @brief HPをamountだけ回復する（maxHpを超えない、撃破済みは復活しない、増えた時は体を一瞬緑に光らせる） */
    void Heal(int amount);

    /**
     * @brief AIを止めている間（ポーズ・開始演出など）も、向きだけは指定したX座標の方へ合わせる
     * @note 向きはふだんUpdate()の中でしか決めないため、一度も動かさないと初期の向き（奥行き方向）のままになる
     */
    void FaceTowardX(float targetX);

    /** @brief 倒れた後、まだ床まで落とし始めていないか（StageEditorが真下の床を探してDropCorpseTo()を呼ぶ） */
    bool NeedsCorpseFloor() const {
        return defeated_ && !corpseFallStarted_;
    }
    /** @brief 倒れた体が落ち終えて止まっているか（足場が消えた時に落とし直すため、StageEditorが毎フレーム真下の床を確かめる） */
    bool IsCorpseResting() const {
        return defeated_ && corpseFallStarted_ && !isLaunched_ && !corpsePulled_;
    }
    /** @brief 武器の回収で体ごと吸い寄せ始めたことを知らせる（以後は床へ合わせ直さず、吸い寄せる位置をそのまま使う） */
    void BeginCorpsePull() {
        corpsePulled_ = true;
    }
    /**
     * @brief 倒れた体を真下の床まで重力で落とす（宙で倒れた敵や、乗っていた足場が消えた体が浮いたまま止まらないように）
     * @param floorY 落ち着く位置のY（床の上面に足元を合わせた高さ）、真下に床が無ければ空
     * @param allowFallOut 乗っていた床が無くなり下にも床が無い時、画面の下まで落としてよいか（武器を奪わないと進めないボスは落とさない）
     * @note 最初から床の無い所で倒れた体はその高さに留める
     */
    void DropCorpseTo(const std::optional<float>& floorY, bool allowFallOut);

    /**
     * @brief 位置だけ再計算する（AI/物理は一切進めない、StageEditor等が外部からpos_を書き換えた後の追従用）
     */
    void RefreshVisualTransforms() override;
    /** @brief AIを止めて外から動かす間のアニメを、動いているかで待機か走りに合わせる（開始演出や巡回の間に使う） */
    void PlayHeldAnimation(bool moving);
    /** @brief 台本で動かしている時に、攻撃の見た目を頭から出す（味方のボスの攻撃に使う） */
    void PlayScriptedAttackAnimation();

    /** @brief 体力が0になったか、撃破後も落下と吸収の演出のためUpdateは続く */
    bool IsDefeated() const {
        return defeated_;
    }
    /** @brief 生きている間は他の敵と重ならないように押し合うかを返す */
    bool BlocksOtherEnemies() const override {
        return !defeated_;
    }
    /** @brief 今の体力、0未満にはならない */
    int GetHp() const override {
        return hp_;
    }
    /** @brief 最大の体力、SetMaxHpで決め同時に今の体力もこの値に戻る */
    int GetMaxHp() const override {
        return maxHp_;
    }

    /**
     * @brief 本体モデルの表示/非表示を切り替える（切断演出中に非表示にする用）
     * @param visible 表示するならtrue
     */
    void SetVisible(bool visible) {
        visible_ = visible;
    }
    /** @brief 本体のモデルを描くか、切断の演出の間はSetVisible(false)で隠す */
    bool IsVisible() const {
        return visible_;
    }
    /**
     * @brief 台本で動かすか（trueの間は歩き・攻撃・吹き飛び・地形合わせを止め、位置と向きを外から決める）
     * @note 撃破された後は通常どおり倒れて武器を浮かべる
     */
    void SetScripted(bool scripted) {
        scripted_ = scripted;
    }
    /** @brief 台本で動かしているか（撃破後はfalse） */
    bool IsScripted() const {
        return scripted_ && !defeated_;
    }
    /** @brief 台本で動かす間の向き（+1=+X向き/-1=-X向き） */
    void SetScriptedFacing(float sign) {
        facingSign_ = sign >= 0.0f ? 1.0f : -1.0f;
    }
    /** @brief 被弾して白く光る残りの割合（1=当たった瞬間、0=光っていない） */
    float GetHitFlashRatio() const {
        return hitFlashTimer_ / kHitFlashDuration;
    }
    /** @brief 本体と手持ちの武器を描かないか（当たり判定・体力・落とした武器はそのまま、別の見た目を重ねる時に使う） */
    void SetBodyHidden(bool hidden) {
        bodyHidden_ = hidden;
    }
    /** @brief ボスの技の動き（体の傾き・骨の向き・手元の武器）を、ふだんの姿勢の上から掛ける（毎フレーム渡す） */
    void SetMotionFrame(const BossMotionFrame& frame) {
        motionFrame_ = frame;
        motionActive_ = true;
    }
    /** @brief ボスの技の動きを外す（次のフレームからふだんの姿勢に戻る） */
    void ClearMotion() {
        motionActive_ = false;
    }

    /** @brief 表示中の体の姿と色で切断演出を始める */
    void StartSlice(engine::graphics::MeshSliceEffect& effect, uint32_t seed, bool explosive = false) const;

    /** @brief 人型の本体のモデル、エディタで選んだ物の大きさを測る時に頂点を読む */
    Model* GetModel() const {
        return model_;
    }

    /** @brief このフレームに着地したか */
    bool JustLanded() const {
        return justLanded_;
    }
    /** @brief ワールド座標、撃破後も落下と吸収の演出の間は動き続ける */
    Vector3 GetPosition() const override {
        return pos_;
    }
    /** @brief 位置を値として受け取りワールド座標を更新する */
    void SetPosition(const Vector3& position) override {
        pos_ = position;
        // 置き直しは動きではないので、出現などで遠くへ移した時に途中の壁をまたいだと見なさないよう、動く前の位置もそろえる
        previousX_ = position.x;
    }
    /** @brief 持ち場（出てきた位置）へ戻して吹き飛びの勢いを止める（ステージの外へ出てしまった時に使う） */
    bool ReturnHome() override;

private:
    /** @brief 吹き飛び始めを記録する（もう吹き飛んでいる間は、最初に立っていた高さを残す） */
    void BeginBlownAway();
    /** @brief 時間が遅い間に、このフレームを進めないならtrue（進めないフレームは止まった時と同じ見た目の更新だけにする） */
    bool SkipFrameForTimeSlow();
    /**
     * @brief 速く落ちてきて床に着いた時に、跳ね返らせる（吹き飛びの途中だけ）
     * @param fallSpeed 着く直前の落ちる速さ（1フレームの距離）
     * @return 跳ね返ったらtrue（まだ着地していない扱いにする）
     */
    bool TryFloorBounce(float fallSpeed);
    /**
     * @brief 速く壁にぶつかった時に、跳ね返らせる（吹き飛びの途中の、生きている敵だけ）
     * @param hitSpeed ぶつかった時の横の速さ（1フレームの距離、右が正）
     */
    void TryWallBounce(float hitSpeed);
    /** @brief 跳ね返ったことをシーンへ知らせる印を付ける */
    void MarkBounce(bool onWall);

    // 攻撃間隔・索敵距離・重力などのゲームプレイ調整値はResources/Config/enemy_params.json（EnemyTuning::Basic()）で持つ
    // ここに残す定数は見た目（装備の位置・傾き・被弾リアクションの倍率）だけ

    // 装備ビジュアル（武器の見た目スケール・本体からのオフセット・傾き）
    // 敵の武器の大きさは、プレイヤーが手に持つ時の大きさ（CharacterVisuals.hのgripScale）にこれを掛ける
    // （武器どうしの大小をプレイヤーとそろえ、刀の高さが前の敵の剣と同じくらいになる値）
    static constexpr float kEnemyWeaponScaleRatio = 0.175f;
    static constexpr float kWeaponOffsetX = 0.35f; // 本体から向いている方向へのオフセット
    static constexpr float kWeaponOffsetY = 0.75f;
    static constexpr float kWeaponOffsetZ = 0.15f;
    static constexpr float kWeaponRestTilt = 0.4f; // Idle中の武器の傾き

    // 被弾リアクション（白フラッシュと一瞬のスケール膨張）
    static constexpr float kHitFlashDuration = 0.12f;
    static constexpr float kHitScalePunch = 0.22f; // フラッシュ開始時に本体スケールへ足す割合
    static constexpr Vector4 kHitFlashColor = { 1.0f, 1.0f, 1.0f, 1.0f }; // 被弾フラッシュが最も強い瞬間の色
    static constexpr float kBodyScale = 0.2f; // 本体モデルの基準スケール

    // モーション演出（攻撃ステート毎の体/武器の傾き）
    static constexpr float kTelegraphBodyLean = -0.10f;
    static constexpr float kTelegraphWeaponSwing = 1.15f;
    static constexpr float kActiveBodyLean = 0.14f;
    static constexpr float kActiveWeaponSwing = -1.0f;

    // 予備動作中の警告色（本体色をこの色へ寄せ、攻撃が来ることを傾きだけでなく色でも伝える）
    static constexpr Vector4 kTelegraphTint = { 1.0f, 0.3f, 0.2f, 1.0f };
    static constexpr float kTelegraphTintStrength = 0.55f; // 基準色から警告色へ寄せる割合（0〜1）

    // 撃破後の色（生存中の武器色と紛れないよう固定の灰色にする、KnightEnemyの撃破色と同じ配色）
    static constexpr Vector4 kDefeatedColor = { 0.4f, 0.4f, 0.4f, 1.0f };
    static constexpr Vector4 kFlyingColor = { 0.55f, 0.8f, 1.0f, 1.0f };
    static constexpr Vector4 kHealerColor = { 0.45f, 1.0f, 0.55f, 1.0f };
    static constexpr Vector4 kDefaultArchetypeColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    static constexpr float kDefeatedBodyLean = 1.35f; // 撃破後に倒れ込む本体の傾き
    static constexpr float kDefeatedWeaponTilt = 1.15f; // 撃破後に落とした武器の傾き
    static constexpr float kKnockbackStopSpeed = 0.001f; // これ未満の水平ノックバックは止まっているとみなす
    static constexpr float kHalfRatio = 0.5f; // 2点の真ん中を求める割合
    static constexpr float kHoverBlockClearance = 0.001f; // 飛ぶ種類を足場の上下へ押し出した時に空けるすき間
    static constexpr float kHoverReturnRate = 0.12f; // 飛ぶ種類が殴られてずれた高さから、ゆらゆらの高さへ1フレームで戻る割合
    static constexpr float kHoverSlideSpeedScale = 1.5f; // 足場の下から横へ抜け出す速さ（歩く速さに対する倍率）
    static constexpr float kHoverSlideJoinGap = 0.05f; // これ以下のすき間で並んだ足場は1つにつながったものとみなす
    static constexpr float kCeilingBounceFactor = -0.1f; // 天井に当たった時の跳ね返り（負で下向きに返す）

    // 攻撃ステートマシン（Idle→Telegraph→Active→Idleを固定時間で巡回する）
    // Telegraph→Activeの切り替わり瞬間が弾の発射トリガー実際の弾はGamePlayScene側が撃ち出して追跡する
    // 各時間はEnemyTuning::Basic()から読む

    // コンボ被弾リアクション
    static constexpr float kSwitchPullStrength = 0.18f; // 武器切替吸い寄せの引き込み強さ
    static constexpr float kSwitchPullClamp = 0.32f; // 引き込み速度の上限
    static constexpr float kSwitchPullAirComboBonus = 0.18f; // 吸い寄せ時に伸びる空中コンボ猶予
    static constexpr float kKnockDirXScale = 0.055f; // 通常ノックバックの反映倍率
    static constexpr float kHeadHitMargin = 0.01f; // 宙で頭が上の箱に当たった時に、箱の下面から空けるすき間
    static constexpr float kFinisherKnockDirXScale = 0.3f; // コンボの締めで吹き飛ばす時の反映倍率

    // 被弾硬直（のけぞり姿勢と、硬直明けに即反撃しないための猶予）
    static constexpr float kHitstunBodyLean = -0.38f; // のけぞりの最大傾き（負で後ろへ反る）
    static constexpr float kHitstunWeaponSwing = 0.9f; // のけぞり中に武器が振り上がる角度
    static constexpr float kHitstunLeanFullSeconds = 0.25f; // この秒数以上の残り硬直では最大まで反らせる
    static constexpr float kPostHitstunAttackDelay = 0.35f; // 攻撃を潰された後、次の予備動作に入るまでの最短時間

    // ヒットストップ中の震え（止まっている間に効いていることを伝える）
    static constexpr float kHitStopShakeAmplitude = 0.06f;

    // 大技の締めで打ち飛ばされる時の飛び方
    static constexpr float kHomeRunSpeedX = 0.75f; // 水平初速（1フレームあたり、knockbackDecayで減衰する）
    static constexpr float kHomeRunLaunchY = 0.55f; // 打ち上げ初速
    static constexpr float kHomeRunSpinSeconds = 1.2f; // 回転しながら飛ぶ時間
    static constexpr float kHomeRunSpinSpeed = 0.6f; // 1フレームあたりの回転量（ラジアン）

    // 落とした武器の転がり方
    static constexpr float kDroppedWeaponPopY = 0.12f; // 手を離れた瞬間に少し跳ね上がる初速
    static constexpr float kDroppedWeaponGravity = 0.012f; // 1フレームあたりの落下加速
    static constexpr float kDroppedWeaponRestHeight = 0.1f; // 地面から少し浮かせて置く高さ
    static constexpr float kDroppedWeaponLieTilt = 1.5708f; // 地面に寝かせる傾き（90度）
    static constexpr float kDroppedWeaponSpinPerFrame = 0.35f; // 落ちている間に回る量（ラジアン）

    // 撃破後に武器が手を離れて浮かび、拾えることを見せる姿（トレーニングの置き武器と同じ見せ方）
    static constexpr float kOfferRiseSeconds = 0.6f; // 手元（落ちた場所）から浮かぶ位置まで上がる長さ
    static constexpr float kOfferHeight = 0.8f; // 回収位置からどれだけ上に浮かべるか
    static constexpr float kOfferSideClearance = 0.35f; // 浮かべる武器や落とした武器を壁や足場の横からこれだけ離す（回る武器の幅の半分ほど）
    static constexpr float kOfferStepMaxHeight = 1.2f; // 回収位置からこの高さまでの箱は乗り越えられる段差として上に浮かべ、これより高い箱は壁として横へよける
    static constexpr float kOfferRestTolerance = 0.05f; // 箱の下面とすぐ下の箱の上面がこれ以内なら、床の上に置いた段差とみなす
    static constexpr int kOfferPlacementPasses = 3; // 浮かべる横の位置を決め直す回数の上限（よけた先にまた箱がある時のため）
    static constexpr float kOfferCeilingClearance = 0.7f; // 浮かべた武器を真上の天井や足場の下面からこれだけ離す（大きくした武器の長さの半分ほど）
    static constexpr float kNoOfferCeiling = 1.0e6f; // 真上に天井が無い時の天井の高さ
    static constexpr float kNoOfferFloor = -1.0e6f; // 回収位置が段差の中に無い時の床の高さ
    static constexpr float kCorpseCenterHeight = 0.75f; // 立った時の体の真ん中の高さ（足元を軸に倒れた体の真ん中を求めるのに使う）
    static constexpr float kCorpseFallOutDistance = 60.0f; // 乗っていた床が無くなり、下にも床が無い体を落とす距離（画面の外まで）
    static constexpr float kSameFloorTolerance = 0.05f; // 落とした武器が体と同じ床に置かれているとみなす高さの差
    static constexpr float kOfferHoverSpeed = 2.5f; // 上下にゆれる速さ（ラジアン毎秒）
    static constexpr float kOfferHoverAmplitude = 0.15f; // 上下にゆれる幅
    static constexpr float kOfferTilt = 0.2f; // 浮かべた武器の前への傾き
    static constexpr float kOfferSpinSpeed = 1.6f; // 縦軸まわりに回る速さ（ラジアン毎秒）
    static constexpr float kOfferScaleBoost = 1.8f; // 手に持っていた時に対する大きさの倍率（遠目でも形が分かるように）
    static constexpr float kOfferPulseSpeed = 4.0f; // 色が明滅する速さ（ラジアン毎秒）
    static constexpr Vector4 kOfferDimColor = { 0.75f, 0.85f, 1.0f, 1.0f }; // 明滅の暗い側（明るい側は白）
    static constexpr float kLaunchThreshold = 0.08f; // これを超えるknockYで打ち上げが発生する

    /** @brief 攻撃ステートマシンを毎フレーム進める（Update()から呼ぶ）
     *  @param playerX プレイヤーのワールドX座標（持ち場基準の索敵判定に使う） */
    void UpdateAttack(float playerX);

    /** @brief 攻撃フェーズの境界で武器の既定動作を必要な箇所だけ置き換える */
    class AttackPattern {
    public:
        /** @brief 型は状態を持たず敵どうしで共有できる */
        virtual ~AttackPattern() = default;
        /** @brief 予備動作を開始できる距離を武器の設定から決める */
        virtual float StartRange(float range) const { return range; }
        /** @brief 攻撃の初段を予告するか準備移動に入る */
        virtual void Begin(EnemyEntity& enemy, float playerX, float seconds) const;
        /** @brief 準備移動中の歩幅を返す */
        virtual float HoldStep(const EnemyEntity&, float) const { return 0.0f; }
        /** @brief 準備中は通常の攻撃開始判定に戻さず予告の時機を決める */
        virtual void Prepare(EnemyEntity&, float) const { }
        /** @brief 予告の終了時に発生を取り消す場合だけ真を返す */
        virtual bool Cancel(EnemyEntity&) const { return false; }
        /** @brief 攻撃判定と同時に踏み込みを開始する */
        virtual void Lunge(EnemyEntity& enemy) const;
        /** @brief 次段の予告を開始した場合だけ通常の硬直を省く */
        virtual bool Chain(EnemyEntity&) const { return false; }
    };
    /** @brief 短い予告で次段をつなぐ */
    class ComboPattern;
    /** @brief 遠い間合いで長く構えてから踏み込む */
    class ChargePattern;
    /** @brief 周期に応じて予告を後退に切り替える */
    class FeintPattern;
    /** @brief 持ち場の範囲内で相手の背後へ移動する */
    class CrossUpPattern;
    /** @brief 間合いの揺れと接近の時機を決める */
    class StrafePattern;
    /** @brief 通常の追跡を抑制する準備移動の区間 */
    enum class Preparation { kNone, kCrossing, kHolding };
    /** @brief 配置座標に対応する型を選んで攻撃回数を初期化する */
    void SelectPattern();
    /** @brief 表示と攻撃状態を同じフレームで予備動作に切り替える */
    void BeginTelegraph(float seconds);
    /** @brief 型を持つ個体だけ進行中の攻撃と予告通知を破棄する */
    void InterruptPattern();

    // Attack Stateパターン
    // 攻撃の進行フェーズ（クールダウン/予備動作/攻撃判定）ごとに次フェーズへの遷移内容と構えの姿勢を切り替える
    /** @brief 攻撃フェーズ固有処理を抽象化する状態 */
    class IAttackState {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IAttackState() = default;
        /** @brief フェーズのタイマーが尽きた時に次のフェーズへ進める */
        virtual void Advance(EnemyEntity& enemy, const BasicEnemyTuning& tuning, float playerX) const = 0;
        /** @brief フェーズに応じた本体の傾きと武器の振り角を書き込む */
        virtual void ApplyPose(float& bodyLean, float& weaponSwing) const = 0;
        /** @brief 次の攻撃までのクールダウン中か（歩いて間合いを詰めてよいのはこの間だけ） */
        virtual bool IsIdle() const {
            return false;
        }
        /** @brief 予備動作中か（攻撃判定はまだ発生しない） */
        virtual bool IsTelegraph() const {
            return false;
        }
    };
    /** @brief 次の攻撃までのクールダウン状態 */
    class IdleAttackState;
    /** @brief 攻撃前の予備動作状態 */
    class TelegraphAttackState;
    /** @brief 攻撃判定が発生している状態 */
    class ActiveAttackState;
    /** @brief 攻撃フェーズの共有インスタンスを返す（フェーズはステートレスで全員が共有する） */
    template <class T>
    static const IAttackState& AttackStateOf();
    /** @brief クールダウン状態へ戻す（被弾・打ち飛ばし・回復役など、攻撃を中断する時に使う） */
    void ResetAttackState();

    /**
     * @brief 決まった秒数で横へ動き切る踏み込みや飛び退きを始める
     * @param distance 動く量（正で +X）、0なら何もしない
     * @param seconds 動き切るまでの秒数、0以下なら何もしない
     * @note 動いている間は歩かず、のけぞり・打ち上げ・撃破で打ち切る
     */
    void StartDash(float distance, float seconds);

    /**
     * @brief 次の攻撃を待つ間に下がって間合いを取るべきかを返す
     * @param dx プレイヤーの横位置から自分の横位置を引いた差
     * @param step このフレームに下がる量（持ち場から離れすぎないかを調べる）
     */
    bool ShouldKeepAway(float dx, float step) const;

    /** @brief 手に持っている間の武器の大きさ（体の模型ごとに手の大きさが違うので、体の倍率を掛ける） */
    Vector3 HeldWeaponScale() const {
        return weaponScale_ * body_.weaponScale;
    }

    std::map<WeaponType, EnemyEquipmentVisuals> preparedWeapons_;
    int maxHp_ = 20;
    int hp_ = 20;
    float hpScale_ = 1.0f; ///< HPの倍率（エディタで作った敵の種類から）
    float damageScale_ = 1.0f; ///< 攻撃力の倍率
    float speedScale_ = 1.0f; ///< 近づく速さの倍率
    bool defeated_ = false;
    bool visible_ = true;
    bool scripted_ = false; ///< 台本で動かしているか
    bool bodyHidden_ = false; ///< 本体と手持ちの武器を描かないか
    /** @brief 体の真ん中が低い段差の中に入っていたら段差の上へ乗せる */
    void LiftOutOfEmbeddedStep(const std::vector<engine::AABB>& solids, float footOffset);
    /** @brief ノックバック・踏み込み・構え・歩きのどれかで横へ動かす（歩いたらtrue） */
    bool UpdateHorizontalMove(float playerX);
    /** @brief 打ち上げ中の落下と、飛ぶ種類の上下の揺れを進める */
    void UpdateVerticalMove();
    /** @brief 攻撃・走り・立ちのどれを見せるかを決めてアニメを切り替える */
    void UpdateLocomotionAnimation(bool walkedThisFrame);
    /** @brief 体の傾きと武器の角度を今の状態から決めてモデルへ反映する */
    void UpdatePose();
    /** @brief 台本で動かす間の1フレーム（位置・向き・武器の位置を見た目へ反映するだけで、AIと物理は進めない） */
    void UpdateScripted();
    bool restoreAppearance_ = false; ///< 一時的な色と膨らみを通常の見た目に戻すか
    /** @brief 被弾と回復と予備動作による色と膨らみを更新する */
    void UpdateBodyAppearance();
    bool monsterHasWeapon_ = false; ///< モンスターの装備モデルも描くか
    EnemyLook look_; ///< この敵の武器色とボスの描画設定
    float rimPhase_ = 0.0f; ///< 縁の光の脈動の位相
    Vector4 weaponBaseColor_ = { 1.0f, 1.0f, 1.0f, 1.0f }; ///< 武器モデルの通常色
    /** @brief 体格と被弾の膨らみを表示中の体に反映する */
    void SetBodyScale(float punch);
    /** @brief 体の足元から見た手元の位置を返す */
    Vector3 HandPosition(const Vector3& foot) const;
    Vector4 baseColor_ = { 1.0f, 1.0f, 1.0f, 1.0f };
    float hitFlashTimer_ = 0.0f;
    float healFlashTimer_ = 0.0f; ///< 回復されて緑に光る残り秒数
    float damageCarry_ = 0.0f; ///< TakeDamageScaled()で1に満たなかったダメージの持ち越し

    Vector3 pos_ = { };
    float spawnX_ = 0.0f; ///< 配置時のワールドX（接近AIの持ち場判定の基準、Initialize()で記録する）
    float facingSign_ = -1.0f; ///< 現在向いている方向(+1=+X向き/-1=-X向き)、Update()毎にプレイヤー位置から再計算する
    float velY_ = 0.0f;
    float fallVelY_ = 0.0f; ///< 足場から落ちている間の縦の速さ
    float walkDirX_ = 0.0f; ///< このフレームに歩いた向き（歩いていなければ0）
    float targetY_ = 0.0f; ///< プレイヤーの高さ
    bool hasTargetHeight_ = false; ///< プレイヤーの高さを教えられているか
    bool climbing_ = false; ///< 壁を登っている途中か（登っている間は攻撃しない）
    bool isLaunched_ = false;
    bool corpseFallStarted_ = false; ///< 倒れた体を床へ落とし始めたか（倒れた直後の床探しを一度で済ませる）
    std::optional<float> corpseFloorY_; ///< 倒れた体が乗っている床に合わせた高さ（床が無ければ空、床が上がった分だけ体を持ち上げ、無くなった時だけ画面の下まで落とす）
    bool corpsePulled_ = false; ///< 武器の回収で体ごと吸い寄せ始めたか（以後は床へ合わせ直さない）
    bool justLanded_ = false;
    float launchOriginY_ = 0.0f; ///< 打ち上げ直前のpos_.y（着地時にここへ戻す、Launch()の最初の呼び出しでだけ更新する）
    bool blownAway_ = false; ///< 打ち上げか締めの大きな吹き飛びを受けて、まだ落ち着いていないか
    bool chaseUnleashed_ = false; ///< 持ち場からの距離に関係なくプレイヤーを追うか
    float blownFromY_ = 0.0f; ///< 吹き飛ぶ前に立っていた高さ（落ち着いた先がこれより高すぎれば届かない所とみなす）
    float blownSettleTimer_ = 0.0f; ///< 吹き飛びが止まってからの秒数（地形に合わせ終わるのを待つ）
    float previousX_ = 0.0f; ///< このフレームに動く前の横位置（吹き飛んで壁を突き抜けたかを調べる）
    WeaponType weaponType_ = WeaponType::kSword;
    const EnemyFightStyle* fightStyle_ = &EnemyFightStyle::Neutral(); ///< 持っている武器で決まる動き方（ステージのボスは何も変えない既定）
    const AttackPattern* pattern_ = nullptr; ///< 出現時に選んだ共有の型
    Preparation preparation_ = Preparation::kNone; ///< 攻撃前の移動区間
    unsigned int attackCount_ = 0; ///< この個体で開始した初段の累計
    int remainingHits_ = 0; ///< 硬直に入るまでの追加攻撃数
    bool feintPending_ = false; ///< 今の予告を後退に切り替えるか
    float holdElapsed_ = 0.0f; ///< 間合いを調整してからの経過秒数
    float dashSpeed_ = 0.0f; ///< 踏み込みや飛び退きの毎秒の横の速さ（正で +X）
    float dashTimer_ = 0.0f; ///< 踏み込みや飛び退きの残りの秒数
    float spawnY_ = 0.0f;
    float archetypeTimer_ = 0.0f;
    /**
     * @brief 敵の動き方ごとの違い（色・攻撃するか・浮遊するか・回復役か）を抽象化する
     * @note 動き方はステートレスで、同じ動き方の敵は同じインスタンスを共有する
     */
    class IArchetype {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IArchetype() = default;
        /** @brief 動き方を見分けるための本体色 */
        virtual Vector4 Color() const = 0;
        /** @brief 武器色で塗り替えず自前の色を使うか */
        virtual bool HasOwnColor() const {
            return true;
        }
        /** @brief 自分から攻撃を仕掛けるか */
        virtual bool Attacks() const {
            return true;
        }
        /** @brief 持ち場の高さで浮遊するか */
        virtual bool Hovers() const {
            return false;
        }
        /** @brief 周りの味方を回復するか */
        virtual bool HealsAllies() const {
            return false;
        }
    };
    class BasicArchetype;
    class FlyingArchetype;
    class HealerArchetype;
    /** @brief 名前に対応する動き方を返す（未知の名前はbasic） */
    static const IArchetype& FindArchetype(const std::string& name);
    const IArchetype* archetype_ = nullptr; ///< コンストラクタでbasicを入れる
    float knockVelX_ = 0.0f;
    float slowTimer_ = 0.0f;
    float timeSlowTimer_ = 0.0f; ///< この敵の時間が遅い残り秒数
    float timeSlowScale_ = 1.0f; ///< 時間が遅い間に進める割合
    float timeSlowAccumulator_ = 0.0f; ///< 進める割合の積み上げ（1を超えたらそのフレームを進める）
    int wallBouncesLeft_ = 0; ///< 今の吹き飛びであと何回壁に跳ね返れるか
    int floorBouncesLeft_ = 0; ///< 今の吹き飛びであと何回床で跳ねられるか
    bool bouncePending_ = false; ///< 跳ね返ったのをシーンがまだ読んでいないか
    bool bounceOnWall_ = false; ///< 最後に跳ね返ったのが壁か
    Vector3 bouncePosition_ {}; ///< 最後に跳ね返った位置
    EnemyElementStatus elementStatus_; ///< 属性で残った状態
    float statusSpeedScale_ = 1.0f; ///< 属性の状態で歩く速さに掛ける倍率
    float airComboTimer_ = 0.0f;
    float hitstunTimer_ = 0.0f; ///< 被弾硬直の残り秒数
    float homeRunSpinTimer_ = 0.0f; ///< 打ち飛ばされて回転している残り秒数
    float homeRunSpinAngle_ = 0.0f;
    bool weaponDropped_ = false;
    Vector3 droppedWeaponPos_ { };
    float droppedWeaponVelY_ = 0.0f;
    float droppedWeaponGroundY_ = 0.0f;
    float droppedWeaponSpin_ = 0.0f;
    bool droppedWeaponLanded_ = false;
    float offerTimer_ = 0.0f; ///< 撃破されて武器を浮かべ始めてからの秒数
    float offerCeilingY_ = kNoOfferCeiling; ///< 浮かべた武器を上げてよい一番上の高さ（真上の天井や足場に刺さらないように）
    float offerX_ = 0.0f; ///< 浮かべる武器の横の位置（倒れた体の真ん中が壁の中に入った時は、壁の外へよけた位置）
    bool hasOfferX_ = false; ///< offerX_を地形から決めたか（決める前は回収位置の横の位置を使う）
    float offerFloorY_ = kNoOfferFloor; ///< 浮かべた武器を下げてよい一番下の高さ（倒れた体が低い段差に掛かった時に、段差の中に浮かべないように）
    bool weaponPulled_ = false; ///< 回収で落ちた武器を吸い寄せ始めたか（以後は浮かべない）
    bool kneelOnDefeat_ = false; ///< 倒れた時に膝をつくか
    bool kneelPoseApplied_ = false; ///< 膝をつく姿勢のポーズレイヤーを掛けたか
    bool weaponHidden_ = false; ///< 武器を描かないか
    ReachPoseLayer kneelLayer_; ///< 膝をつく姿勢へボーンを曲げるレイヤー
    BossMotionFrame motionFrame_; ///< 最後に受け取ったボスの技の動き
    bool motionActive_ = false; ///< 動きを受け取っているか
    bool motionApplied_ = false; ///< 前のフレームに動きを体へ掛けたか
    bool motionAnimOverride_ = false; ///< 動きの側で下のアニメを差し替えたか（外した後にふだんのアニメを掛け直す）
    std::string motionAnimName_; ///< 動きの側で流しているアニメの名前
    ReachPoseLayer motionLayer_; ///< 技の動きで骨を曲げるレイヤー
    /** @brief 今のフレームに技の動きを掛けられるか（ふだんの近接の振りの最中は、その振りを見せるため掛けない） */
    bool CanApplyMotion() const;
    /** @brief 動きの側が下のアニメを決めているか（ふだんのアニメの切り替えを止める） */
    bool MotionOwnsAnimation() const;
    /** @brief 回復されて光っている間、渡した色を緑へ寄せて返す（advanceなら光の残り時間も進める） */
    Vector4 ApplyHealGlow(const Vector4& color, bool advance);
    /** @brief 技の動きの体の部分（向き・傾き・持ち上げ・骨・アニメ）を掛ける（行列の更新の前に呼ぶ、掛けたらtrue） */
    bool ApplyMotionBody();
    /** @brief 技の動きで武器を手元へ付ける（体の行列を更新した後に呼ぶ） */
    void PlaceMotionWeapon();
    /** @brief 技の無い時に、手に持った武器の位置をアニメの手の骨へ合わせる */
    void AttachWeaponToHandBone();
    /** @brief 技の動きを掛けるのをやめた最初のフレームに、骨の曲げとアニメの速さを戻す */
    void EndMotion();
    /** @brief 騎士の模型のアニメを名前で探す（初回だけ読み込む、知らない名前はnullptr） */
    static const engine::graphics::Animation* FindKnightAnimation(const std::string& name);
    /** @brief 技の動きで使う騎士のアニメを全部読み込んでおく（戦闘の途中で初めて読むと、素材の記録に載らずpakだけの配布版で読めない） */
    static void PreloadKnightAnimations();
    /** @brief ボスの技の動きが指定したアニメを、今の体で探す（騎士の体なら騎士のアニメ、ほかは読み替えたアニメ） */
    const engine::graphics::Animation* FindMotionAnimation(const std::string& name) const;

    // モンスターの見た目（設定されていれば騎士の代わりにこれを描画する）
    std::unique_ptr<Object3d> monsterObject_; ///< 静止モデルで描くモンスターの見た目（骨付きの体で描くモンスターには作らない）
    bool monster_ = false; ///< モンスターか（武器を持たない・技の動きを掛けないなどの扱いは、描き方に関係なくこれで決める）
    float monsterScale_ = 1.0f;
    float monsterBodyHalfWidth_ = 0.0f; ///< 壁と当たる体の横幅の半分（0なら共通の値）
    float monsterBodyHeight_ = 0.0f; ///< 壁と当たる体の高さ（0なら共通の値）
    float monsterYawOffset_ = 0.0f; ///< モデルの正面を+Zへ揃える向き補正（ラジアン）
    float monsterDepthOffset_ = 0.0f; ///< 見た目だけを奥へずらす量（大きい体にプレイヤーが隠れないように）
    std::string monsterKind_; ///< モンスターの種類の名前（個性の動きを引く時に使う）
    float monsterBobTimer_ = 0.0f;
    Vector4 bodyColor_ = { 1.0f, 1.0f, 1.0f, 1.0f }; ///< 本体に今かけている色（モンスターの見た目へ写す）
    static constexpr float kMonsterBobSpeed = 6.0f; // その場で弾む速さ（生きている感じを出す、ラジアン毎秒）
    static constexpr float kMonsterBobAmplitude = 0.05f;

    /** @brief 本体の色を設定する（騎士とモンスターの見た目の両方に効かせる） */
    void SetBodyColor(const Vector4& color) {
        bodyColor_ = color;
        object_->SetColor(color);
        if (monsterObject_) {
            monsterObject_->SetColor(color);
        }
    }
    /**
     * @brief 騎士の本体に計算した位置・向き・大きさ・色を、モンスターの見た目へ写す
     * @param advanceBob 弾む動きを進めるか（ヒットストップ中や外部からの位置合わせでは止める）
     */
    void SyncMonsterVisual(bool advanceBob);

    /** @brief 落とした武器を地面まで落とし寝かせた姿勢で置く */
    void UpdateDroppedWeapon();
    /** @brief 武器の位置を本体の手元（落としていれば落とした場所）へ合わせる */
    void PlaceWeapon(const Vector3& bodyPos);
    /** @brief 見た目を置く位置（位置は床の上面から少し上に置いているので、その分だけ下げて足元を床にそろえる） */
    Vector3 VisualPosition() const;
    /**
     * @brief 撃破後、まだ吸い寄せていない武器を回収位置の上へ浮かべて回して光らせる（PlaceWeaponと色・向きを決めた後に呼ぶ）
     * @param advance 時間を進めるか（ヒットストップ中はfalseで姿だけ保つ）
     */
    void UpdateOfferedWeapon(bool advance);
    /** @brief 膝をつく姿勢（ボーンの曲げ・ゆっくりの待機アニメ）を掛け始める（膝をついた最初の1回） */
    void ApplyKneelPose();
    /** @brief 膝をついている間、武器を体の前の地面に突き立てて明滅させる */
    void PlaceKneelWeapon();
    int hitStopShakeFrame_ = 0; ///< ヒットストップ中の震えの左右を交互にするカウンタ

    /** @brief ヒットストップ中の1フレーム（物理・AIを止め、被弾直後なら本体を左右に震わせて描画行列だけ更新する） */
    void UpdateDuringHitStop();

    const IAttackState* attackState_ = nullptr; ///< Initialize()/ResetAttackState()でクールダウン状態を入れる
    float attackTimer_ = 0.0f;
    bool justFiredAttack_ = false;
    bool justStartedTelegraph_ = false;
};

} // namespace engine::game
