/**
 * @file WeaponManager.h
 * @brief スタイル別の武器データを管理するシングルトン
 */
#pragma once
#include "Weapon.h"
#include <array>
#include <optional>
#include <vector>
namespace engine::game {

/**
 * @brief スタイル別近接武器の定義を保持し選択中スタイルを管理する
 * @note 武器の定義はResources/Config/weapons.jsonから一度だけ読み、所持枠と選択中の武器はシーンをまたいで残す
 *       シーンごとに持たせないのは本編・トレーニング・ラスボス戦の間で同じ持ち物を引き継ぐため
 *       新しいランの初めにResetForNewRun、テストや演出の切り替えではResetで持ち物を初期状態へ戻す
 */
class WeaponManager {
public:
    /** @brief 同時に持てる近接武器の数（HUD・数字キー・交換画面もこの数に追従する） */
    static constexpr int kSlotCount = 3;
    /** @brief ボスから奪った武器の専用の枠の番号（ふつうの枠の後ろ、選んでいる枠の番号としてだけ使う） */
    static constexpr int kBossSlot = kSlotCount;

    /** @brief ボスの武器を手に入れた結果 */
    enum class BossAcquireResult {
        kAdded, ///< ボスの枠が空いていたので入れた
        kSame, ///< ボスの枠の武器か、その相棒と同じ種類だった（そのまま）
        kFusedSame, ///< 合体していないボスの枠の武器と同じ種類だったので、同じ種類どうしで合体した
        kNeedsMainChoice, ///< 別の種類だったので合体の主軸をどちらにするか選ぶ
    };

    /** @brief 武器入手をスロットへ反映した結果 */
    enum class AcquireResult {
        kAdded,
        kDuplicate,
        kNeedsReplacement,
    };

    /// @brief シングルトンインスタンスを取得する
    static WeaponManager* GetInstance();

    /**
     * @brief 画面に出す武器名を返す（剣・槍などの武器の種類の名前）
     * @param data 名前を出す武器
     */
    static std::wstring GetDisplayName(const WeaponData& data);

    /** @brief 選んでいる枠の近接武器の定義、枠が空でも最後に選んだ武器の定義を返す */
    const WeaponData& GetCurrent() const {
        return weapons_[index_];
    }
    /// @brief 選択中スタイルのインデックスを返す（0始まり）
    int GetIndex() const {
        return index_;
    }
    /** @brief weapons.jsonに載っている近接武器の種類の数、持っているかどうかに関係なく数える */
    int GetCount() const {
        return static_cast<int>(weapons_.size());
    }
    /** @brief weapons.jsonの並び順の近接武器の定義、添字はGetIndexやIsUnlockedの番号と同じ */
    const std::vector<WeaponData>& GetList() const {
        return weapons_;
    }

    /// @brief 次の解放済みスタイルへ切り替える（循環、未解放はスキップ）
    void SelectNext();
    /// @brief 前の解放済みスタイルへ切り替える（循環、未解放はスキップ）
    void SelectPrev();

    /** @brief 全解放済み武器を対象に次を選び、現在スロットへ割り当てる */
    void SelectNextUnlockedInCurrentSlot();

    /** @brief 全解放済み武器を対象に前を選び、現在スロットへ割り当てる */
    void SelectPrevUnlockedInCurrentSlot();

    /** @brief その番号の武器を今のランで手に入れているか、範囲外の番号はfalse */
    bool IsUnlocked(int i) const {
        return i >= 0 && i < static_cast<int>(unlocked_.size()) && unlocked_[i];
    }

    /** @brief 指定したスロットを選択する */
    void SelectSlot(int slot);
    /** @brief スロットに登録された武器インデックスを返す */
    int GetSlotWeaponIndex(int slot) const;
    /** @brief その種類の武器をどれかのスロットに持っているか */
    bool Owns(WeaponType type) const;
    /** @brief 選んでいる枠の番号、0からkSlotCount - 1がふつうの枠でkBossSlotはボスの武器の枠 */
    int GetSelectedSlot() const {
        return selectedSlot_;
    }
    /** @brief 選んでいる枠に武器が入っているか、空の枠を選んでいる間はコンボの段数を0として扱う */
    bool HasEquippedWeapon() const {
        return GetSlotWeaponIndex(selectedSlot_) >= 0;
    }
    /**
     * @brief 武器を空きスロットへ追加して満杯なら交換待ちにする
     * @note 戻り値がDuplicate（所持済みタイプの再入手）の場合、呼び出し側（GamePlayScene）が
     * player_->ChargeAwakenGauge(CombatTuning::duplicateWeaponAwakenBonus)で覚醒ゲージへ転用する
     */
    AcquireResult Acquire(WeaponType type);
    /** @brief 交換待ちの武器で指定スロットを置き換える */
    void ReplacePendingWeapon(int slot);
    /** @brief 交換待ちの武器を破棄する */
    void DiscardPendingWeapon();
    /** @brief 武器交換の選択待ちか返す */
    bool HasPendingWeapon() const {
        return pendingWeaponIndex_ >= 0;
    }
    /** @brief 枠が満杯の時に拾って交換を待っている武器の定義、HasPendingWeaponがtrueの間だけ呼ぶ */
    const WeaponData& GetPendingWeapon() const {
        return weapons_[pendingWeaponIndex_];
    }

    /**
     * @brief 道中で奪った武器を合体させるふつうの枠を選ぶ（選んでいる枠がふつうの枠ならそこ、ボスの枠なら合体していないふつうの枠）
     * @return 合体させる枠（ふつうの枠が空なら-1）
     */
    int FindFusionSlot() const;
    /**
     * @brief 交換待ちの武器を、指定した枠の武器に合体させる（合体した武器は強いが、耐久が尽きると枠ごと砕ける）
     * @param slot 合体させる枠
     * @param durability 合体の耐久（当てるたびに1減る）
     * @return 合体できたらtrue（枠が空なら合体せず、交換待ちはそのまま残す）
     */
    bool FusePendingInto(int slot, int durability);
    /**
     * @brief 指定した種類の武器を、指定した枠の武器に合体させる（もう持っている種類を奪った時に使う）
     * @param slot 合体させる枠
     * @param type 合体させる武器の種類
     * @param durability 合体の耐久（当てるたびに1減る）
     * @return 合体できたらtrue（枠が空・その種類の武器が無い時はfalse）
     */
    bool FuseInto(int slot, WeaponType type, int durability);
    /**
     * @brief ボスから奪った武器をボスの枠へ入れる（ボスの枠の武器は入れ替わらず、合体しても砕けない）
     * @param type ボスから奪った武器の種類
     * @param allowFusion 合体してよいか（設定で合体を切っている時はfalse、同じ種類でも合体せずkSameになる）
     * @return 入れたか・同じだったか・同じ種類どうしで合体したか・主軸を選ぶ必要があるか
     */
    BossAcquireResult AcquireBossWeapon(WeaponType type, bool allowFusion = true);
    /** @brief その種類のボスの武器を手に入れた時に、合体の主軸を選ぶ必要があるか（枠は変えずに調べるだけ） */
    bool NeedsBossMainChoice(WeaponType type, bool allowFusion) const;
    /** @brief ボスから奪った武器が専用の枠に入っているか */
    bool HasBossWeapon() const {
        return bossWeaponIndex_ >= 0;
    }
    /** @brief ボスの武器の枠を選んでいるか、枠が空なら選んでいてもfalse */
    bool IsBossSlotSelected() const {
        return selectedSlot_ == kBossSlot && bossWeaponIndex_ >= 0;
    }
    /** @brief 合体の主軸を選ぶ待ちか（別の種類のボスの武器を手に入れた直後） */
    bool HasPendingBossChoice() const {
        return pendingBossIndex_ >= 0;
    }
    /** @brief 主軸を選ぶ待ちの新しく手に入れたボスの武器 */
    const WeaponData& GetPendingBossWeapon() const {
        return weapons_[pendingBossIndex_];
    }
    /**
     * @brief 合体の主軸を決める（選ばなかった方が相棒になり、前の相棒は外れる）
     * @param keepCurrentMain trueなら今の主軸のまま、falseなら新しいボスの武器を主軸にする
     */
    void ChooseBossMain(bool keepCurrentMain);
    /** @brief 主軸を選ぶ待ちの新しいボスの武器を手放す（合体を切っている時、今のボスの武器はそのまま） */
    void DiscardPendingBossWeapon() {
        pendingBossIndex_ = -1;
    }
    /** @brief すべての枠に武器が入っているか */
    bool AreSlotsFull() const;
    /** @brief 指定した枠の武器に合体している相棒の武器の番号を返す（合体していなければ-1） */
    int GetFusedWeaponIndex(int slot) const;
    /** @brief 指定した枠の合体の残り耐久の割合を返す（0〜1、合体していなければ0） */
    float GetFusionDurabilityRatio(int slot) const;
    /** @brief 選んでいる枠の武器が別の武器と合体しているか */
    bool IsCurrentFused() const {
        return GetFusedWeaponIndex(selectedSlot_) >= 0;
    }
    /** @brief 選んでいる枠の武器に合体している相棒の武器（合体していなければnullptr） */
    const WeaponData* GetCurrentFusionPartner() const;
    /**
     * @brief 合体耐久が尽きたら武器を砕く、最後の1本なら合体だけを解除する
     * @param amount 減らす量
     * @return 砕けたらtrue
     */
    bool ConsumeFusionDurability(int amount);
    /** @brief 他の装備枠が埋まっていれば現在の武器を壊して次の武器を選ぶ */
    bool TryBreakCurrentWeapon();

    /**
     * @brief 指定タイプの武器を解放してそのまま装備する（敵からの武器奪取用）
     * @return 新規解放ならtrue既に解放済み（重複入手）ならfalseを返す
     * @note 実際の武器奪取フローはAcquire()を直接使う（kDuplicateとkNeedsReplacementを区別できるため）
     * この関数はkAddedかどうかだけを見たい単純なケース向けの薄いラッパー
     */
    bool Unlock(WeaponType type);

    /** @brief 全武器を解放し先頭からスロット数ぶんを登録する */
    void UnlockAll();

    /**
     * @brief トレーニング用に指定武器を現在のスロットへ装備する
     * @param type 装備する武器種別
     */
    void EquipForTraining(WeaponType type);

    /**
     * @brief タイトルデモ用に指定武器を装備する（スロットから押し出した武器も解放済みのまま残す）
     * @param type 装備する武器種別
     */
    void EquipForDemo(WeaponType type);

    /**
     * @brief 全武器を未解放状態へ戻す（新しいランの開始時に呼ぶ）
     * @note シングルトンのためトレーニング等で装備した武器がシーンをまたいで残ってしまうのを防ぐ
     */
    void Reset();

    /**
     * @brief 新しいランの開始時に呼ぶ、Reset()した上でgame_rules.jsonのstarterWeaponを最初のスロットへ装備する
     * @note starterWeaponが空文字なら素手のまま開始する
     */
    void ResetForNewRun();

    /** @brief 1枠ぶんの合体の状態（土台の武器が入れ替わったら無効として扱う） */
    struct Fusion {
        int baseIndex = -1; ///< 合体した時に枠に入っていた武器の番号
        int partnerIndex = -1; ///< 合体させた相棒の武器の番号（-1なら合体していない）
        int durability = 0; ///< 残りの耐久
        int maxDurability = 0; ///< 合体した時の耐久
    };
    /** @brief 解放状況・装備状態の実行時スナップショット（タイトルデモ等、一時的にUnlockAll()する場面の退避・復元用） */
    struct Snapshot {
        std::vector<bool> unlocked;
        std::array<int, kSlotCount> slots { -1, -1, -1 };
        int index = 0;
        int selectedSlot = -1;
        int pendingWeaponIndex = -1;
        std::array<Fusion, kSlotCount> fusions {}; ///< 枠ごとの合体（セーブには残さない）
        int bossWeapon = -1; ///< ボスの枠の武器の番号（-1なら空）
        int bossPartner = -1; ///< ボスの枠に合体している相棒の番号（-1なら合体していない）
    };
    /** @brief 現在の解放状況・装備状態を退避する */
    Snapshot SaveSnapshot() const;
    /** @brief SaveSnapshot()で退避した状態へ戻す */
    void RestoreSnapshot(const Snapshot& snapshot);
    /**
     * @brief 今の持ち物を1つだけ取っておく（チュートリアルで手に入れた武器を本編へ持ち込ませないため）
     * @note マップのシーンはチュートリアルの間に作り直されるので、取っておいた物はシーンではなくここで持つ
     */
    void StashSnapshot() {
        stash_ = SaveSnapshot();
    }
    /** @brief 取っておいた持ち物へ戻して手放す（取っていなければ持ち物を触らない） */
    void RestoreStashedSnapshot() {
        if (stash_) {
            RestoreSnapshot(*stash_);
            stash_.reset();
        }
    }

private:
    WeaponManager();
    /** @brief 解放済みの武器をdirection（+1で次、-1で前）の向きに探して現在のスロットへ割り当てる */
    void SelectUnlockedInCurrentSlot(int direction);

    std::vector<WeaponData> weapons_;
    std::vector<bool> unlocked_;
    std::optional<Snapshot> stash_; ///< StashSnapshotで取っておいた持ち物（無ければ空）
    std::array<int, kSlotCount> slots_ { -1, -1, -1 };
    /** @brief 指定した枠の合体の状態が今も有効か（枠の武器が合体した時のままか） */
    bool IsFusionValid(int slot) const;
    /** @brief すべての枠の合体を解く */
    void ClearFusions();
    std::array<Fusion, kSlotCount> fusions_ {};
    int bossWeaponIndex_ = -1; ///< ボスの枠の武器の番号（-1なら空、ふつうの枠の武器とは別に持ち、unlocked_には数えない）
    int bossPartnerIndex_ = -1; ///< ボスの枠に合体している相棒の番号（-1なら合体していない、耐久は無い）
    int pendingBossIndex_ = -1; ///< 主軸を選ぶ待ちの新しいボスの武器の番号
    /** @brief 指定した枠に武器が入っているか（ボスの枠も含む） */
    bool IsSlotFilled(int slot) const {
        return GetSlotWeaponIndex(slot) >= 0;
    }
    /** @brief 指定した枠の武器に相棒を合体させる（耐久を満タンにする） */
    void SetFusion(int slot, int partnerIndex, int durability);
    int index_ = 0;
    int selectedSlot_ = -1;
    int pendingWeaponIndex_ = -1;
};

} // namespace engine::game
