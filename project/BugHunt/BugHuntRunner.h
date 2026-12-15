/** @file BugHuntRunner.h
 * @brief ゲームの起動と中断、並列実行の制御
 */
#pragma once
#include "BugHuntOptions.h"
#include "BugHuntReport.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <atomic>
#include <mutex>

namespace bugHunt {
/** @brief 設定に沿ってゲームの起動と再生を進める */
class BugHuntRunner {
public:
    /** @brief 起動直後の窓と実行に使う設定、報告先を受け取る */
    BugHuntRunner(HWND consoleWindow, const BugHuntOptions& options, BugHuntReport& report);
    /** @brief 再生または一連のバグ探しを実行して終了コードを返す */
    int Run();

private:
    /** @brief ゲームに中断操作を知らせる */
    bool PollStop();
    /** @brief ゲームを起動する時の引数を、設定と回ごとの決め事から作る */
    std::wstring BuildCommandLine(bool realtime, bool all, const std::wstring& replayPath, uint32_t seed,
        const std::wstring& agent, const std::string& runLabel, int speed) const;
    /** @brief ゲームを起動し終わるか固まるまで待つ */
    GameExit RunGame(bool realtime, bool all, const std::wstring& replayPath, uint32_t seed,
        const std::wstring& agent, const std::string& runLabel, int speed);
    /** @brief ゲームを一回実行して結果を読む */
    RunResult RunOnce(bool realtime, bool all, const std::wstring& replayPath, uint32_t seed,
        const std::wstring& agent = {}, const std::string& runLabel = {}, int speed = kDefaultSpeed);
    /** @brief 渡された再生ファイルの動きを1回見せ終了コードを返す */
    int RunReplay();
    /** @brief 回し始める前に回数と速さ・起動先・速さの変え方を表示する */
    void PrintStartBanner() const;
    /** @brief 不具合が見つかった最初の回をその場で再生して見るか聞く */
    void OfferReplay(const std::vector<RunResult>& results);
    /** @brief 各回を列に割り当てて実行して中断したかを返す */
    bool RunJobs(std::vector<RunResult>& results, const std::filesystem::path& experimentDirectory);

    /**
     * @brief コンソールの割り込みを受けて中断を予約する
     * @note Windowsが別のスレッドから呼ぶ関数なのでthisを受け取れず、印はstaticにしている
     */
    static BOOL WINAPI HandleConsoleControl(DWORD type);

    static std::atomic<bool> sStopRequested; ///< コンソールで中断を受け付けたか
    HWND consoleWindow_; ///< ゲームが速さのキーを受け付ける起動時の窓
    const BugHuntOptions& options_; ///< 全回の起動設定
    BugHuntReport& report_; ///< 結果を出力する報告先
    std::mutex consoleMutex_; ///< 同時に回すスレッドがコンソールの入力を1つずつ読むための鍵
    HANDLE stopEvent_ = nullptr; ///< 全回に中断を知らせるイベント
    std::string sessionTag_; ///< この起動役の1回の起動だけの印（結果のファイル名に入れて、前に起動した時の物と見分ける）
    std::atomic<int> runSerial_ { 0 }; ///< この起動の中で回した回の通し番号（同時に回すスレッドから数えるのでatomic）
};
} // namespace bugHunt
