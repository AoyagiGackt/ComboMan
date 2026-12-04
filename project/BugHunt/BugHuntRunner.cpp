/** @file BugHuntRunner.cpp
 * @brief 通常実行と手法の比較、再生を制御する
 */
#include "BugHuntRunner.h"
#include "CompareRuns.h"
#include "TestReport.h"
#include "../Engine/core/h/AutoTest/SmokeTestExperimentLog.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <thread>
#include <utility>

namespace bugHunt {
namespace {
namespace fs = std::filesystem;
using engine::tests::testReport::Print;
constexpr const wchar_t* kBugHuntFlag = L"--bug-hunt";
constexpr const wchar_t* kSpeedWindowFlag = L"--speed-window"; // ゲームに速さのキーを読ませるこの画面の窓（続けて窓の番号を書く）
constexpr const wchar_t* kSpeedFlag = L"--update-speed"; // ゲームの速回しの速さ（1回描くごとに何回進めるか）
constexpr int kFastestSpeed = 64; // 同時に回す時と比べる時の速さ（ゲーム側の上限と同じ）
constexpr uint32_t kDefaultCompareSeed = 1000; // 比べる時に --seed が無ければ使う1組目の種（毎回同じ組にして、前に比べた時とも並べられるように）
constexpr const char* kChangedStartFormat = "バグ探しを %d 回回します（%s）、前回から変えたステージだけを回し変えた配置物は近くへ移って試します、記録が無い初回は全部回します\n";
constexpr DWORD kMaxWaitMilliseconds = 60u * 60u * 1000u; // 1時間たっても終わらなければ止まったとみなす
constexpr DWORD kInputPollMilliseconds = 40; // 中断操作を確認する間隔
constexpr DWORD kOneInputRecord = 1; // 一度に読むコンソール入力の件数
constexpr DWORD kNoInputRecords = 0; // 読めるコンソール入力がない時の件数
constexpr DWORD kNormalLaunch = 0; // 再生時の通常の起動設定
constexpr WORD kStopKey = 'Q'; // 中断するキー

/** @brief 起動役ごとに別の中断イベント名を作る */
std::wstring StopEventName() {
    return L"Local\\BugHuntStop_" + std::to_wstring(GetCurrentProcessId());
}

/** @brief 1回分の回し方 */
struct RunJob {
    uint32_t seed = kNoSeed; ///< 乱数の種（kNoSeed なら手順の表どおり）
    std::wstring agent; ///< AI の学び方（空なら今の手順）
    std::string label; ///< 同時に回す時の印（空なら1回ずつ回す）
};

/**
 * @brief 列ごとに別のスレッドで、列の中は順番に回す（同じ列の回は前の回の学んだ中身を受け継げる）
 * @param lanes 列ごとの回の並び
 * @param run 1回回す（続けてよければ true、中断なら false）
 * @return 最後まで回したら true
 */
bool RunLanes(const std::vector<std::vector<RunJob>>& lanes, const std::function<bool(const RunJob&)>& run) {
    std::atomic<bool> stopped { false };
    std::vector<std::thread> threads;
    threads.reserve(lanes.size());
    for (const std::vector<RunJob>& lane : lanes) {
        threads.emplace_back([&lane, &run, &stopped]() {
            for (const RunJob& job : lane) {
                if (stopped.load() || !run(job)) {
                    stopped.store(true);
                    return;
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    return !stopped.load();
}

} // namespace

std::atomic<bool> BugHuntRunner::sStopRequested { false };

/** @brief コンソールの割り込みを受けて中断を予約する */
BOOL WINAPI BugHuntRunner::HandleConsoleControl(DWORD type) {
    if (type != CTRL_C_EVENT) {
        return FALSE;
    }
    sStopRequested.store(true);
    return TRUE;
}

BugHuntRunner::BugHuntRunner(HWND consoleWindow, const BugHuntOptions& options, BugHuntReport& report)
    : consoleWindow_(consoleWindow), options_(options), report_(report) {}

/** @brief コンソールの中断操作を読み取り、ゲームに知らせる */
bool BugHuntRunner::PollStop() {
    DWORD mode{};
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (GetConsoleMode(input, &mode)) {
        INPUT_RECORD record{};
        DWORD count{};
        while (PeekConsoleInputW(input, &record, kOneInputRecord, &count) && count != kNoInputRecords) {
            if (!ReadConsoleInputW(input, &record, kOneInputRecord, &count) || count == kNoInputRecords) {
                break;
            }
            if (record.EventType == KEY_EVENT && record.Event.KeyEvent.bKeyDown && record.Event.KeyEvent.wVirtualKeyCode == kStopKey) {
                sStopRequested.store(true);
                break;
            }
        }
    }
    if (sStopRequested.load()) {
        SetEvent(stopEvent_);
        return true;
    }
    return false;
}

/**
 * @brief ゲームを --bug-hunt（再生の時は --replay）で起動し、終わるまで待つ（起動できなければ false）
 * @param replayPath 再生ファイルの場所（空ならふつうのバグ探し）
 */
bool BugHuntRunner::RunGame(bool realtime, bool all, const std::wstring& replayPath, uint32_t seed,
    const std::wstring& agent, const std::string& runLabel, int speed, DWORD& exitCode) {
    std::wstring commandLine = L"\"" + options_.gameExe.wstring() + L"\" "
        + (replayPath.empty() ? std::wstring(kBugHuntFlag) : std::wstring(kReplayFlag) + L" \"" + replayPath + L"\"");
    if (replayPath.empty()) {
        commandLine += L" --stop-event " + StopEventName();
    }
    if (options_.method) {
        commandLine += L" --method " + engine::experimentLog::QuoteArgument(*options_.method);
    }
    if (options_.directory) {
        commandLine += L" --experiment-dir " + engine::experimentLog::QuoteArgument(*options_.directory);
    }
    // 比べる時は手法ごとの学び方を、ふだんは起動引数の学び方を渡す
    const std::wstring agentName = !agent.empty() ? agent : options_.agent.value_or(std::wstring());
    if (!agentName.empty()) {
        commandLine += L" --agent " + engine::experimentLog::QuoteArgument(agentName);
    }
    // 種を決めて回す時は、回ごとに1つずつずらした種を渡す（手法を変えても同じ種の組で比べられる）
    if (seed != kNoSeed) {
        commandLine += L" --seed " + std::to_wstring(seed);
    }
    if (realtime) {
        commandLine += std::wstring(L" ") + kRealtimeFlag;
    }
    if (all) {
        commandLine += std::wstring(L" ") + kAllFlag;
    }
    // 同時に回す時は、結果のファイルを見分ける印と速さを渡す
    if (!runLabel.empty()) {
        commandLine += L" --run-label " + std::wstring(runLabel.begin(), runLabel.end());
    }
    if (speed > kDefaultSpeed) {
        commandLine += std::wstring(L" ") + kSpeedFlag + L" " + std::to_wstring(speed);
    }
    // この画面が前にある時も、ゲームが速さのキーを読めるようにする
    if (consoleWindow_ != nullptr) {
        commandLine += std::wstring(L" ") + kSpeedWindowFlag + L" " + std::to_wstring(reinterpret_cast<uintptr_t>(consoleWindow_));
    }
    STARTUPINFOW startup {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process {};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, replayPath.empty() ? CREATE_NEW_PROCESS_GROUP : kNormalLaunch, nullptr,
            options_.projectDirectory.wstring().c_str(), &startup, &process)) {
        return false;
    }
    DWORD waited;
    if (replayPath.empty()) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kMaxWaitMilliseconds);
        do {
            PollStop();
            waited = WaitForSingleObject(process.hProcess, kInputPollMilliseconds);
        } while (waited == WAIT_TIMEOUT && std::chrono::steady_clock::now() < deadline);
    } else {
        waited = WaitForSingleObject(process.hProcess, kMaxWaitMilliseconds);
    }
    if (waited == WAIT_TIMEOUT) {
        Print("1時間たっても終わらないのでゲームを止めました（どこかで固まっています）\n");
        TerminateProcess(process.hProcess, static_cast<UINT>(kExitFailed));
        WaitForSingleObject(process.hProcess, INFINITE);
    }
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

/**
 * @brief バグ探しを1回回して、結果を一覧にして出す
 * @param replayPath 再生ファイルの場所（空ならふつうのバグ探し）
 */
RunResult BugHuntRunner::RunOnce(bool realtime, bool all, const std::wstring& replayPath, uint32_t seed,
    const std::wstring& agent, const std::string& runLabel, int speed) {
    // 結果ファイルは時刻で見分けるので、始める前の時刻を覚えておく（ファイルの時刻と同じ時計で測る）
    const fs::file_time_type startTime = fs::file_time_type::clock::now();
    DWORD exitCode{};
    const bool launched = RunGame(realtime, all, replayPath, seed, agent, runLabel, speed, exitCode);
    return report_.ReadRun(options_.gameExe, options_.projectDirectory, startTime, runLabel, launched, exitCode);
}

/**
 * @brief 各回を列に割り当てて回し中断したかを返す
 * @note 同じ手法の回は同じ列で種の順に回す、AI は同じ列の前の回で学んだ中身を受け継ぐため
 */
bool BugHuntRunner::RunJobs(std::vector<RunResult>& results, const fs::path& experimentDirectory) {
    const int runCount = options_.runCount;
    const int lanes = options_.lanes;
    const uint32_t seedArgument = options_.seed;
    bool interrupted = false;
    std::mutex resultsMutex;
    // 1回回して結果を足す（同時に回す時は印と一番速い速さを渡す）
    const auto runJob = [&](const RunJob& job, bool allStages) {
        const int speed = job.label.empty() ? kDefaultSpeed : kFastestSpeed;
        RunResult result = RunOnce(options_.realtime, allStages, std::wstring(), job.seed, job.agent, job.label, speed);
        const bool keepGoing = !result.interrupted && !PollStop();
        const std::lock_guard<std::mutex> lock(resultsMutex);
        results.push_back(std::move(result));
        return keepGoing;
    };
    if (options_.compare) {
        const uint32_t firstSeed = seedArgument == kNoSeed ? kDefaultCompareSeed : seedArgument;
        const size_t firstRow = bugHunt::CountExperimentRows(experimentDirectory);
        const std::vector<bugHunt::CompareMethod>& methods = bugHunt::CompareMethods();
        if (lanes >= static_cast<int>(methods.size())) {
            // 手法ごとに1列にして同時に回す（同じ手法の回は種の順に続けるので、AI は前の回の続きから学ぶ）
            Print("%zu つの手法を同時に速さ x%d で回します（ゲームの窓が %zu 個開きます、重い時は --lanes 1 で1回ずつ）\n",
                methods.size(), kFastestSpeed, methods.size());
            std::vector<std::vector<RunJob>> methodLanes(methods.size());
            for (size_t m{}; m < methods.size(); ++m) {
                for (int run{}; run < runCount; ++run) {
                    const std::wstring agent = methods[m].agent;
                    methodLanes[m].push_back({ firstSeed + static_cast<uint32_t>(run), agent,
                        "m" + std::to_string(m) + "_s" + std::to_string(firstSeed + static_cast<uint32_t>(run)) });
                }
            }
            interrupted = !RunLanes(methodLanes, [&](const RunJob& job) {
                return runJob(job, true);
            });
        } else {
            interrupted = !bugHunt::RunComparison(runCount, firstSeed, [&](const bugHunt::CompareMethod& method, uint32_t seed) {
                return runJob({ seed, method.agent, std::string() }, true);
            });
        }
        bugHunt::SummarizeComparison(experimentDirectory, firstRow, firstSeed, runCount);
    } else if (lanes > kFirstRun && runCount > kFirstRun && !options_.agent) {
        // AI を使わない回はどれも前の回に関係しないので、列に振り分けて同時に回す
        // （AI の回は学んだ中身を次の回へ受け継ぐので、下で1回ずつ回す）
        const int laneCount = (std::min)(lanes, runCount);
        Print("%d 回を %d つずつ同時に速さ x%d で回します（重い時は --lanes 1 で1回ずつ）\n", runCount, laneCount, kFastestSpeed);
        std::vector<std::vector<RunJob>> runLanes(static_cast<size_t>(laneCount));
        for (int run{}; run < runCount; ++run) {
            const uint32_t seed = seedArgument == kNoSeed ? kNoSeed : seedArgument + static_cast<uint32_t>(run);
            runLanes[static_cast<size_t>(run % laneCount)].push_back({ seed, std::wstring(), "r" + std::to_string(run + kFirstRun) });
        }
        interrupted = !RunLanes(runLanes, [&](const RunJob& job) {
            return runJob(job, options_.all);
        });
    } else {
        for (int run = kFirstRun; run <= runCount && !PollStop(); ++run) {
            Print("\n######## %d / %d 回目 ########\n", run, runCount);
            const uint32_t seed = seedArgument == kNoSeed ? kNoSeed : seedArgument + static_cast<uint32_t>(run - kFirstRun);
            if (!runJob({ seed, std::wstring(), std::string() }, options_.all)) {
                interrupted = true;
                break;
            }
        }
    }
    return interrupted;
}

/** @brief 渡された再生ファイルの動きを1回見せる（記録は書き換えない） */
int BugHuntRunner::RunReplay() {
    Print("再生します: %s（見つけた所の少し手前までは速回しそこからふつうの速さ）\n", ToUtf8(fs::path(options_.replayPath)).c_str());
    const RunResult replayed = RunOnce(options_.realtime, false, options_.replayPath, kNoSeed);
    WaitForEnterIfInteractive();
    return replayed.passed ? (replayed.issueCount > kNoIssues ? kExitIssuesFound : kExitPassed) : kExitFailed;
}

/** @brief 回し始める前に回数と速さ・起動先・速さの変え方を表示する */
void BugHuntRunner::PrintStartBanner() const {
    Print("Q で中断（このコンソールで Ctrl+C でも中断できます）\n");
    const char* speedLabel = options_.realtime ? "ふだんの速さ" : "速回し";
    if (options_.all) {
        Print("バグ探しを %d 回回します（%s）、1回で全ステージとラスボス戦を回します（ふだんの速さだと十数分、速さは前にキーで選んだ速さ、無ければ bug_hunt.json の speed）\n",
            options_.runCount, speedLabel);
    } else {
        Print(kChangedStartFormat, options_.runCount, speedLabel);
    }
    Print("ゲーム: %s\n作業フォルダ: %s\n", ToUtf8(options_.gameExe).c_str(), ToUtf8(options_.projectDirectory).c_str());
    Print("走っている間はゲームの窓で PageUp / PageDown（テンキーの + / -）を押すと速さを上げ下げできます（今の速さは窓の題名に出ます）\n");
}

/**
 * @brief 不具合が見つかった最初の回をその場で再生して見るか聞く
 * @note 入力を受け付けるコンソールから起動した時だけ聞く、自動で回した時に入力待ちで止まらないようにするため
 */
void BugHuntRunner::OfferReplay(const std::vector<RunResult>& results) {
    DWORD mode{};
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        return;
    }
    for (const RunResult& result : results) {
        const std::string found = result.report.empty() ? std::string() : BugHuntReport::FindReplayPath(result.report);
        if (found.empty()) {
            continue;
        }
        if (AskReplay()) {
            RunOnce(false, false, (options_.projectDirectory / fs::path(found)).wstring(), kNoSeed);
        }
        return;
    }
}

/** @brief 再生か一連のバグ探しを実行し終了コードを返す */
int BugHuntRunner::Run() {
    if (!options_.replayPath.empty()) {
        return RunReplay();
    }
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, StopEventName().c_str());
    if (!stopEvent_) {
        Print("中断イベントを作れませんでした（エラー %lu）\n", GetLastError());
        return kExitFailed;
    }
    const BOOL handlerInstalled = SetConsoleCtrlHandler(HandleConsoleControl, TRUE);
    if (!handlerInstalled && GetLastError() != ERROR_INVALID_HANDLE) {
        Print("Ctrl+C を受け付けられませんでした（エラー %lu）\n", GetLastError());
        CloseHandle(stopEvent_);
        return kExitFailed;
    }
    PrintStartBanner();

    // 全回に同じ記録を使い、開始後に書かれた次の記録を最後に反映する
    const fs::file_time_type startTime = fs::file_time_type::clock::now();
    std::vector<RunResult> results;
    const fs::path experimentDirectory = engine::experimentLog::Directory(options_.projectDirectory);
    bool interrupted = RunJobs(results, experimentDirectory);
    interrupted = PollStop() || interrupted;
    if (handlerInstalled) {
        SetConsoleCtrlHandler(HandleConsoleControl, FALSE);
    }
    CloseHandle(stopEvent_);
    stopEvent_ = nullptr;

    const int exitCode = report_.Summarize(results, experimentDirectory, options_.projectDirectory, startTime, interrupted);
    if (interrupted) {
        WaitForEnterIfInteractive();
        return exitCode;
    }
    OfferReplay(results);
    WaitForEnterIfInteractive();
    return exitCode;
}
} // namespace bugHunt
