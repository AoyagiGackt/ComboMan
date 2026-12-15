/**
 * @file GameSmokeTest.h
 * @brief ゲーム専用の自動テスト手順と状態の監視
 */
#pragma once
#include "MenuTourState.h"
#include "SmokeTestRunner.h"
#include "Vector3.h"
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

namespace engine {
class ScreenCapture;
}

namespace engine::game {

/** @brief ステージと武器に関わる手順を進める */
class GameSmokeTest final : public SmokeTestGame {
public:
    /** @brief ゲーム本体が所有する進行役を借りる */
    explicit GameSmokeTest(SmokeTestRunner& runner) : runner_(runner) {}
    /** @brief 手順が頼んだ、ボスと向き合う準備を受け取る（受け取ったら頼みは消える、ボスの体力を1にしてプレイヤーを手前へ移すため） */
    static bool ConsumeBossDuelRequest() {
        const bool requested = sBossDuelRequested;
        sBossDuelRequested = false;
        return requested;
    }
    /** @brief clearShowcaseが頼んだ倒し方の名前を受け取る（受け取ったら頼みは消える、頼みが無ければ空） */
    static std::string ConsumeClearShowcaseRequest();
    /**
     * @brief clearShowcaseの最中なら、クリアの決め演出の進み具合に合わせて画面を保存する（シーンがクリアの更新のたびに呼ぶ）
     * @param striking 決めの斬線や衝撃を入れている段階か（falseになった所から割れ始める）
     * @param capture 次に描いた絵を保存する仕組み
     */
    static void CaptureClearShowcase(bool striking, engine::ScreenCapture& capture);
    /** @brief 設定を返す */
    SmokeTestConfig GetConfig() const override;
    /** @brief ステージの状態を決まった順で返す */
    void ObserveAgentState(std::vector<float>& out) const override;
    /** @brief 状態の各要素の名前を順に返す */
    std::vector<std::string> GetAgentStateNames() const override;
    /** @brief 選べる操作を返す */
    std::vector<SmokeTestAgentAction> GetAgentActions() const override;
    /** @brief ステージ内の進み具合を返す */
    float GetAgentProgress() const override;
    /** @brief 新しく試した場所だけを報酬にするため累計を返す */
    size_t GetAgentHotspotCount() const override;
    /** @brief 現在の画面の名前を返す */
    const std::string& GetCurrentSceneName() const override;
    /** @brief 画面の切り替え中かを返す */
    bool IsChangingScene() const override;
    /** @brief 武器の交換や合体の主軸を選ぶ画面を重ねて、後ろを暗くしているか */
    bool IsBackgroundDimmed() const override;
    /** @brief 画面を切り替えた回数を返す */
    uint32_t GetSceneSwitchCount() const override;
    /** @brief 画面の切り替えを頼む */
    void ChangeScene(const std::string& scene) override;
    /** @brief ゲーム固有の設定を読む */
    void LoadSettings(const nlohmann::json& script) override;
    /** @brief 自動テスト開始時の準備をする */
    void OnStart() override;
    /** @brief 画面が落ち着いたかを調べる前にゲームの状態を整える */
    void OnFrame() override;
    /** @brief 手順を進める直前にゲームの入力を補う */
    void BeforeAction() override;
    /** @brief 手順終了時に残った要求を片付ける */
    void OnStepFinished() override;
    /** @brief ゲーム固有の手順なら真を返して完了したかをdoneに入れる */
    bool UpdateAction(const SmokeTestStep& step, bool& done) override;
    /** @brief 状態の指紋を作る */
    SmokeTestReplay::Checkpoint Capture(uint64_t frame) const override;
    /** @brief 前回の記録と比べるステージの一覧を返す */
    std::vector<BugHuntChanges::Stage> GetStages() const override;
    /** @brief 監視に渡すステージの名前を返す */
    std::string GetStageLabel() const override;
    /** @brief 不具合の記録に添える様子を返す */
    std::string GetContextSuffix(const SmokeTestStep& step) const override;
    /** @brief 変更のまとめにゲーム固有の結果を書き足す */
    void WriteChangesReport(std::ostream& report) const override;

private:
    /** @brief 判断の合間に通った場所も報酬に含める */
    void RecordAgentHotspots();
    static constexpr const char* kNextWeaponName = "next"; ///< 武器を一覧の順に渡す指定
    static constexpr const char* kGameplaySceneName = "GAMEPLAY"; ///< プレイヤーと敵を調べるステージの画面
    /** @brief 近くへ移って試す配置物1つ */
    struct VisitTarget {
        std::string name; ///< 配置物の名前
        std::string kind; ///< 配置物の種類
        Vector3 position {}; ///< ワールドの位置
    };

    /** @brief coverGapsで狙う物1つ（まだ試していない物を起こすために渡す武器と、することの組） */
    struct GapTarget {
        std::string weapon; ///< 渡す武器の種類の名前
        bool bossWeapon = false; ///< ボスの枠に渡すか（ボスの武器のコンボを試す時）
        bool duel = false; ///< ボスの体力を1にして手前へ移り、この武器で倒すか（とどめの型を試す時）
        std::string reason; ///< 報告に出す狙う物の説明
    };

    /** @brief menuTourで押したキーの後に起きるはずのこと */
    enum class MenuTourExpect {
        kNone, ///< 確かめない
        kAppear, ///< メニューが出る
        kOpen, ///< 別のページが開く
        kReturn, ///< 開く前のページへ戻る
        kClose, ///< メニューが閉じる
        kMove, ///< カーソルかタブが動く
    };

    /** @brief menuTourの進み具合（どの画面を一巡してどの行を開いたか） */
    struct MenuTourProgress {
        bool started = false; ///< 始めたか（手順に入った最初のフレームで中身を消す）
        bool pauseRequested = false; ///< ポーズを開くキーを押したか（2回押して閉じないように）
        std::set<std::string> swept; ///< 全部の行を一巡したメニュー
        std::set<std::string> opened; ///< 決定して開いた行（画面の名前＋行）
        std::string current; ///< 今いる画面の名前（変わったら数え直す）
        int moves = 0; ///< 今の画面（タブ）で押した数
        int tabsDone = 0; ///< 今の画面で見終わったタブ・ページの数
        int navigation = 0; ///< 開く行へカーソルを動かした数（届かない行を飛ばすため）
        int frames = 0; ///< 始めてからのフレーム数
        int settleFrames = 0; ///< キーを押した後、画面が落ち着くまで待つ残りのフレーム数
        int auditFrames = 0; ///< 今の画面の文字を調べ終わるのを待ったフレーム数
        int pages = 0; ///< 調べた画面の数（行・マスごと）
        uint8_t heldKey = 0; ///< 押していて次のフレームに離すキー（0なら押していない）
        MenuTourExpect expect = MenuTourExpect::kNone; ///< 押したキーの後に起きるはずのこと
        MenuTourState before; ///< キーを押す前の様子
        std::vector<std::string> parents; ///< 開いてきたページの名前（後ろほど今に近い）
        int expectFrames = 0; ///< 起きるはずのことを待ったフレーム数
    };

    /** @brief defeatRetryの段階 */
    enum class DefeatPhase {
        kReady, ///< ステージが始まって落ち着くのを待つ
        kDie, ///< 体力を0にしてゲームオーバーの選ぶ画面を待つ
        kChoose, ///< 行を選んで決定し画面が切り替わるのを待つ
        kArrive, ///< 選んだ行き先に着くのを待つ
        kOnMap, ///< マップに着いて少し待ってからステージへ入り直す
        kMove, ///< やり直したステージで左右に動けるかを見る
        kRecover, ///< おかしかった時にステージへ入り直して後の手順を続けられるようにする
    };

    /** @brief defeatRetryの進み具合 */
    struct DefeatTrial {
        bool started = false; ///< 始めたか
        DefeatPhase phase = DefeatPhase::kReady; ///< 今の段階
        int phaseFrames = 0; ///< 今の段階に入ってからのフレーム数
        size_t choice = 0; ///< 何番目の行き先を試しているか
        uint32_t switchCount = 0; ///< 選ぶ画面が出た時の画面の切り替え回数
        bool audited = false; ///< ゲームオーバーの画面の文字のはみ出しを調べたか
        uint8_t heldKey = 0; ///< 押していて次のフレームに離すキー（0なら押していない）
        float originX = 0.0f; ///< 今の向きに押し始めた時の横位置
        bool movedRight = false; ///< 右へ動けたか
        bool movedLeft = false; ///< 左へ動けたか
    };

    /** @brief menuTourの手順を1フレーム進める（メニューの行・タブ・マスを1つずつ選んで文字のはみ出しを調べる、終わったらtrue） */
    bool UpdateMenuTour(const SmokeTestStep& step);
    /**
     * @brief 今のメニューの様子から次に押すキーを決める
     * @return 押すキー（0なら見終わった）
     */
    uint8_t NextMenuTourKey(const MenuTourState& state);
    /**
     * @brief 押したキーの後に起きるはずのことが起きたかを見る
     * @return まだ待つならtrue
     */
    bool WaitForMenuTour(const MenuTourState& state);
    /** @brief 押すキーからその後に起きるはずのことを決める */
    static MenuTourExpect ExpectAfter(const MenuTourState& state, uint8_t key);
    /** @brief defeatRetryで選んだ先の画面に着くのを待ち、着いたら次の段階へ進む */
    void UpdateDefeatArrival();
    /** @brief defeatRetryの手順を1フレーム進める（わざとやられてゲームオーバーの行き先を全部試す、終わったらtrue） */
    bool UpdateDefeatRetry(const SmokeTestStep& step);
    /** @brief defeatRetryの次の段階へ進む */
    void EnterDefeatPhase(DefeatPhase phase);
    /** @brief defeatRetryで止まった所を報告しステージへ入り直す段階へ移る */
    void AbandonDefeatTrial(const std::string& subject, const std::string& detail);
    /** @brief ゲームオーバーの選ぶ画面で行を選んで決定する（画面が切り替わったらtrue） */
    bool ChooseDefeatRow(int row);
    /** @brief やり直したステージで左右へ交互に動かす（両方へ動けたらtrue） */
    bool TryMoveAfterRetry();
    /** @brief 今の画面を報告に出す時の名前（行・タブ・マスの番号つき） */
    static std::string MenuTourLabel(const MenuTourState& state);
    /** @brief 今のランで次に遊ぶステージ（最後のステージの後はラスボス戦）へ直接入る */
    bool EnterNextStage();
    /** @brief マップの入口と同じ準備をしてチュートリアルのステージへ直接入る（クリアやポーズで抜けるとマップへ戻る） */
    bool EnterTutorial();
    /**
     * @brief ボスを倒さずにボスの武器を渡す（ボスの枠が埋まっていれば、主軸を選ぶ画面が出る）
     * @param weaponName 武器の種類の名前（空なら今のボスの枠と違う種類を選ぶ）
     * @param makeMain 主軸を選ぶ画面が出る時に、画面を通さずに渡した武器を主軸にするか
     */
    bool GrantBossWeapon(const std::string& weaponName, bool makeMain);
    /**
     * @brief ふつうの武器を渡して枠に入れる（枠が満杯なら1つ目の枠と入れ替える）
     * @param weaponName 武器の種類の名前（nextなら一覧の順に次の種類）
     * @return 入れた枠（渡せなければ-1）
     */
    int GrantWeapon(const std::string& weaponName);
    /** @brief grantWeaponの手順を1フレーム進める（渡した後、その枠の数字キーで持ち替える、終わったらtrue） */
    bool UpdateGrantWeapon(const SmokeTestStep& step);
    /** @brief clearShowcaseの手順を1フレーム進める（クリアの決め演出を確認用に始めて決めた時刻の画面を保存する、撮り終えたらtrue） */
    bool UpdateClearShowcase(const SmokeTestStep& step);
    /** @brief coverGapsの手順を1フレーム進める（まだ試していない物を1つずつ狙って操作する、終わったらtrue） */
    bool UpdateCoverGaps(const SmokeTestStep& step);
    /**
     * @brief まだ試していないコンボの段ととどめの型から、狙う物の並びを作る
     * @param only comboならコンボの段だけ、executionならとどめの型だけ、空なら両方
     */
    void BuildGapTargets(const std::string& only);
    /** @brief 今のステージのボスを置いた場所の手前へプレイヤーを移す（ボスがまだ出ていなくても近づいて出させるため、置いていなければfalse） */
    bool TeleportToStageBoss();
    /** @brief 変えていないステージを遊ばずに、クリアした扱いで進行度だけ進める */
    void SkipFloor(int floor);
    /** @brief 最後のステージの後にラスボス戦へ入る（変えていなければ、ここで手順を終える、終わったらtrue） */
    bool EnterFinalBoss(const SmokeTestStep& step);
    /** @brief visitChangedの手順を1フレーム進める（変えた配置物の近くへ1つずつ移り、決めた秒数だけ操作する、終わったらtrue） */
    bool UpdateVisit(const SmokeTestStep& step);
    /** @brief 練習場で武器を拾うか、装備と合体耐久の結果を検証する */
    bool CheckTrainingWeapon(const SmokeTestStep& step);
    /** @brief 今のステージで近くへ移って試す配置物を集める */
    void BuildVisitTargets();
    /** @brief プレイヤーを配置物の手前へ移す */
    void TeleportTo(const VisitTarget& target);
    /** @brief 手順で指定した武器の名前を読む */
    static std::string WeaponName(const SmokeTestStep& step);

    SmokeTestRunner& runner_; ///< ゲーム本体が所有する進行役
    std::unordered_set<std::string> agentHotspots_; ///< 再訪を区別するためステージをまたいで保持する鍵
    size_t grantRotation_ = 0; ///< grantBossWeaponのweaponがnextの時に、次に渡す武器の一覧の番号
    size_t weaponGrantRotation_ = 0; ///< grantWeaponのweaponがnextの時に、次に渡す武器の一覧の番号
    int grantedSlot_ = -1; ///< grantWeapon・coverGapsで武器を入れた枠（数字キーで持ち替えるため、ボスの枠ならkBossSlot）
    std::vector<GapTarget> gapTargets_; ///< coverGapsで狙う物の並び
    size_t gapIndex_ = 0; ///< coverGapsで今狙っている物の番号
    int gapFrame_ = 0; ///< coverGapsで今の物を狙い始めてからのフレーム数
    bool keepPlayerAlive_ = false; ///< 体力が減りすぎたら全快させるか（手順の表のkeepPlayerAlive）
    std::vector<VisitTarget> visitTargets_; ///< 今のvisitChangedで近くへ移って試す配置物
    std::string visitLabel_; ///< 今試している配置物（記録に添える）
    int visitedCount_ = 0; ///< 近くへ移って試した配置物の数（報告に出す）
    int maxVisitsPerStage_ = 0; ///< 1つのステージで試す配置物の数の上限（手順の表のmaxVisitsPerStage）
    float visitOffset_ = 0.0f; ///< 配置物からどれだけ左に移るか（手順の表のvisitOffset）
    float visitRaise_ = 0.0f; ///< 配置物からどれだけ上に移るか（手順の表のvisitRaise）
    std::vector<std::string> visitSkipKinds_; ///< 近くで試さない種類（手順の表のvisitSkipKinds）
    MenuTourProgress menuTour_; ///< menuTourの進み具合
    DefeatTrial defeatTrial_; ///< defeatRetryの進み具合
    bool defeatTrialDone_ = false; ///< やられてからのやり直しを一度試したか（onceのdefeatRetryを飛ばすため）
    bool menuTourDoneInStage_ = false; ///< ステージのポーズを一度見回したか（onceのmenuTourを飛ばすため）
    static inline bool sBossDuelRequested = false; ///< ボスと向き合う準備を頼んでいるか（ゲーム側がConsumeBossDuelRequestで受け取る）

    /** @brief clearShowcaseの段階 */
    enum class ShowcasePhase {
        kIdle, ///< 頼んでいない
        kRequested, ///< 頼んだがシーンがまだ受け取っていない
        kRunning, ///< 演出の最中で画面を撮っている
        kDone, ///< 撮り終えた
    };
    /** @brief clearShowcaseで撮る段取り */
    struct ClearShowcase {
        ShowcasePhase phase = ShowcasePhase::kIdle; ///< 今の段階
        std::string profile; ///< 見せる倒し方の名前（clear_finish.jsonのweaponsの名前）
        std::vector<float> strikeShots; ///< 演出を始めてから撮る秒数（決めの段階の間だけ）
        std::vector<float> shatterShots; ///< 割れ始めてから撮る秒数
        size_t nextStrike = 0; ///< 次に撮る決めの段階の時刻の番号
        size_t nextShatter = 0; ///< 次に撮る割れ始めてからの時刻の番号
        int frames = 0; ///< 演出を始めてからのフレーム数
        int shatterFrame = -1; ///< 割れ始めたフレーム（まだなら-1）
        int shotCount = 0; ///< 保存した画面の数（ファイル名の番号）
    };
    /** @brief clearShowcaseの画面を1枚保存するよう頼む（名前は倒し方と番号と場面） */
    static void RequestShowcaseShot(engine::ScreenCapture& capture, const char* moment);
    static inline ClearShowcase sClearShowcase; ///< clearShowcaseの段取り（シーンと手順の両方から使う）
};

} // namespace engine::game
