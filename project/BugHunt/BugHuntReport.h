/** @file BugHuntReport.h
 * @brief 各回の報告と全回の集計
 */
#pragma once
#include "BugHuntOptions.h"
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace bugHunt {

inline constexpr int kNoIssues = 0; ///< 問題が無い時の件数

/** @brief 1回分の結果 */
struct RunResult {
    bool passed = false; ///< 最後まで回り落ちなかったか
    bool interrupted = false; ///< 中断の報告が残ったか
    int issueCount{}; ///< 見つけた不具合の件数
    bool fullScope = false; ///< 変えた所だけでなく全部を回したか
    bool alone = false; ///< ほかの回と同時に回さなかったか（同時だと重さが比べられない）
    std::filesystem::path report; ///< 結果のファイル（書かれなかった時は空）
    std::filesystem::path perf; ///< 重さの記録のファイル（書かれなかった時は空）
    std::vector<std::string> issues; ///< 見つけた不具合（種類と相手）
};

/** @brief 起動したゲームがどう終わったか */
struct GameExit {
    bool launched = false; ///< 起動できたか
    unsigned long launchError = 0; ///< 起動できなかった時のエラーの番号
    unsigned long exitCode = 0; ///< 終了コード
    unsigned long processId = 0; ///< プロセスの番号
    std::filesystem::file_time_type startedAt {}; ///< 起動した時刻（前に落ちた時の報告を今回の物と取り違えないため）
    std::string hangReason; ///< 固まったとみなして止めた理由（止めていなければ空）
    std::string hangPlace; ///< 固まる前に最後にいた所
    std::filesystem::path hangDump; ///< 固まった時の様子のファイル（書けなければ空）
};

/** @brief ゲームが書いた報告を読み、回ごとの結果と合計を出す */
class BugHuntReport {
public:
    /** @brief 終了したゲームの結果を読み、まとめて表示する */
    RunResult ReadRun(const std::filesystem::path& gameExe, const std::filesystem::path& projectDirectory,
        const std::string& displayLabel, const std::string& fileLabel, const GameExit& exit);
    /** @brief 各回を集計して記録を更新して全体の終了コードを返す */
    int Summarize(const std::vector<RunResult>& results, const std::filesystem::path& experimentDirectory,
        const BugHuntOptions& options, bool interrupted) const;
    /** @brief 前に残った次の記録を消す（回し始める前に呼び、最後に残っている物は今回書かれた物だと分かるようにする） */
    static void ClearNextState(const std::filesystem::path& projectDirectory);
    /** @brief 結果に書かれた再生ファイルの場所を読む */
    static std::string FindReplayPath(const std::filesystem::path& reportPath);

private:
    std::mutex outputMutex_; ///< 並列実行時の表示を一回分ずつにまとめる鍵
};
} // namespace bugHunt
