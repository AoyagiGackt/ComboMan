/**
 * @file RunData.h
 * @brief 保持するゲームデータを管理するファイル
 */
#pragma once
#include "GameRules.h"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>
namespace engine::game {
/**
 * @brief 保持するデータを管理するシングルトンクラス
 * @note シーン遷移をまたいで HP・スコア・スキル・フロア番号を共有する
 * 新しいランを開始する際は StartNewRun() で全データをリセットすること
 */
class RunData {
public:
    /** @brief RunData の唯一のインスタンスを取得する */
    static RunData* GetInstance() {
        static RunData sInst;
        return &sInst;
    }

    /** @brief プレイヤーが習得可能なスキルの種類 */
    enum class Skill {
        kBlinkPlus, ///< ブリンク距離 x1.5
        kComboExtend, ///< コンボ最大数 +1
        kFastFire, ///< 連射速度 2倍
        kAwakenBoost, ///< 覚醒ゲージ蓄積 x1.5
        kSpeedUp, ///< 移動速度 x1.2
        kHighJump, ///< ジャンプ力 x1.25
        kJuggleExtend, ///< 乱舞スラッシュ +4
        kStylePersist, ///< スタイルメーター減少 x0.6
        kCount
    };
    static constexpr int kSkillCount = static_cast<int>(Skill::kCount);

    /** @brief マップ上のノードの種類 */
    enum class NodeType { kCombat,
        kElite,
        kShop,
        kRest,
        kBoss };

    /** @brief ランの途中か、StartNewRun とセーブからの再開で true になり EndRun で false に戻る */
    bool IsRunActive() const {
        return isRunActive_;
    }

    /** @brief 現在 HP */
    int GetHp() const {
        return hp_;
    }

    /** @brief 最大 HP */
    int GetMaxHp() const {
        return maxHp_;
    }

    /** @brief このランで積み上げたスコア */
    int GetScore() const {
        return score_;
    }

    /** @brief 現在フロア（0=floor1, 1=floor2, 2=floor3, 3=boss） */
    int GetFloor() const {
        return floor_;
    }

    /** @brief 今遊んでいる（これから遊ぶ）ステージの番号、クリア済みのステージを遊び直す時は GetFloor より小さい */
    int GetPlayFloor() const {
        return playFloor_;
    }

    /** @brief ステージから戻る時に入口から出る印を立てる */
    void MarkPortalReturnPending() {
        portalReturnPending_ = true;
    }
    /** @brief 入口から出る印を消費する */
    bool ConsumePortalReturnPending() {
        const bool pending = portalReturnPending_;
        portalReturnPending_ = false;
        return pending;
    }
    /** @brief マップで入ったステージの番号を覚える（進行度の GetFloor は変えない） */
    void SetPlayFloor(int floor) {
        playFloor_ = floor;
    }

    /** @brief クリア済みのステージを遊び直しているか（クリアしても進行度は進めない） */
    bool IsReplayingClearedStage() const {
        return playFloor_ < floor_;
    }
    /** @brief チュートリアルのステージを遊んでいるかを設定する（進行度・スコア・セーブには数えない） */
    void SetTutorialActive(bool active) {
        tutorialActive_ = active;
    }
    /** @brief チュートリアルのステージを遊んでいる間か、この間の結果は進行とセーブに数えない */
    bool IsTutorialActive() const {
        return tutorialActive_;
    }
    /**
     * @brief ステージの操作説明をもう見せたか
     * @note 見せるのは起動してから一度だけ、新しいランを始めても戻さない（同じ人が続けて遊ぶ前提）
     */
    bool IsStageGuideShown() const {
        return stageGuideShown_;
    }
    /** @brief ステージの操作説明を見せたことにする */
    void MarkStageGuideShown() {
        stageGuideShown_ = true;
    }
    /**
     * @brief そのゲームの型の操作説明をもう見せたか
     * @note 型ごとに起動してから一度だけ見せる、ステージの操作説明と同じく新しいランでも戻さない
     */
    bool IsModeGuideShown(const std::string& modeId) const {
        return shownModeGuides_.contains(modeId);
    }
    /**
     * @brief そのステージに初めて入ったなら覚えて true を返す
     * @note 開始の演出で初回だけの段階を出すのに使う、起動している間だけ覚えてセーブしない
     */
    bool MarkStageVisited(const std::string& stageKey) {
        return visitedStages_.insert(stageKey).second;
    }
    /** @brief そのゲームの型の操作説明を見せたことにする */
    void MarkModeGuideShown(const std::string& modeId) {
        shownModeGuides_.insert(modeId);
    }
    /**
     * @brief 確認用のクリアで次に銃の演出を見せるかを返し、次の回のために入れ替える
     * @note 剣と銃の両方の見え方を交互に確かめるため、シーンが作り直されても順番を覚えておく
     */
    bool TakeNextDebugClearByGun() {
        const bool byGun = nextDebugClearByGun_;
        nextDebugClearByGun_ = !nextDebugClearByGun_;
        return byGun;
    }

    /** @brief 現在選択されているノード種別 */
    NodeType GetCurrentNode() const {
        return currentNode_;
    }

    /** @brief セーブ用に習得済みスキルの独立したコピーを取得する */
    std::vector<Skill> GetSkillSnapshot() const {
        return skills_;
    }

    /** @brief 今のランで習得した技の数、StartNewRun で 0 に戻る */
    size_t GetSkillCount() const {
        return skills_.size();
    }

    /** @brief 習得順に各スキルを渡す、処理中は習得状態を変更しない */
    template<class Visitor>
    void VisitSkills(const Visitor& visitor) const {
        for (Skill skill : skills_) {
            visitor(skill);
        }
    }

    /** @brief マップで選んだ次の部屋の種類を決める、本編のシーンはこの種類で部屋の中身を組み立てる */
    void SetCurrentNode(NodeType node) {
        currentNode_ = node;
    }

    /** @brief フロアを1つ進める（次にマップを開いた時に、クリアしたステージの解放演出を見せる） */
    void AdvanceFloor() {
        ++floor_;
        liberationPending_ = true;
    }

    /** @brief クリアしたステージの解放演出をまだ見せていなければ true を返し、見せた扱いにする */
    bool ConsumeLiberationPending() {
        const bool pending = liberationPending_;
        liberationPending_ = false;
        return pending;
    }

    /** @brief ラスボス戦を残しているか（最後のステージをクリアしてから、ラスボスを倒すまで true） */
    bool IsFinalBossPending() const {
        return finalBossPending_;
    }
    /** @brief ラスボス戦を残しているかを決める（最後のステージのクリアで true、ラスボスの撃破で false） */
    void SetFinalBossPending(bool pending) {
        finalBossPending_ = pending;
    }

    /**
     * @brief ボスから奪った技を習得済みにする（game_rules.jsonのbossTechnique名）
     * @note ボスの武器奪取と同時に呼ばれる、以降、該当する固有技が強化版になる
     */
    void AddBossTechnique(const std::string& name) {
        if (!name.empty() && !HasBossTechnique(name)) {
            bossTechniques_.push_back(name);
        }
    }
    /** @brief 今のランでそのボスの技を習得したか、名前はボスの技の定義の名前 */
    bool HasBossTechnique(const std::string& name) const {
        return std::find(bossTechniques_.begin(), bossTechniques_.end(), name) != bossTechniques_.end();
    }

    /**
     * @brief 作った合体の組み合わせを合体図鑑に登録する（ランごと、NEW GAME で消える）
     * @param baseType 土台の武器の種類（WeaponType の番号）
     * @param partnerType 相棒の武器の種類（WeaponType の番号）
     * @param bossFusion ボスの武器どうしの合体か（図鑑の別のページに載せる）
     * @return 初めて作った組み合わせなら true
     */
    bool RecordFusion(int baseType, int partnerType, bool bossFusion) {
        return FusionRecipes(bossFusion).insert({ baseType, partnerType }).second;
    }
    /** @brief その組み合わせの合体を今のランで作ったか、合体図鑑で作った組み合わせだけを見せるのに使う */
    bool HasFusion(int baseType, int partnerType, bool bossFusion) const {
        const std::set<std::pair<int, int>>& recipes = bossFusion ? bossFusionRecipes_ : fusionRecipes_;
        return recipes.contains({ baseType, partnerType });
    }
    /** @brief このランで作った組み合わせの数 */
    int FusionCount(bool bossFusion) const {
        return static_cast<int>((bossFusion ? bossFusionRecipes_ : fusionRecipes_).size());
    }

    /** @brief ステージ1つ分の戦績（スタイルの最高値はセーブのため千分率の整数で持つ） */
    struct StageRecord {
        int32_t floor = 0; ///< ステージの番号
        int32_t stylePermille = 0; ///< スタイルゲージの最高値（0〜1000）
        int32_t seconds = 0; ///< クリアにかかった秒数
        int32_t score = 0; ///< このステージで得たスコア
    };
    static constexpr float kStylePermilleScale = 1000.0f; ///< スタイルゲージの値から千分率への倍率

    /** @brief ステージの戦績を記録する（遊び直した時は、前よりスタイルが良い時だけ置き換える） */
    void RecordStage(const StageRecord& record) {
        for (StageRecord& existing : stageRecords_) {
            if (existing.floor == record.floor) {
                if (record.stylePermille > existing.stylePermille) {
                    existing = record;
                }
                return;
            }
        }
        stageRecords_.push_back(record);
        std::sort(stageRecords_.begin(), stageRecords_.end(), [](const StageRecord& a, const StageRecord& b) {
            return a.floor < b.floor;
        });
    }

    /** @brief ステージ順に並んだ戦績の独立したコピーを取得する */
    std::vector<StageRecord> GetStageRecordSnapshot() const {
        return stageRecords_;
    }

    /** @brief スコアを加算する */
    void AddScore(int amount) {
        score_ += amount;
    }

    /**
     * @brief HPを回復する（maxHpを超えない）
     * @param amount 回復量
     */
    void Heal(int amount) {
        hp_ = (std::min)(hp_ + amount, maxHp_);
    }

    /**
     * @brief ダメージを受ける（0未満にはならない）
     * @param amount ダメージ量
     */
    void TakeDamage(int amount) {
        hp_ = (std::max)(hp_ - amount, 0);
    }

    /**
     * @brief 今のランでその技を習得したか
     * @param s チェックするスキル
     * @return 習得済みなら true
     */
    bool HasSkill(Skill s) const {
        for (auto sk : skills_) {
            if (sk == s) {
                return true;
            }
        }
        return false;
    }

    /**
     * @brief スキルを習得リストに追加する
     * @param s 追加するスキル
     */
    void AddSkill(Skill s) {
        skills_.push_back(s);
    }

    /**
     * @brief 新しいランを開始し、全データを初期状態にリセットする
     */
    void StartNewRun() {
        isRunActive_ = true;
        hp_ = maxHp_ = GameRules::GetInstance()->Get().playerMaxHp;
        score_ = 0;
        floor_ = 0;
        playFloor_ = 0;
        portalReturnPending_ = false;
        liberationPending_ = false;
        finalBossPending_ = false;
        tutorialActive_ = false;
        skills_.clear();
        bossTechniques_.clear();
        fusionRecipes_.clear();
        bossFusionRecipes_.clear();
        stageRecords_.clear();
        currentNode_ = NodeType::kCombat;
    }

    /** @brief ランを終了扱いにする（素材の事前記録で一時的に開始したランを、タイトル前の状態へ戻すため） */
    void EndRun() {
        isRunActive_ = false;
    }

    /**
     * @brief セーブデータからラン状態を復元する
     * @note SaveDataManager::LoadContinue から呼び出される
     */
    void RestoreFromSave(int hp, int maxHp, int score, int floor, NodeType node, const std::vector<Skill>& skills,
        const std::vector<StageRecord>& stageRecords) {
        isRunActive_ = true;
        hp_ = hp;
        maxHp_ = maxHp;
        score_ = score;
        floor_ = floor;
        playFloor_ = floor;
        portalReturnPending_ = false;
        liberationPending_ = false;
        finalBossPending_ = false;
        currentNode_ = node;
        skills_ = skills;
        stageRecords_ = stageRecords;
    }

    /** @brief スキル1つ分の表示文字列 */
    struct SkillText {
        const char* label; ///< 英字の短い表示名と効果
        const wchar_t* nameJp; ///< 日本語名
        const wchar_t* descJp; ///< 日本語説明
    };

    /**
     * @brief スキルの表示文字列をまとめて返す
     * @param s 文字列を取得したいスキル
     * @return 範囲外のスキルには不明表示を返す
     */
    static const SkillText& GetSkillText(Skill s) {
        // Skill の並び順と一致させる
        static constexpr SkillText kTexts[kSkillCount] = {
            { "BLINK+    dist x1.5", L"ブリンク強化", L"ブリンク距離が 1.5倍になる" },
            { "COMBO+    max +1", L"コンボ延長", L"コンボ最大数が 1段階増加" },
            { "FASTFIRE  rate x2", L"速射", L"弾の連射速度が 2倍になる" },
            { "AWAKEN+   gauge x1.5", L"覚醒促進", L"覚醒ゲージの蓄積速度が 1.5倍" },
            { "SPEED+    move x1.2", L"疾走", L"移動速度が 1.2倍になる" },
            { "HIGHJUMP  jump x1.25", L"跳躍強化", L"ジャンプ力が 1.25倍になる" },
            { "JUGGLE+   +4 slashes", L"乱舞強化", L"乱舞スラッシュ回数が 4回増加" },
            { "STYLEKEEP decay x0.6", L"スタイル維持", L"スタイルメーターの減衰が 0.6倍" },
        };
        static constexpr SkillText kUnknown = { "???", L"？？？", L"" };
        const int index = static_cast<int>(s);
        return (index >= 0 && index < kSkillCount) ? kTexts[index] : kUnknown;
    }

    /**
     * @brief スキルの表示名を返す
     * @param s 名前を取得したいスキル
     * @return スキルの表示文字列
     */
    static const char* SkillName(Skill s) {
        return GetSkillText(s).label;
    }

    /**
     * @brief スタイルゲージのピーク値からランク文字列を返す
     * @param peak スタイルゲージのピーク値（0.0〜1.0）
     * @return ランク文字列（"SSS" 〜 "D"）
     */
    static const char* CalcRank(float peak) {
        return FindRankThreshold(peak).rank;
    }

private:
    /** @brief スタイルゲージのピーク値ごとのランク（閾値の高い順に並べる） */
    struct RankThreshold {
        float minPeak;
        const char* rank;
    };
    static constexpr RankThreshold kRankThresholds[] = {
        { 0.95f, "SSS" },
        { 0.90f, "SS" },
        { 0.80f, "S" },
        { 0.65f, "A" },
        { 0.45f, "B" },
        { 0.25f, "C" },
        { 0.0f, "D" },
    };
    /** @brief スタイルの最高値に対応するランクを返す */
    static const RankThreshold& FindRankThreshold(float peak) {
        for (const RankThreshold& threshold : kRankThresholds) {
            if (peak >= threshold.minPeak) {
                return threshold;
            }
        }
        return kRankThresholds[std::size(kRankThresholds) - 1];
    }

    /** @brief ラン開始前の進行データを生成する */
    RunData() = default;

    bool isRunActive_ = false; ///< ラン進行中かどうか
    int hp_ = kDefaultPlayerMaxHp; ///< 現在 HP
    int maxHp_ = kDefaultPlayerMaxHp; ///< 最大 HP
    int score_ = 0; ///< このランのスコア（フロアクリア時のランクに応じて加算）
    int floor_ = 0; ///< 現在フロア（0=floor1, 1=floor2, 2=floor3, 3=boss）
    int playFloor_ = 0; ///< 今遊んでいるステージ（クリア済みを遊び直す時は floor_ より小さい）
    bool portalReturnPending_ = false; ///< 入口から戻る演出の印
    bool liberationPending_ = false; ///< クリアしたステージの解放演出をマップでまだ見せていないか
    bool finalBossPending_ = false; ///< ラスボス戦を残しているか
    bool tutorialActive_ = false; ///< チュートリアルのステージを遊んでいるか（セーブしない）
    bool stageGuideShown_ = false; ///< 起動してからステージの操作説明を見せたか（セーブしない）
    std::set<std::string> shownModeGuides_; ///< 起動してから操作説明を見せたゲームの型の名前（セーブしない）
    std::set<std::string> visitedStages_; ///< 起動してから入ったステージの名前（セーブしない）
    bool nextDebugClearByGun_ = false; ///< 確認用のクリアで次に銃の演出を見せるか（セーブしない）
    NodeType currentNode_ = NodeType::kCombat; ///< 現在選択されているノード種別

    /** @brief 習得済みスキルのリスト */
    std::vector<Skill> skills_;
    std::vector<StageRecord> stageRecords_; ///< クリア済みステージの戦績（ステージ順）
    std::vector<std::string> bossTechniques_; ///< ボスから奪って習得した技名（StartNewRunで消える、セーブ対象外）
    std::set<std::pair<int, int>> fusionRecipes_; ///< 作った合体の組み合わせ（土台と相棒の WeaponType の番号、StartNewRunで消える、セーブ対象外）
    std::set<std::pair<int, int>> bossFusionRecipes_; ///< 作ったボスの武器どうしの合体の組み合わせ（同じ）

    /** @brief ふつうの合体かボスの武器どうしの合体の、組み合わせの記録を返す */
    std::set<std::pair<int, int>>& FusionRecipes(bool bossFusion) {
        return bossFusion ? bossFusionRecipes_ : fusionRecipes_;
    }
};

} // namespace engine::game
