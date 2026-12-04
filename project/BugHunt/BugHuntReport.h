/** @file BugHuntReport.h
 * @brief 各回の報告と全回の集計
 */
#pragma once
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
    std::filesystem::path report; ///< 結果のファイル（書かれなかった時は空）
};

/** @brief ゲームが書いた報告を読み、回ごとの結果と合計を出す */
class BugHuntReport {
public:
    /** @brief 終了したゲームの結果を読み、まとめて表示する */
    RunResult ReadRun(const std::filesystem::path& gameExe, const std::filesystem::path& projectDirectory,
        const std::filesystem::file_time_type& startTime, const std::string& runLabel, bool launched, unsigned long exitCode);
    /** @brief 各回を集計して記録を更新し、全体の終了コードを返す */
    int Summarize(const std::vector<RunResult>& results, const std::filesystem::path& experimentDirectory,
        const std::filesystem::path& projectDirectory, const std::filesystem::file_time_type& startTime, bool interrupted) const;
    /** @brief 結果に書かれた再生ファイルの場所を読む */
    static std::string FindReplayPath(const std::filesystem::path& reportPath);

private:
    std::mutex outputMutex_; ///< 並列実行時の表示を一回分ずつにまとめる鍵
};
} // namespace bugHunt
