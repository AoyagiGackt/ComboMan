/** @file BugHuntReport.cpp
 * @brief 結果のファイルを読み、各回の表示と記録の更新を行う
 */
#include "BugHuntReport.h"
#include "BugHuntHistory.h"
#include "TestReport.h"
#include <Windows.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>

namespace bugHunt {
namespace {
namespace fs = std::filesystem;
using engine::tests::testReport::Print;
constexpr const char* kReplayLinePrefix = "再生ファイル: "; // 結果のファイルの再生ファイルの場所の行の頭
constexpr const char* kReplayLineEnd = "（"; // 再生ファイルの場所の行で、場所の後ろに続く説明の始まり
constexpr const char* kReportDirectory = "smoke_test";
constexpr const char* kReportPrefix = "result_";
constexpr const char* kReportExtension = ".txt";
constexpr const char* kPerfPrefix = "perf_"; // 重さの記録の名前の頭
constexpr const char* kPerfExtension = ".json";
constexpr const char* kHangPrefix = "hang_"; // 固まった時の記録の名前の頭
constexpr const char* kFullScopeLine = "回した所: 全部"; // 変えた所だけでなく全部を回した時の行の頭
constexpr const char* kSectionPrefix = "--- "; // 結果のファイルの見出しの行の頭
constexpr const char* kIssueCountStart = "（"; // おかしな所の行で相手の名前の後ろに続く回数の始まり
constexpr const char* kRunScopePrefix = "回した所:"; // 結果のファイルのどこを回したかの行の頭
constexpr const char* kStateFile = "bug_hunt_state.json"; // 前回の記録（ゲームがこれと比べて回す所を決める）
constexpr const char* kNextStateFile = "bug_hunt_state_next.json"; // ゲームが最後まで回った時に書く今回の様子
constexpr const char* kScopeLineFormat = "%s\n"; // 回した所の行をそのまま出す書式
constexpr const char* kStateUpdatedMessage = "次からはここから変えた所だけを回します\n";
constexpr const char* kStateFailedMessage = "記録を更新できませんでした\n";
constexpr const char* kStateRetainedMessage = "止まった回があったので記録は前のまま（次も同じ所を回します）\n";
constexpr const char* kIssueSectionHeader = "--- 見つけたおかしな所";
constexpr const char* kStepSectionHeader = "--- 手順の記録";
constexpr const char* kCrashDirectory = "crash";
constexpr size_t kLineStart = 0;
constexpr int kUnreadableReport = -1;
constexpr int kEqual = 0;

/**
 * @brief 報告のフォルダにあるファイルのうち名前の末尾がこの回の印の物（無ければ空）
 * @param prefix 名前の頭（結果か重さの記録か）
 * @param extension 拡張子
 * @param runLabel この回の印（名前の後ろにこの印が付いたファイルだけを見る、起動ごとに違う印なので前の起動の物は拾わない）
 */
fs::path FindNewestReport(const fs::path& projectDirectory, const char* prefix, const char* extension, const std::string& runLabel) {
    const fs::path directory = projectDirectory / kReportDirectory;
    std::error_code error;
    if (!fs::exists(directory, error)) {
        return fs::path();
    }
    fs::path newest;
    fs::file_time_type newestTime = fs::file_time_type::min();
    for (const fs::directory_entry& entry : fs::directory_iterator(directory, error)) {
        const std::string name = entry.path().filename().string();
        if (!entry.is_regular_file() || name.rfind(prefix, kLineStart) != kLineStart) {
            continue;
        }
        const std::string labelEnd = "_" + runLabel + extension;
        if (runLabel.empty() || (name.size() < labelEnd.size() || name.compare(name.size() - labelEnd.size(), labelEnd.size(), labelEnd) != kEqual)) {
            continue;
        }
        const fs::file_time_type written = entry.last_write_time(error);
        if (written > newestTime) {
            newestTime = written;
            newest = entry.path();
        }
    }
    return newest;
}

/**
 * @brief 起動したゲームが落ちた時の報告を探してその場所を返す（無ければ空）
 * @note 同時に回した別の回の物は名前の末尾のプロセスの番号で除き、番号が使い回された前の回の物は書かれた時刻で除く
 */
fs::path FindNewCrashReport(const fs::path& projectDirectory, const GameExit& exit) {
    const fs::path directory = projectDirectory / kCrashDirectory;
    std::error_code error;
    if (!fs::exists(directory, error)) {
        return fs::path();
    }
    // 状況の記録（.txt）とダンプ（.dmp）は同じ名前なので、拡張子を除いた名前の末尾で見る
    const std::string processEnd = "_p" + std::to_string(exit.processId);
    for (const fs::directory_entry& entry : fs::directory_iterator(directory, error)) {
        const std::string name = entry.path().stem().string();
        if (entry.is_regular_file() && entry.last_write_time(error) >= exit.startedAt && name.size() >= processEnd.size()
            && name.compare(name.size() - processEnd.size(), processEnd.size(), processEnd) == kEqual) {
            return entry.path();
        }
    }
    return fs::path();
}

/** @brief おかしな所の行から回ごとに変わる回数とフレームを除く（前の回と比べる時の名前にする） */
std::string IssueName(const std::string& line) {
    return line.substr(kLineStart, line.rfind(kIssueCountStart));
}

/** @brief 結果ファイルを読み見つけた不具合と最初の数行を出す（見つけた件数を返し中身をresultに足す、読めなければ-1） */
int PrintReport(const fs::path& reportPath, RunResult& result) {
    std::ifstream file(reportPath);
    if (!file) {
        return kUnreadableReport;
    }
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) {
        lines.push_back(line);
    }
    int issueCount = kNoIssues;
    bool inIssues = false;
    Print("\n==== バグ探しの結果 ====\n");
    // 実行範囲は結果ファイルのどこにあっても表示する
    for (const std::string& line : lines) {
        if (line.rfind(kRunScopePrefix, kLineStart) == kLineStart) {
            Print(kScopeLineFormat, line.c_str());
            result.fullScope = line.rfind(kFullScopeLine, kLineStart) == kLineStart;
        }
    }
    for (const std::string& line : lines) {
        if (line.rfind(kRunScopePrefix, kLineStart) == kLineStart) {
            continue;
        }
        if (line.rfind(kIssueSectionHeader, kLineStart) == kLineStart) {
            inIssues = true;
            Print("\n[見つけたおかしな所]\n");
            continue;
        }
        if (line.rfind(kStepSectionHeader, kLineStart) == kLineStart) {
            break;
        }
        // おかしな所の後ろに続くほかのまとめの行を1件と数えないようにする
        if (line.rfind(kSectionPrefix, kLineStart) == kLineStart) {
            inIssues = false;
        }
        if (inIssues) {
            // 1件は[種類]の行で始まり、続く字下げの行に様子とその時の手順が書いてある
            if (!line.empty() && line.front() == '[') {
                ++issueCount;
                result.issues.push_back(IssueName(line));
            }
            Print("%s\n", line.c_str());
        } else {
            Print("%s\n", line.c_str());
        }
    }
    Print("\n結果のファイル: %s\n", ToUtf8(reportPath).c_str());
    return issueCount;
}

/** @brief 固まって止めた時の最後の場所を表示しファイルにも残す */
void ReportHang(const fs::path& projectDirectory, const std::string& fileLabel, const GameExit& exit) {
    const std::string place = exit.hangPlace.empty() ? std::string("（まだ自動テストが始まっていない）") : exit.hangPlace;
    Print("\nゲームが固まったので止めました（%s）\n", exit.hangReason.c_str());
    Print("最後にいた所: %s\n", place.c_str());
    if (!exit.hangDump.empty()) {
        Print("固まった時の様子: %s（Visual Studio で開くと止まっている行が見られます）\n", ToUtf8(exit.hangDump).c_str());
    }
    const fs::path path = projectDirectory / kReportDirectory / (kHangPrefix + fileLabel + kReportExtension);
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    std::ofstream file(path);
    file << "固まったので止めた: " << exit.hangReason << "\n最後にいた所: " << place << "\n固まった時の様子: " << ToUtf8(exit.hangDump) << '\n';
    Print("記録: %s\n", ToUtf8(path).c_str());
}

/** @brief 全回終了後に今回の記録を反映する */
void UpdateState(const fs::path& projectDirectory, bool allPassed) {
    const fs::path directory = projectDirectory / kReportDirectory;
    const fs::path next = directory / kNextStateFile;
    const fs::path state = directory / kStateFile;
    std::error_code error;
    if (!allPassed) {
        Print(kStateRetainedMessage);
        return;
    }
    // 回し始める前に消してあるので、残っていれば今回書かれた物
    if (!fs::exists(next, error)) {
        return;
    }
    fs::rename(next, state, error);
    if (error) {
        error.clear();
        fs::copy_file(next, state, fs::copy_options::overwrite_existing, error);
    }
    if (error) {
        Print(kStateFailedMessage);
    } else {
        Print(kStateUpdatedMessage);
    }
}

}

/** @brief 前に残った次の記録を消す */
void BugHuntReport::ClearNextState(const fs::path& projectDirectory) {
    std::error_code error;
    fs::remove(projectDirectory / kReportDirectory / kNextStateFile, error);
}

/** @brief 結果のファイルに書かれた再生ファイルの場所（書かれていなければ空） */
std::string BugHuntReport::FindReplayPath(const fs::path& reportPath) {
    std::ifstream file(reportPath);
    for (std::string line; std::getline(file, line);) {
        if (line.rfind(kReplayLinePrefix, kLineStart) != kLineStart) {
            continue;
        }
        // 場所の後ろに続く説明を除く
        const std::string rest = line.substr(std::strlen(kReplayLinePrefix));
        return rest.substr(kLineStart, rest.find(kReplayLineEnd));
    }
    return std::string();
}

/**
 * @brief 終えたゲームが書いた結果とクラッシュの報告を読み、1回分として表示する
 * @note 同時に回す時は複数のスレッドから呼ばれるので表示はoutputMutex_で1回分ずつまとめる
 */
RunResult BugHuntReport::ReadRun(const fs::path& gameExe, const fs::path& projectDirectory,
    const std::string& displayLabel, const std::string& fileLabel, const GameExit& exit) {
    RunResult result;
    result.alone = displayLabel.empty();
    // 同時に回した回の結果は、1回分ずつまとめて出す
    const std::lock_guard<std::mutex> outputLock(outputMutex_);
    if (!displayLabel.empty()) {
        Print("\n######## %s の結果 ########\n", displayLabel.c_str());
    }
    if (!exit.launched) {
        Print("%s を起動できませんでした（エラー %lu）\n", ToUtf8(gameExe.filename()).c_str(), exit.launchError);
        return result;
    }

    if (!exit.hangReason.empty()) {
        ReportHang(projectDirectory, fileLabel, exit);
        result.issues.push_back("[固まった] " + exit.hangPlace);
        result.issueCount = static_cast<int>(result.issues.size());
        return result;
    }

    result.report = FindNewestReport(projectDirectory, kReportPrefix, kReportExtension, fileLabel);
    result.perf = FindNewestReport(projectDirectory, kPerfPrefix, kPerfExtension, fileLabel);
    const fs::path crashReport = FindNewCrashReport(projectDirectory, exit);
    if (!crashReport.empty()) {
        Print("\nゲームが落ちました、落ちた時の報告: %s\n", ToUtf8(crashReport).c_str());
    }
    if (result.report.empty()) {
        Print("\n結果のファイルが書かれていません（途中で落ちたか閉じられました、終了コード %lu）\n", exit.exitCode);
        return result;
    }
    result.issueCount = (std::max)(kNoIssues, PrintReport(result.report, result));
    std::ifstream firstLine(result.report);
    std::string verdict;
    std::getline(firstLine, verdict);
    result.passed = verdict == "成功" && crashReport.empty();
    result.interrupted = verdict == "中断";
    if (result.interrupted) {
        Print("\nこの回を中断しました\n");
    } else if (!result.passed) {
        Print("\n途中で止まりました（上の「理由」を見てください）\n");
    } else if (result.issueCount > kNoIssues) {
        Print("\n最後まで回りました、おかしな所が %d 件見つかりました\n", result.issueCount);
    } else {
        Print("\n最後まで回りました、おかしな所は見つかりませんでした\n");
    }
    return result;
}

/**
 * @brief 全回の結果を合計して表示し次に変わった所だけを回すための記録を更新する
 * @note 中断した時は全部通った扱いにしない、回していない所まで済んだことになり次の回で飛ばされるのを避けるため
 */
int BugHuntReport::Summarize(const std::vector<RunResult>& results, const fs::path& experimentDirectory,
    const BugHuntOptions& options, bool interrupted) const {
    const fs::path& projectDirectory = options.projectDirectory;
    // 回ごとの結果と合計（1回だけの時は上の結果がそのまま全部なので出さない）
    int totalIssues{};
    bool allPassed = true;
    bool fullScope = !results.empty();
    std::set<std::string> foundIssues;
    std::vector<fs::path> perfFiles;
    for (const RunResult& result : results) {
        totalIssues += result.issueCount;
        allPassed = allPassed && result.passed;
        fullScope = fullScope && result.fullScope;
        foundIssues.insert(result.issues.begin(), result.issues.end());
        // 同時に回すと互いに重くなるので1回ずつ回した時だけ重さを比べる
        if (result.alone && !result.perf.empty()) {
            perfFiles.push_back(result.perf);
        }
    }
    if (results.size() > kFirstRun) {
        Print("\n==== %zu 回のまとめ ====\n", results.size());
        for (size_t i{}; i < results.size(); ++i) {
            const RunResult& result = results[i];
            Print("%zu 回目: %s・おかしな所 %d 件  %s\n", i + kFirstRun, result.passed ? "最後まで回った" : (result.interrupted ? "中断" : "途中で止まった"),
                result.issueCount, result.report.empty() ? "（結果のファイル無し）" : ToUtf8(result.report).c_str());
        }
        Print("合計: おかしな所 %d 件\n", totalIssues);
    }
    CompareIssueHistory(projectDirectory, foundIssues, allPassed && fullScope && !interrupted);
    ComparePerfHistory(projectDirectory, options.gameExe, perfFiles);
    Print("比べる記録: %s\n", experimentDirectory.empty() ? "保存先を取得できませんでした" : ToUtf8(experimentDirectory / "runs.csv").c_str());
    UpdateState(projectDirectory, allPassed && !interrupted);
    if (interrupted) {
        Print("バグ探しを途中で止めました\n");
        return kExitInterrupted;
    }
    if (!allPassed) {
        return kExitFailed;
    }
    return totalIssues > kNoIssues ? kExitIssuesFound : kExitPassed;
}
} // namespace bugHunt
