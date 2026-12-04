/**
 * @file MeleeCombo.h
 * @brief 武器タイプ別の近接コンボ定義と、段送り・先行入力・スイング進行を管理するコントローラ
 */
#pragma once
#include "ComboTable.h"
#include "FeelTier.h"
#include "GameConstants.h"
#include "Vector3.h"
#include <algorithm>
namespace engine::game {

enum class WeaponType; // Weapon.h で定義

/**
 * @brief 近接攻撃1段ぶんの定義
 * @note damage は WeaponData.damage に damageMult を掛けて使う（武器の個性は基礎値、段の個性は倍率）
 */
struct MeleeAttackDef {
    const char* id; ///< スタイル評価用の技ID（同じ技の連発を検出するキー）
    float damageMult; ///< 基礎ダメージ倍率
    float duration; ///< モーション全体の長さ（秒）
    float hitTime; ///< 攻撃判定が発生するタイミング（秒）
    float cancelTime; ///< 次段への先行入力を発動できる時刻（秒、hitTime 以上にする）
    float lungeDist; ///< hitTime までに向いている方向へ前進する距離
    float rangeMult; ///< WeaponData.range に掛けるリーチ倍率
    float knockX; ///< 水平ノックバック初速
    float knockY; ///< 垂直ノックバック初速（launcher 技はここが大きい）
    bool launcher; ///< 打ち上げ技か（ヒット時に敵を浮かせ、追撃ジャンプ猶予が付く）
    FeelTier hitFeel; ///< 当たった時の手応えの段（止めのフレーム数は feel_tiers.json）
    float animSpeed; ///< プレイヤー攻撃アニメの再生速度倍率
    bool slashAnim; ///< true=斬撃アニメ / false=パンチアニメ
    Vector3 swingFrom; ///< 振りの向きの目安の振りかぶり側（ラジアン、刃の向きは combo_motion.json の手の骨で付けるので、刃先の記録が無い時の斬撃線の向きの推定にだけ使う）
    Vector3 swingTo; ///< 振りの向きの目安の振り抜き側（ラジアン）
    Vector3 bodyLeanFrom; ///< 体（rig_->object）の傾きオフセットの振りかぶり側（ラジアン、X=前後/Z=左右）
    Vector3 bodyLeanTo; ///< 体の傾きオフセットの振り抜き側（ラジアン）
    float bodyTurns = 0.0f; ///< 振り抜きまでに体をその場で何回転させるか（負で逆回り、回転斬り用）
    bool finisher = false; ///< コンボ表の位置に関係なく締めとして扱うか（固有技の連撃の最終段など）
    int flurryHits = 0; ///< 当たりの前に出す連続突きの回数（0で無し、追加ヒットとして軽く当て、最後の当たりで決める）
    float flurryStart = 0.0f; ///< 連続突きを始める時刻（秒、ここから hitTime × kFlurryEndRatio までを等間隔に刻む）
    float flurryDamageMult = 0.0f; ///< 連続突き1回の倍率（damageMult の代わりに使う）
    float drillTurns = 0.0f; ///< 最後の当たりへ飛び込む間に、槍を軸に体ごときりもみする回転数（整数にすると当たりで正面へ戻る）
    // 空中で体を動かす段（combos.json の attacks で値を入れる、速さは毎秒）
    bool airControlled = false; ///< 段の間、空中での体の移動をこの段の値で決めるか
    float airRelease = 0.0f; ///< 溜めから打ち込みへ移る時刻（段の開始からの秒数）
    float airWindupX = 0.0f; ///< 溜めの間に向いている方へ進む速さ
    float airWindupY = 0.0f; ///< 溜めの間の上下の速さ（上が正）
    float airStrikeX = 0.0f; ///< 打ち込みの間に向いている方へ進む速さ
    float airStrikeY = 0.0f; ///< 打ち込みの間の上下の速さ（下へ急降下するならマイナス）
    float airPitchTurns = 0.0f; ///< 当たりまでに体を縦に回す回転数
    float airSweepRadius = 0.0f; ///< 前後どちらにも届く横の半径（0 で使わない、届いた敵は手元へ引き寄せる）
    float landingRadius = 0.0f; ///< 着地まで当たりを待ち、着地で出す衝撃波の半径（0 で使わない）
    float landingHalfHeight = 0.0f; ///< 着地の衝撃波が上下に届く半分の高さ
};

/** @brief 連続突きを刻み終えて、最後の当たりへ向けて引き絞り飛び込み始める時刻（当たりの時刻に対する割合） */
constexpr float kFlurryEndRatio = 0.8f;

/** @brief 連続突きの1回で敵を押す強さの、ふつうの当たりに対する倍率（押し出しすぎると最後の当たりが届かない） */
constexpr float kFlurryKnockScale = 0.06f;

/** @brief このフレームの当たりのダメージ倍率（連続突きなら1回ぶんの倍率、段が無ければ1） */
inline float MeleeHitDamageMult(const MeleeAttackDef* attack, bool flurryHit) {
    if (attack == nullptr) {
        return 1.0f;
    }
    return flurryHit ? attack->flurryDamageMult : attack->damageMult;
}

/** @brief 追加ヒットで敵を押す強さの倍率（連続突きはさらに弱く、それ以外の多段は awakenScale） */
inline float MeleeExtraHitKnockScale(bool flurryHit, float awakenScale) {
    return flurryHit ? kFlurryKnockScale : awakenScale;
}

/** @brief 1武器タイプぶんのコンボ一式（地上コンボ・空中コンボ・打ち上げ技） */
struct MeleeComboSet {
    ComboArray<MeleeAttackDef> ground; ///< 地上コンボ配列
    ComboArray<MeleeAttackDef> air; ///< 空中コンボ配列
    const MeleeAttackDef* launcher; ///< 打ち上げ技（S+攻撃、地上のみ）
};

/** @brief 段で敵を押し出す向き（knockX が負の段は手前へ引き寄せるので -1、それ以外は +1、段が無ければ +1） */
inline float MeleeKnockDirSign(const MeleeAttackDef* attack) {
    return attack != nullptr && attack->knockX < 0.0f ? -1.0f : 1.0f;
}

/** @brief 武器タイプに対応するコンボ一式を返す（未定義タイプは Sword のセット） */
const MeleeComboSet& GetMeleeComboSet(WeaponType type);

/**
 * @brief 武器タイプに対応するコンボ一式を返す（ボスの武器を振っていて、その種類に専用のコンボがあればそちら）
 * @param type       武器タイプ
 * @param bossWeapon ボスの枠の武器を振っているか（MeleeBossCombo.cpp の表を使う）
 */
const MeleeComboSet& GetMeleeComboSet(WeaponType type, bool bossWeapon);

/** @brief ボスの武器を自分で振る時のコンボを返す（その種類に専用のコンボが無ければ nullptr） */
const MeleeComboSet* GetBossMeleeComboSet(WeaponType type);

/**
 * @brief 段がその武器のコンボの締め（地上/空中の最終段、または打ち上げ技）かを返す
 * @param type   武器タイプ
 * @param attack 判定する段（nullptrならfalse）
 */
bool IsMeleeFinisher(WeaponType type, const MeleeAttackDef* attack);

/**
 * @brief 合体しているかも見て、段がコンボの締めかを返す
 * @param type   武器タイプ
 * @param attack 判定する段（nullptrならfalse）
 * @param fused  今の武器が合体しているか（合体中は最後に素材の武器の締めが1段増えるので、土台の最後の段は締めにしない）
 * @param bossWeapon ボスの枠の武器を振っているか（ボスの武器の専用のコンボの最後の段で見る）
 */
bool IsMeleeFinisher(WeaponType type, const MeleeAttackDef* attack, bool fused, bool bossWeapon);

/**
 * @brief 武器の固有技の連撃表を返す（入力なしで先頭から最後まで自動で進み、最終段で敵を打ち飛ばす）
 * @note 刀=剣舞 / 槍=百裂突き / 短剣=乱れ斬り / ハンマー=大車輪、連撃を持たない武器は要素数0
 */
const ComboArray<MeleeAttackDef>& GetSkillSequence(WeaponType type);

/**
 * @brief 近接コンボの進行を管理するコントローラ
 * @note 攻撃ボタンの受理（段送り/先行入力バッファ）、ヒットタイミング発火、
 *       前進量、武器スイングの回転オフセット算出までを担当する
 *       当たり判定そのものはシーン側が JustHit() と GetActive() を見て行う
 */
class MeleeComboController {
public:
    /**
     * @brief 攻撃入力を受け付ける
     * @param type          現在の武器タイプ（途中で変わったら新しいコンボを最初から）
     * @param launcherInput 下入力（S/↓）を押しながらか（地上なら打ち上げ技になる）
     * @param airborne      空中か（空中コンボ表に切り替わる）
     * @return 攻撃開始・段送り・先行入力バッファのいずれかで受理されたら true
     */
    bool TryAttack(WeaponType type, bool launcherInput, bool airborne);

    /**
     * @brief 合体している素材の武器を決める（合体中はコンボの最後に、素材の武器の締めが1段増える）
     * @param partnerType 素材の武器の種類（WeaponType の番号、合体していなければ負の値）
     * @param partnerIsBoss 素材がボスの武器か（ボスの武器の専用のコンボの締めを使う）
     */
    void SetFusionPartner(int partnerType, bool partnerIsBoss) {
        fusionPartnerType_ = partnerType;
        fusionPartnerBoss_ = partnerIsBoss;
    }
    /**
     * @brief ボスの枠の武器を振っているかを決める（振っていればボスの武器の専用のコンボを使う）
     * @note ふつうの武器とボスの武器を持ち替えたら、同じ種類でもコンボは最初から
     */
    void SetBossWeapon(bool bossWeapon) {
        if (bossWeapon != bossWeapon_) {
            Reset();
        }
        bossWeapon_ = bossWeapon;
    }

    /** @brief 1フレーム進める（ヒット発火・先行入力の消化・モーション終了処理） */
    void Update(float dt, bool grounded = true);

    /** @brief コンボを強制的に打ち切る（被弾・乱舞開始時など） */
    void Reset();

    /**
     * @brief 連撃表を先頭から自動で最後まで出し切る（固有技用、途中の攻撃入力は受け付けない）
     * @param sequence 連撃表（関数の外で生存し続ける配列を渡すこと）
     */
    void StartSequence(const ComboArray<MeleeAttackDef>& sequence);
    /** @brief 連撃表を自動で進めている最中か */
    bool IsSequenceActive() const {
        return sequence_.data != nullptr && active_ != nullptr;
    }

    /** @brief 段の定義に従った体のその場回転（ラジアン、体の向きに足す） */
    float GetBodyTurnOffset() const;

    /** @brief 攻撃中かを返す */
    bool IsAttacking() const {
        return active_ != nullptr;
    }
    /** @brief このフレームに攻撃の判定が出たかを返す */
    bool JustHit() const {
        return justHit_;
    }
    /** @brief きりもみの角度（ラジアン、連続突きを刻み終えてから当たりまでに drillTurns 回って当たりで止まる） */
    float GetDrillRollAngle() const {
        if (active_ == nullptr || active_->drillTurns == 0.0f) {
            return 0.0f;
        }
        const float from = active_->hitTime * kFlurryEndRatio;
        const float t = std::clamp((timer_ - from) / (active_->hitTime - from), 0.0f, 1.0f);
        if (t <= 0.0f || t >= 1.0f) {
            return 0.0f;
        }
        // 飛び出しは少しためて、当たりの直前ほど速く回る
        return active_->drillTurns * gameConstants::kTwoPi * t * t;
    }
    /** @brief このフレームの攻撃判定が、当たりの前の連続突きの1回か（追加ヒットとしても数える） */
    bool JustFlurryHit() const {
        return justFlurryHit_;
    }
    /** @brief このフレームの攻撃判定が追加ヒット（本ヒットの後の多段ぶん）か */
    bool JustExtraHit() const {
        return justExtraHit_;
    }

    /**
     * @brief 1段ごとに本ヒットの後で出す追加ヒットを設定する（覚醒中の多段ヒット用）
     * @param count    追加ヒットの回数（0で多段なし）
     * @param interval 追加ヒット同士の間隔（秒）
     * @note 段の長さを超える分は出ない、打ち上げ技と固有技の連撃には付かない
     */
    void SetExtraHits(int count, float interval) {
        extraHits_ = count;
        extraHitInterval_ = interval;
    }
    /** @brief このフレームに段を始めたかを返す（アニメーションの再生に使う） */
    bool JustStartedStep() const {
        return justStarted_;
    }
    /** @brief 今の段の技の定義を返す（攻撃していなければ nullptr） */
    const MeleeAttackDef* GetActive() const {
        return active_;
    }
    /** @brief 進行中の段の経過割合（0〜1、段の長さに対する経過時間、攻撃していなければ0） */
    float GetProgress() const;
    /** @brief 着地までの空中移動を持つ段を返す */
    const MeleeAttackDef* AirMotion() const {
        return active_ && active_->airControlled && !airMotionEnded_ ? active_ : nullptr;
    }
    /** @brief 着地で発生する本ヒットを待っているか */
    bool WaitingForLanding() const { return active_ && active_->landingRadius > float{} && !hitDone_; }
    /** @brief 空中移動の溜めを終えたか */
    bool AirReleased() const { return active_ && timer_ >= active_->airRelease; }

    /**
     * @brief 段を指定した時刻の姿勢で止めて見せる（モーション編集のプレビュー用）
     * @param def              見せる段（nullptrでプレビューを終えて攻撃していない状態へ戻す）
     * @param normalizedTime   段の経過割合（0〜1）
     * @note ヒット発火・前進・先行入力などの進行処理は一切行わない（Update()を呼ばない前提）
     */
    void SetPreviewPose(const MeleeAttackDef* def, float normalizedTime);
    /** @brief 今の段の番号を返す（表示用、1始まり、打ち上げ技は0） */
    int GetStep() const {
        return stepDisplay_;
    }
    /** @brief このフレームに前へ踏み込む距離、段の踏み込みの区間の外では 0 */
    float GetLungeDelta() const {
        return lungeDelta_;
    }

    /** @brief 現在の体の傾きオフセットを返す（同じ振りかぶり→振り抜き→構え直しのタイミングで補間） */
    Vector3 GetBodyLeanOffset() const;

private:
    /** @brief GetBodyLeanOffset用: 振りかぶり→振り抜き→構え直しの3相でfrom/toを補間する */
    Vector3 BlendPhase(const Vector3& from, const Vector3& to) const;

    /**
     * @brief 指定した段を新しい攻撃としてセットアップし、進行タイマー・段番号・各種状態フラグをリセットする
     * @param def       これから出す段の定義（ダメージ・リーチ・打ち上げ等）
     * @param tableIdx  対応するコンボテーブル内のインデックス（表示段数や次段の算出に使う）
     * @param airMode   空中コンボとして進行するか（trueの間はlungeによる前進を行わない）
     * @param isLauncher 打ち上げ技として発生させるか（trueなら表示段数を0扱いにする）
     */
    void StartStep(const MeleeAttackDef* def, int tableIdx, bool airMode, bool isLauncher);
    /** @brief Update()の本体、段の時間を進め、ヒット発火・先行入力の消化・連撃表の自動進行・終了処理を行う */
    void AdvanceStep(float dt, bool grounded);
    /** @brief 現在の状態から次に出すべき段を返す（テーブル末尾は先頭へループ） */
    const MeleeAttackDef* NextStep(bool launcherInput, bool airborne, int& outIdx, bool& outLauncher) const;
    /** @brief 次に出すべき段をすぐ始める（出せる段が無ければ false） */
    bool StartNextStep(bool launcherInput, bool airborne);
    /**
     * @brief 合体中にコンボの最後へ足す、素材の武器の締めの段を返す（合体していないか、素材に締めが無ければ nullptr）
     * @param airborne 空中のコンボか（空中なら素材の空中の締め）
     */
    const MeleeAttackDef* FusionFinisherStep(bool airborne) const;

    const MeleeAttackDef* active_ = nullptr;
    WeaponType type_ { };
    int fusionPartnerType_ = -1; ///< 合体している素材の武器の種類（WeaponType の番号、負なら合体していない）
    bool fusionPartnerBoss_ = false; ///< 素材がボスの武器か
    bool bossWeapon_ = false; ///< ボスの枠の武器を振っているか（専用のコンボを使う）
    bool airMode_ = false; ///< 空中コンボ表を使用中か
    bool launcherMode_ = false; ///< 打ち上げ技を再生中か
    int stepIdx_ = 0; ///< 現在のテーブル内インデックス
    int stepDisplay_ = 0;
    float timer_ = 0.0f;
    bool hitDone_ = false;
    bool justHit_ = false;
    bool justExtraHit_ = false;
    int extraHits_ = 0; ///< 1段で出す追加ヒットの回数
    float extraHitInterval_ = 0.0f; ///< 追加ヒットの間隔（秒）
    int extraHitsFired_ = 0; ///< この段で出し終えた追加ヒットの回数

    /** @brief 今のフレームに次の追加ヒットを出せるか */
    bool CanFireExtraHit() const;
    /** @brief 今のフレームに次の連続突きを出せるか（当たりの前を回数ぶん等間隔に刻む） */
    bool CanFireFlurryHit() const {
        if (hitDone_ || flurryFired_ >= active_->flurryHits) {
            return false;
        }
        const float flurryEnd = active_->hitTime * kFlurryEndRatio;
        const float interval = (flurryEnd - active_->flurryStart) / static_cast<float>(active_->flurryHits);
        return timer_ >= active_->flurryStart + interval * static_cast<float>(flurryFired_) && timer_ < flurryEnd;
    }
    bool airMotionEnded_ = false;
    int flurryFired_ = 0; ///< この段で出し終えた連続突きの回数
    bool justFlurryHit_ = false; ///< このフレームの当たりが連続突きの1回か
    bool justStarted_ = false;
    bool startPending_ = false; ///< StartStep()で段が始まり、次のUpdate()の終わりにjustStarted_として公開する
    bool buffered_ = false; ///< cancelTime 前に押された次段入力を保持
    bool bufferedLauncher_ = false;
    bool bufferedAir_ = false;
    float chainGraceTimer_ = 0.0f; ///< モーション終了後もコンボを継続できる猶予
    ComboArray<MeleeAttackDef> sequence_ { }; ///< 自動で進めている連撃表（使っていなければdataがnullptr）
    float lungeDelta_ = 0.0f;

    static constexpr float kChainGrace = 0.75f; ///< 段間の入力猶予（秒）、位置調整を挟んでも次段へ繋げやすくする
};

} // namespace engine::game
