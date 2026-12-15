/**
 * @file SmokeTestRunner.h
 * @brief 自動テストプレイ（--smoke-testで起動すると、手順の表のとおりにゲームを自分で遊び、落ちる・止まる所を見つける）
 *       操作はInput::InjectKeyで本物のキーと同じ経路から流すので、ゲーム側のコードはテスト用に変えなくてよい
 *       ゲーム側は遊んでいる間に不具合を見つけたらReportIssueで知らせる（止めずに記録だけして先へ進む）
 *       結果はsmoke_testフォルダに書き出す、途中で落ちた場合はCrashHandlerの報告に、どの手順の途中だったかが残る
 *       --bug-huntの時は、前回の記録（BugHuntChanges）から変えたステージだけを遊び、変えた配置物の近くへ移って試す（--allなら全部遊ぶ）
 *       自動テストの間は本物の入力を切り（--allow-inputで使える）、乱数の種もすべて1つの種から作るので、同じ表と種で回すと同じ動きになる
 *       不具合が見つかったらsmoke_test/replay_～.jsonに再生ファイルを書き、--replay <ファイル>で同じ動きをもう一度見られる
 *       （見つけた所の少し手前までは速回しで進め、そこからふつうの速さで見せる）
 */
#pragma once
#include "BugHuntChanges.h"
#include "SmokeTestHeartbeat.h"
#include "SmokeTestMonitors.h"
#include "SmokeTestPerf.h"
#include "SmokeTestScreenAudit.h"
#include "SmokeTestReplay.h"
#include "SmokeTestGame.h"
#include "PlaytestAgent.h"
#include "json.hpp"
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <ostream>
#include <thread>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace engine {
class DirectXCommon;
class Input;
}

namespace engine {

/** @brief 自動テストプレイの進行役 */
class SmokeTestRunner {
public:
    /**
     * @brief コマンド引数に--smoke-testか--bug-huntがあれば手順を読み込んで始める
     * @return 自動テストを始めたらtrue
     */
    bool StartIfRequested(engine::Input* input, engine::DirectXCommon* dxCommon, SmokeTestGame& game);
    /**
     * @brief 自動テストで起動していれば、乱数の元の種を決める（乱数を作る物より先、起動の最初に呼ぶ）
     * @note 種は 再生ファイル → 手順の表のseed → その場で決めた種 の順に決める、決めた種は報告と再生ファイルに残る
     */
    static void ApplySeedFromCommandLine(const SmokeTestGame& game);
    /** @brief ゲームを1回進める前に呼ぶ（1回の更新の重さを測る） */
    void BeginUpdate() {
        monitors_.BeginUpdate();
    }
    /** @brief 起動引数か再生の進み具合に応じてふつうの速さで見せるか */
    bool WantsRealtime() const {
        return realtimeRequested_ || replayRealtime_;
    }

    /** @brief 実行中のバグ探しに数値を記録する */
    static void SetExperimentMetric(const std::string& name, double value);

    /** @brief 自動テスト中か */
    bool IsRunning() const {
        return running_;
    }
    /** @brief 自動テストプレイで起動しているか（シーンが、自動テストの時だけ効く近道のキーを受けるかを決める） */
    static bool IsActive() {
        return sActive;
    }
    /** @brief 1回描くごとに進める回数の上限（上げすぎると画面がほとんど動かず様子が見えない） */
    static constexpr int kMaxUpdatesPerDraw = 64;
    /** @brief 1回描くごとにゲームを何回進めるか（手順の表のspeed、速回しにしない時と重さを測る間は1） */
    int GetUpdatesPerDraw() const {
        return running_ && !finished_ && !WantsRealtime() && !perf_.IsMeasuring() ? updatesPerDraw_ : 1;
    }
    /** @brief 今の手順が、先へ進む操作をしているか（進めない所を監視する目安、手順のexpectProgress） */
    static bool IsExpectingProgress() {
        return sExpectProgress;
    }
    /** @brief 手順がプレイヤーを離れた所へ移した回数（監視が、移す前と後の位置を比べて壁抜けと間違えないように使う） */
    static uint32_t TeleportCount() {
        return sTeleportCount;
    }
    /** @brief ゲーム側がプレイヤーを離れた所へ移した事を知らせる（監視が壁抜けと間違えないように） */
    static void NoteTeleport() {
        ++sTeleportCount;
    }
    /** @brief 今の更新を重い更新と固まりかけの監視から外す（ゲーム側の監視が素材を読み込んで調べた更新など、自動テスト自身の重さを報告しないように） */
    static void ExcludeCurrentUpdateFromTiming() {
        sSkipFrameHitch = true;
        if (sMonitors != nullptr) {
            sMonitors->SkipCurrentUpdate();
        }
    }

    /**
     * @brief 遊んでいる間に見つけた不具合を記録する（同じ種類と相手は1件にまとめて回数を数える）
     * @param kind 種類（例: 扉の条件・敵の位置）
     * @param subject 相手（敵の名前など、同じ種類でも相手が違えば別の件にする）
     * @param detail 詳しい様子（最初に見つけた時のものを残す）
     * @note 自動テストプレイでない時は何もしない
     */
    static void ReportIssue(const std::string& kind, const std::string& subject, const std::string& detail);

    /**
     * @brief 手順を1フレーム進める（シーンの更新の後、毎フレーム呼ぶ、押したキーは次のフレームの入力から効く）
     * @return 自動テストを終えてゲームを閉じてよければtrue
     */
    bool Update();

    /** @brief randomの手順を1フレーム進める（終わったらtrue） */
    bool UpdateRandom(const SmokeTestStep& step);
    /** @brief ランダム探索の途中の状態を消す（次のmonkeyが最初から始まるように） */
    void ResetMonkeyState();
    /** @brief 残りの手順を飛ばして成功として終える（変えた所を全部回り終えた時） */
    void FinishEarly(const std::string& reason);
    /** @brief 今の画面がsceneで、切り替えも落ち着いているか */
    bool IsSettledOn(const std::string& scene) const;
    /** @brief 押したことにしているキーを全部離す */
    void ReleaseKeys();
    /** @brief 失敗として記録して終える */
    void Fail(const std::string& reason);
    /** @brief ランダム探索の入力を1フレーム進める（長さは呼び出し元の手順が数える） */
    void AdvanceMonkey(const SmokeTestStep& step);
    /** @brief 指定したキーを押すか離す */
    void InjectKey(uint8_t key, bool pressed);
    /** @brief 指定した画面を描き終えて文字のはみ出しを調べるよう頼み、調べ終わっていたらtrueを返す（ゲーム側の手順が、メニューを1つ選ぶごとに呼ぶ） */
    bool AuditLayout(const std::string& page) {
        return screenAudit_.AuditLayout(page);
    }
    /** @brief 1フレームを描き終えた後に呼ぶ（頼まれた画面の文字のはみ出しを調べ、重さを測る） */
    void OnDrawn() {
        screenAudit_.OnDrawn();
        perf_.Sample();
        // 終了の確認を出してゲームを止めている間も固まっていないことを起動役へ知らせる
        heartbeat_.Beat();
    }
    /** @brief 手順の開始からのフレーム数 */
    int GetStepFrame() const {
        return stepFrame_;
    }
    /** @brief 全体のフレーム数 */
    uint64_t GetTotalFrames() const {
        return totalFrames_;
    }
    /** @brief 報告の記録を足す */
    void AddLog(const std::string& line) {
        log_.push_back(line);
    }
    /** @brief 手順と同じ乱数を使う */
    std::mt19937& GetRandom() {
        return rng_;
    }
    /** @brief 変更の記録を参照する */
    const BugHuntChanges& GetChanges() const {
        return changes_;
    }
    /** @brief ステージに入るための切り替えを覚える */
    void MarkStageEntry() {
        pendingStageEntry_ = true;
        inStage_ = false;
    }
    /** @brief ステージの手順を飛ばすかを決める */
    void SetSkippingStage(bool skip) {
        skippingStage_ = skip;
        if (skip) {
            pendingStageEntry_ = false;
            inStage_ = false;
        }
    }

    /** @brief 終了要求があれば実行中のバグ探しを中断して報告する */
    static void InterruptActiveBugHunt(const std::string& reason);

private:
    /** @brief 成功と失敗と中断を報告で区別する */
    enum class Outcome { kPassed, kFailed, kInterrupted };
    /** @brief 終了前に報告を書くバグ探しの実行先 */
    static inline SmokeTestRunner* sActiveBugHunt = nullptr;
    void* stopEvent_ = nullptr; ///< 起動役から中断を受け取るイベント
    /** @brief ランダム探索の技1つ（手順の表のmonkeyMovesの1要素） */
    struct MonkeyMove {
        std::string name; ///< 技の名前（報告と網羅に出す）
        float weight = 1.0f; ///< 選ばれやすさ
        std::vector<std::vector<uint8_t>> sequence; ///< 順に押すキーの組（1つの組の中は同時押し）
        int downFrames = 1; ///< 1つの組を押しておくフレーム数
        int gapFrames = 1; ///< 組と組の間に離しておくフレーム数
    };

    /** @brief 見つけた不具合1件 */
    struct Issue {
        std::string kind; ///< 種類
        std::string subject; ///< 相手
        std::string detail; ///< 最初に見つけた時の様子
        std::string context; ///< 見つけた時の手順と画面
        uint64_t firstFrame = 0; ///< 最初に見つけたフレーム
        int count = 0; ///< 見つけた回数
        std::string screenshot; ///< 見つけた時の画面を保存した場所（保存しなかったら空）
    };

    /** @brief 手順の表の場所をコマンド引数から決める */
    static std::string ScriptPathFromCommandLine(const std::wstring& commandLine, const SmokeTestConfig& config);
    /** @brief キーの名前の配列を、押せるキーの番号へ直す（Escなど押せないキーは飛ばす） */
    static std::vector<uint8_t> ParseKeys(const nlohmann::json& names);
    /** @brief JSONの手順の配列を、繰り返しを展開しながらsteps_へ積む */
    void AppendSteps(const nlohmann::json& steps, int depth);
    /** @brief 今の手順を待つ上限を超えていたら失敗にする */
    void FailIfTimedOut(const SmokeTestStep& step);
    /** @brief 画面の切り替わりを待つ手順を1フレーム進める（待つ手順でなければ何も返さない） */
    std::optional<bool> UpdateWaitStep(const SmokeTestStep& step);
    /** @brief 決まったキーを押す手順を1フレーム進める（キーを押す手順でなければ何も返さない） */
    std::optional<bool> UpdateKeyStep(const SmokeTestStep& step);
    /** @brief 再生ファイルか手順の表から手順を読んでscriptに入れる、replayPath_とscriptPath_を決め、読めなければfalseを返す */
    bool LoadScript(const std::wstring& commandLine, nlohmann::json& script);
    /** @brief AIの学び方をscriptに書き込んでから表を覚え、速さの窓と種とバグ探しの状態を決める */
    void ApplyScriptOptions(const std::wstring& commandLine, nlohmann::json& script);
    /** @brief 手順の表と前に選んだ速さと起動引数から始める速さを決め、題名に出す */
    void ApplyStartSpeed(const std::wstring& commandLine, const nlohmann::json& script);
    /** @brief 回す所と技の表と手順をsteps_に用意して本物の入力と再生の進め方を決める */
    void PrepareSteps(const std::wstring& commandLine, const nlohmann::json& script);
    /** @brief 印とrunTag_を決めて監視と画面の見た目の監視と生存の知らせを始める、steps_を用意した後に呼ぶ */
    void StartMonitors(const std::wstring& commandLine, const nlohmann::json& script);
    /** @brief 走っている印を立てて不具合の記録と手順の位置と切り替え回数を最初に戻す */
    void ResetRunState();
    /** @brief 再生の見せ所と始めた時の決め事と回す所を報告とログに書く */
    void LogRunStart();
    /** @brief バグ探しで起動役が名前を渡していれば中断イベントを開く、開けずに失敗として終えた時だけfalseを返す */
    bool OpenStopEvent(const std::wstring& commandLine);
    /** @brief 起動役の中断イベントかゲームの窓でのEscを見つけたらバグ探しを中断する、中断した時はtrueを返す */
    bool HandleInterruptRequest();
    /** @brief 画面の切り替え回数を見て落ち着くまでのフレーム数を数え直すか進める、今の切り替え回数を返す */
    uint32_t TrackSceneSwitch();
    /** @brief 更新の重さとプールと画面の見た目の監視を1フレーム進める、TrackSceneSwitchの後に呼ぶ */
    void TickMonitors();
    /** @brief 再生中は状態の指紋を記録と比べてずれを不具合として残す、再生でなければ指紋を記録する */
    void UpdateCheckpoint();
    /** @brief 待っていたステージが落ち着いたらステージの中にいる印とswitchCountを覚え、メモリの量を測る */
    void ConfirmStageEntry(uint32_t switchCount);
    /** @brief 今の手順を飛ばすか1フレーム進め、終わったら記録して次の手順へ移る、自動テストを終えたらtrueを返す */
    bool RunCurrentStep(uint32_t switchCount);
    /** @brief 今の手順を1フレーム進める（終わったらtrue） */
    bool UpdateStep(const SmokeTestStep& step);
    /** @brief 決まった場所で重さを測る手順を1フレーム進める（終わったらtrue） */
    bool UpdateMeasure(const SmokeTestStep& step);
    /** @brief monkeyの手順を1フレーム進める（終わったらtrue） */
    bool UpdateMonkey(const SmokeTestStep& step);
    /**
     * @brief 前回の記録と比べて、遊ぶステージと近くで試す配置物を決める（--bug-huntの時だけ）
     * @param commandLine コマンド引数（--allを見る）
     * @param importedSelection 再生の時は、再生ファイルに入れておいた選び方（それをそのまま使う）、ふだんはnullptr
     */
    void PrepareChanges(const std::wstring& commandLine, const nlohmann::json* importedSelection);
    /** @brief 前のフレームから実時間でかかりすぎていたら、固まりかけとして記録する */
    void CheckFrameHitch();
    /** @brief どの段階で時間がかかったかの文（前のフレームの更新・描画と、このフレームの始まりからの時間） */
    static std::string DescribeFramePhases();
    /** @brief 入ったステージから画面が変わっていたらtrue（sameStageの手順を飛ばす目安） */
    bool HasLeftStage() const;
    /**
     * @brief 今の時刻を入れた、報告のフォルダの中の場所を作る
     * @param prefix ファイル名の頭（resultやreplay）
     * @param extension 拡張子（点は付けない）
     */
    static std::string ReportPath(const char* prefix, const char* extension);
    /** @brief 再生の時に、記録した時に見つけた物がもう一度見つかったかを並べる */
    void WriteReplayComparison(std::ostream& report) const;
    /** @brief 検出した問題を見つけた順に並べる（sIssueMutexを取ってから呼ぶ） */
    static void WriteIssues(std::ostream& report);
    /** @brief 結果のファイルを書き出す */
    void WriteReport(Outcome outcome, const std::string& reason) const;
    /** @brief 報告に何を試したか（網羅）のまとめを書く */
    static void WriteCoverage(std::ostream& out);
    /** @brief 不具合があったか止まった時に、再生ファイルを書く（書いた場所を返す、書かなければ空） */
    std::string WriteReplay(bool passed, const std::string& reason) const;
    /** @brief 監視をやめて終わったことにする */
    void Finish();
    /** @brief 再生の時、見せたいフレームに近づいたらふつうの速さにして見せ終えたら終える（終えたらtrue） */
    bool UpdateReplay();
    /**
     * @brief PageUp / PageDown（テンキーの + / - でも可）で速回しの速さを上げ下げする
     * @note 速さは 等速 → x1 → x2 → x4 → x8 → x16の順、本物の入力を切っていても効く、再生で見せている間は等速のまま
     *       ゲームの窓か、--speed-windowで渡された起動役のコンソールが前に出ている時に読む
     *       選んだ速さはsmoke_test/test_speed.txtに覚え、次に始める時もその速さにする（再生の時は覚えない）
     */
    void UpdateSpeedKeys();
    /** @brief 前に速さのキーで選んだ速さがあれば、それで始める（再生と--realtimeの時は決まった速さのまま） */
    void ApplyRememberedSpeed();
    /** @brief 今の速さをウィンドウの題名に書き足す（題名の元の文は初めて呼んだ時に覚える） */
    void ShowSpeedInTitle();
    /** @brief 手順の表のmonkeyMovesを読む */
    void LoadMonkeyMoves(const nlohmann::json& moves);
    /** @brief monkeyで次の技を選ぶ（stepのmoveNamesに絞る） */
    void PickMonkeyMove(const SmokeTestStep& step);

    /** @brief AIの操作を選ぶ（ゲームから状態と報酬の元を集めてAIに渡す） */
    size_t ChooseAgentAction();
    /** @brief 手順にAIの区間があれば、AIの決め事と学んだ中身の場所を用意する */
    void ConfigureAgent();
    /** @brief 選んだ操作を一組ずつ入力する */
    bool UpdateAgent(const SmokeTestStep& step);
    /** @brief 比較用の記録を追記する */
    void WriteExperiment(const std::string& verdict) const;
    playtestAgent::PlaytestAgent agent_; ///< 自由に遊ぶ区間を任せるAI
    bool agentReplacesExploration_ = false; ///< 手順の表の自由に遊ぶ区間をAIに任せるか（--agentで起動した時）
    bool agentUsed_ = false; ///< この回でAIに任せた区間があったか
    uint32_t agentSwitchCount_ = 0; ///< AIが前に判断した時の画面の切り替え回数（変わったら新しいステージとみなす）
    std::string agentSnapshot_; ///< 始めた時の学んだ中身の写し（再生で同じ動きにするため、再生ファイルを書かなければ消す）
    std::vector<SmokeTestAgentAction> agentActions_; ///< 今の手順で選べる操作
    size_t agentChoice_ = 0; ///< 選んだ操作の番号
    size_t agentGroup_ = 0; ///< 入力中の組の番号
    std::vector<uint8_t> agentKeys_; ///< 押している組のキー
    uint64_t agentFrame_ = 0; ///< 今の組を入力した長さ
    std::chrono::steady_clock::time_point experimentStart_; ///< この回を始めた時刻
    double experimentSeconds_ = 0.0; ///< 報告を書き始める前までにかかった秒数
    std::map<std::string, double> experimentMetrics_; ///< この回に追加された値
    SmokeTestConfig config_; ///< 使用中の手順の場所とステージの画面名
    SmokeTestGame* game_ = nullptr; ///< ゲーム本体が所有する窓口
    engine::Input* input_ = nullptr;
    engine::DirectXCommon* dxCommon_ = nullptr; ///< 描画の基盤（監視と画面の保存に使う、借りもの）
    nlohmann::json script_; ///< 読んだ手順の表の中身（再生ファイルに入れる）
    SmokeTestReplay replay_; ///< 再生ファイルの読み書きと状態の指紋
    SmokeTestMonitors monitors_; ///< ゲームの中身とは別の監視
    SmokeTestPerf perf_; ///< 決まった場所での重さの計測
    SmokeTestHeartbeat heartbeat_; ///< 固まっていないことを起動役へ知らせる共有メモリ
    SmokeTestScreenAudit screenAudit_; ///< 画面の見た目（白飛び・文字の見づらさ）の監視
    std::string runTag_; ///< この回の印（始めた時刻、保存する画面のフォルダ名に使う）
    std::string replayPath_; ///< 読んだ再生ファイル（再生でなければ空）
    uint64_t replayTargetFrame_ = 0; ///< 再生で見せたいフレーム
    uint64_t replayLeadFrames_ = 0; ///< 見せたいフレームのどれだけ手前からふつうの速さにするか
    uint64_t replayAfterFrames_ = 0; ///< 見せたいフレームの後、どれだけ見せてから終えるか
    bool realtimeRequested_ = false; ///< ふつうの速さで進めるか（--realtimeで起動した時か、速さを一番下まで下げた時）
    std::wstring baseWindowTitle_; ///< 速さを書き足す前のウィンドウの題名
    void* launcherWindow_ = nullptr; ///< 速さのキーを読む起動役のコンソールの窓（--speed-window、無ければnullptr）
    bool speedUpHeld_ = false; ///< 速さを上げるキーが前の更新で押されていたか（押した瞬間だけ変えるため）
    bool speedDownHeld_ = false; ///< 速さを下げるキーが前の更新で押されていたか
    bool replayRealtime_ = false; ///< 再生でふつうの速さに切り替えたか
    bool replayReachedTarget_ = false; ///< 再生で見せたいフレームまで来たか
    std::vector<MonkeyMove> monkeyMoves_; ///< ランダム探索の技の表
    int monkeyMoveIndex_ = -1; ///< 今出している技（-1なら選び直す）
    size_t monkeySequenceIndex_ = 0; ///< 今の技の何組目を押しているか
    int monkeySequenceFrame_ = 0; ///< 今の組を押し始めてからのフレーム数
    uint8_t monkeyDirectionKey_ = 0; ///< ランダム探索で押し続けている左右のキー（0なら押していない）
    int monkeyDirectionFrames_ = 0; ///< 左右の向きを次に変えるまでのフレーム数
    std::vector<SmokeTestStep> steps_;
    std::vector<std::string> log_; ///< 報告に出す終えた手順の記録
    std::mt19937 rng_ { std::random_device {}() };
    uint32_t seed_ = 0; ///< ランダム操作の種（報告に残して同じ種でもう一度同じ動きを試せるようにする）
    std::string scriptPath_; ///< 読んだ手順の表
    size_t stepIndex_ = 0;
    int stepFrame_ = 0; ///< 今の手順を始めてからのフレーム数
    uint32_t switchCountAtStep_ = 0; ///< 今の手順を始めた時の画面の切り替え回数
    uint32_t lastSwitchCount_ = 0;
    int framesSinceSwitch_ = 0; ///< 最後に画面が切り替わってからのフレーム数（切り替え直後の不安定な間は待つ）
    int settleFrames_ = 0; ///< 画面が切り替わってから落ち着いたとみなすまでのフレーム数
    uint64_t totalFrames_ = 0;
    uint32_t stageSwitchCount_ = 0; ///< 手順で入ったステージが落ち着いた時の画面の切り替え回数
    bool inStage_ = false; ///< 手順で入ったステージがまだ続いているとみなせるか
    bool pendingStageEntry_ = false; ///< 手順で切り替えを頼み、ステージが落ち着くのを待っているか
    int updatesPerDraw_ = 1; ///< 1回描くごとにゲームを何回進めるか（手順の表のspeed、走っている間にPageUp / PageDownで変えられる）
    std::chrono::steady_clock::time_point lastUpdateTime_; ///< 前のフレームの実時間（固まりかけを監視する）
    bool hasLastUpdateTime_ = false;
    bool running_ = false;
    static inline bool sActive = false; ///< 自動テストプレイで起動しているか
    static inline bool sExpectProgress = false; ///< 今の手順が先へ進む操作をしているか
    static inline std::vector<Issue> sIssues; ///< 見つけた不具合
    static inline std::string sContext; ///< 今の手順と画面（記録に添える）
    static inline uint64_t sFrame = 0; ///< 今のフレーム（記録に添える）
    static inline std::mutex sIssueMutex; ///< 不具合の記録の鍵（デバッグレイヤーの知らせは描画を記録するスレッドから届くことがある）
    static inline SmokeTestMonitors* sMonitors = nullptr; ///< 初めて見つけた時に画面を保存する監視（動いている間だけ）
    static inline uint32_t sStartSeed = 0; ///< ApplySeedFromCommandLineで決めた元の種
    static inline std::string sRunLabel; ///< 結果のファイル名の後ろに付ける印（同時に回す時に、ほかの回と同じ名前にならないように）
    static inline std::thread::id sMainThread; ///< ゲームを進めているスレッド（画面の保存はここからだけ頼む）
    bool finished_ = false;
    bool bugHunt_ = false; ///< --bug-huntで起動したか（変えた所だけ遊ぶ仕組みを使う）
    BugHuntChanges changes_; ///< 前回の記録から変わった所
    bool skippingStage_ = false; ///< 変えていないステージを飛ばしている途中か（ステージの中の手順と、ステージに入るのを待つ手順を飛ばす）
    static inline uint32_t sTeleportCount = 0; ///< プレイヤーを離れた所へ移した回数
    static inline bool sSkipFrameHitch = false; ///< 次の固まりかけの判定を飛ばすか（自動テスト自身が重い処理をした更新）
};

} // namespace engine
