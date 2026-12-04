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

namespace bugHunt {
/** @brief 設定に沿ってゲームの起動と再生を進める */
class BugHuntRunner {
public:
    /** @brief 起動直後の窓と実行に使う設定、報告先を受け取る */
    BugHuntRunner(HWND consoleWindow, const BugHuntOptions& options, BugHuntReport& report);
    /** @brief 再生または一連のバグ探しを実行し、終了コードを返す */
    int Run();

private:
    /** @brief ゲームに中断操作を知らせる */
    bool PollStop();
    /** @brief ゲームを起動し、終了まで待つ */
    bool RunGame(bool realtime, bool all, const std::wstring& replayPath, uint32_t seed,
        const std::wstring& agent, const std::string& runLabel, int speed, DWORD& exitCode);
    /** @brief ゲームを一回実行し、結果を読む */
    RunResult RunOnce(bool realtime, bool all, const std::wstring& replayPath, uint32_t seed,
        const std::wstring& agent = {}, const std::string& runLabel = {}, int speed = kDefaultSpeed);
    /** @brief 渡された再生ファイルの動きを1回見せ終了コードを返す */
    int RunReplay();
    /** @brief 回し始める前に回数と速さ・起動先・速さの変え方を表示する */
    void PrintStartBanner() const;
    /** @brief 不具合が見つかった最初の回をその場で再生して見るか聞く */
    void OfferReplay(const std::vector<RunResult>& results);
    /** @brief 各回を列に割り当てて実行し、中断したかを返す */
    bool RunJobs(std::vector<RunResult>& results, const std::filesystem::path& experimentDirectory);

    /**
     * @brief コンソールの割り込みを受けて中断を予約する
     * @note Windows が別のスレッドから呼ぶ関数なので this を受け取れず、印は static にしている
     */
    static BOOL WINAPI HandleConsoleControl(DWORD type);

    static std::atomic<bool> sStopRequested; ///< コンソールで中断を受け付けたか
    HWND consoleWindow_; ///< ゲームが速さのキーを受け付ける起動時の窓
    const BugHuntOptions& options_; ///< 全回の起動設定
    BugHuntReport& report_; ///< 結果を出力する報告先
    HANDLE stopEvent_ = nullptr; ///< 全回に中断を知らせるイベント
};
} // namespace bugHunt
