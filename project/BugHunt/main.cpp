/** @file main.cpp
 * @brief バグ探しの起動役（ゲームを --bug-hunt で立ち上げ、終わるまで待って、見つけたおかしな所を一覧にして出す）
 * @note 共通の進行と見張りはエンジンが、ステージや武器の操作と検査はゲームが受け持つ
 *       このプロジェクトは起動と結果の読み取りだけを受け持つ、手順の表は同じフォルダの bug_hunt.json
 *       使い方: BugHunt をスタートアッププロジェクトにして実行する（先に Game をビルドしておく）
 *       --exe <名前> で同じフォルダの起動先を選べる、省略すると Game.exe を使う
 *       引数に --realtime を付けると、人が見られるふだんの速さで遊ぶ、--runs N で N 回続けて回す（付けなければ起動した時に聞く）
 *       Q または Ctrl+C で中断する、終了コードは 0 が異常なし、1 が問題あり、2 が停止や起動失敗、4 が中断
 *       通常は前回の記録から変わった所を回し、--all を付けると全部回す、記録が無い時は全部回す
 *       おかしな所が見つかると smoke_test/replay_～.json に再生ファイルが書かれる、--replay <ファイル> を付けて実行するか、
 *       回し終えた後に聞かれた時に y と答えると、同じ動きを見つけた所の少し手前までは速回しで、そこからふつうの速さで見られる
 *       AI と比べる時は --agent qtable（表の Q 学習）か --agent network（ニューラルネット）を付けると、手順の表の自由に遊ぶ区間を AI に任せる
 *       起動した時に c と答えるか --compare を付けると、今の手順・表・ネットを同じ種の組で順番に回し、最後に比べた表を出して AiPlaytest に compare_～.md を書く
 *       2回以上回す時と比べる時は、ゲームを4つまで同時に一番速い速さで回す（--lanes N で数を変えられる、--lanes 1 なら1回ずつ）
 *       --seed N を付けると1回目を種 N、2回目からを N+1… で回す（手法を変えても同じ種の組で比べられる）、結果はダウンロードの AiPlaytest の runs.csv に1回1行で足す
 */
#include "TestReport.h"
#include "CompareRuns.h"
#include "../Engine/core/h/AutoTest/SmokeTestExperimentLog.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <thread>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
using engine::tests::testReport::Print;

constexpr const wchar_t* kExeFlag = L"--exe";
constexpr const wchar_t* kGameExeName = L"Game.exe";
constexpr const wchar_t* kBugHuntFlag = L"--bug-hunt";
constexpr const wchar_t* kRealtimeFlag = L"--realtime";
constexpr const wchar_t* kSpeedWindowFlag = L"--speed-window"; // ゲームに速さのキーを読ませるこの画面の窓（続けて窓の番号を書く）
/**
 * @brief この画面の窓（起動した直後に前に出ていた窓、回している間にほかのアプリを前に出しても変えない）
 * @note GetConsoleWindow はターミナルのアプリで開いた時に本物の窓を返さないので、起動直後に前にある窓を使う
 */
HWND sConsoleWindow = nullptr;
constexpr const wchar_t* kAllFlag = L"--all"; // 前回の記録に関係なく全部回す
constexpr const wchar_t* kRunsFlag = L"--runs"; // 続けて回す回数（例: --runs 5）
constexpr const wchar_t* kSeedFlag = L"--seed"; // 1回目の乱数の種（2回目からは1ずつ足す、例: --seed 100）
constexpr uint32_t kNoSeed = 0; // 種を決めずに手順の表どおりにする印
constexpr const wchar_t* kLanesFlag = L"--lanes"; // 同時に回すゲームの数（例: --lanes 1 で前のように1回ずつ）
constexpr int kDefaultLanes = 4; // 同時に回すゲームの数の既定（比べる手法の数と同じ、PC が重い時は --lanes で減らす）
constexpr int kMaxLanes = 8; // 同時に回すゲームの数の上限
constexpr const wchar_t* kSpeedFlag = L"--update-speed"; // ゲームの速回しの速さ（1回描くごとに何回進めるか）
constexpr int kFastestSpeed = 64; // 同時に回す時と比べる時の速さ（ゲーム側の上限と同じ）
std::mutex sOutputMutex; // 同時に回した回の結果の表示が混ざらないようにする鍵
constexpr const wchar_t* kCompareFlag = L"--compare"; // 今の手順と AI を同じ種の組で比べる
constexpr uint32_t kDefaultCompareSeed = 1000; // 比べる時に --seed が無ければ使う1組目の種（毎回同じ組にして、前に比べた時とも並べられるように）
constexpr const char* kModePrompt = "何をしますか？（Enter だけならバグ探し / c なら今の手順と AI を同じ種で比べる）: ";
constexpr char kCompareChoice = 'c'; // 比べる時に入れる文字
constexpr char kCompareChoiceUpper = 'C'; // 大文字でも受け付ける
constexpr const char* kModeRetryMessage = "Enter だけか c で答えてください\n";
constexpr const wchar_t* kReplayFlag = L"--replay"; // 再生ファイルから同じ動きをもう一度見る（続けてファイルの場所を書く）
constexpr const char* kReplayLinePrefix = "再生ファイル: "; // 結果のファイルの再生ファイルの場所の行の頭
constexpr const char* kReplayLineEnd = "（"; // 再生ファイルの場所の行で、場所の後ろに続く説明の始まり
constexpr const char* kReplayPrompt = "\n見つけた所を再生して見ますか？（y で見る / Enter だけなら見ない）: ";
constexpr char kYesChoice = 'y'; // 再生して見る時に入れる文字
constexpr char kYesChoiceUpper = 'Y'; // 大文字でも受け付ける
constexpr int kMaxRuns = 50; // 回す回数の上限（1回で十数分かかるので、うっかり大きな数を入れても止まるように）
constexpr int kDecimalBase = 10; // 回数を読む時の基数
constexpr size_t kMaxRunDigits = 3; // 回数として受け付ける数字の桁数の上限（頭に 0 を付けても読めるよう上限の桁数より少し多め）
constexpr const char* kRunsRetryFormat = "1〜%d の半角の数字で入れてください（Enter だけなら1回）\n";
constexpr const char* kScopeRetryMessage = "Enter だけか a で答えてください\n";
constexpr const char* kReplayRetryMessage = "Enter だけか y で答えてください\n";
constexpr const char* kInputBlanks = " \t\r"; // 入力の前後から取り除く空白
constexpr const char* kReportDirectory = "smoke_test";
constexpr const char* kReportPrefix = "result_";
constexpr const char* kRunScopePrefix = "回した所:"; // 結果のファイルのどこを回したかの行の頭
constexpr const char* kStateFile = "bug_hunt_state.json"; // 前回の記録（ゲームがこれと比べて回す所を決める）
constexpr const char* kNextStateFile = "bug_hunt_state_next.json"; // ゲームが最後まで回った時に書く今回の様子
constexpr const char* kScopePrompt = "どこを回しますか？（Enter だけなら前回から変えた所だけ / a なら全部）: ";
constexpr char kAllChoice = 'a'; // 全部回す時に入れる文字
constexpr char kAllChoiceUpper = 'A'; // 大文字でも受け付ける
constexpr const char* kScopeLineFormat = "%s\n"; // 回した所の行をそのまま出す書式
constexpr const char* kStateUpdatedMessage = "次からは、ここから変えた所だけを回します\n";
constexpr const char* kStateFailedMessage = "記録を更新できませんでした\n";
constexpr const char* kStateRetainedMessage = "止まった回があったので記録は前のまま（次も同じ所を回します）\n";
constexpr const char* kChangedStartFormat = "バグ探しを %d 回回します（%s）。前回から変えたステージだけを回し、変えた配置物は近くへ移って試します。記録が無い初回は全部回します\n";
constexpr const char* kIssueSectionHeader = "--- 見つけたおかしな所";
constexpr const char* kStepSectionHeader = "--- 手順の記録";
constexpr const char* kCrashDirectory = "crash";
constexpr DWORD kMaxWaitMilliseconds = 60u * 60u * 1000u; // 1時間たっても終わらなければ止まったとみなす
constexpr int kExitInterrupted = 4; // 人が途中で止めた
constexpr DWORD kInputPollMilliseconds = 40; // 中断操作を確認する間隔
constexpr DWORD kOneInputRecord = 1; // 一度に読むコンソール入力の件数
constexpr DWORD kNoInputRecords = 0; // 読めるコンソール入力がない時の件数
constexpr DWORD kNormalLaunch = 0; // 再生時の通常の起動設定
constexpr WORD kStopKey = 'Q'; // 中断するキー
HANDLE sStopEvent = nullptr; // 今回の全実行で共有する中断イベント
std::atomic<bool> sStopRequested { false }; // コンソールで中断を受け付けたか
constexpr int kExitPassed = 0; // おかしな所なしで最後まで回った
constexpr int kExitIssuesFound = 1; // 最後まで回ったがおかしな所が見つかった
constexpr int kExitFailed = 2; // 途中で止まった・落ちた・起動できなかった
constexpr int kOutputDirectoryDepth = 3; // 出力先（Generated/Outputs/構成）からリポジトリの一番上までの深さ
constexpr const char* kProjectFolderName = "project";

/** @brief 起動役ごとに別の中断イベント名を作る */
std::wstring StopEventName() {
    return L"Local\\BugHuntStop_" + std::to_wstring(GetCurrentProcessId());
}

/** @brief コンソールの割り込みを受けて中断を予約する */
BOOL WINAPI HandleConsoleControl(DWORD type) {
    if (type != CTRL_C_EVENT) {
        return FALSE;
    }
    sStopRequested.store(true);
    return TRUE;
}

/** @brief コンソールの中断操作を読み取り、ゲームに知らせる */
bool PollStop() {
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
        SetEvent(sStopEvent);
        return true;
    }
    return false;
}

/** @brief 場所を表示用の UTF-8 の文字にする（Print は UTF-8 で受け取る） */
std::string ToUtf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

/** @brief この起動役の exe が置いてあるフォルダ */
fs::path ExecutableDirectory() {
    std::wstring buffer(MAX_PATH, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(length);
    return fs::path(buffer).parent_path();
}

/** @brief ゲームの作業フォルダ（Resources がある project フォルダ）、出力先から3つ上がってリポジトリの一番上へ行き、project へ入る */
fs::path FindProjectDirectory(const fs::path& exeDirectory) {
    fs::path root = exeDirectory;
    for (int i = 0; i < kOutputDirectoryDepth; ++i) {
        root = root.parent_path();
    }
    return root / kProjectFolderName;
}

/** @brief コマンド引数に flag が含まれているか */
bool HasFlag(const wchar_t* flag) {
    return engine::experimentLog::Arguments().remaining.find(flag) != std::wstring::npos;
}

/** @brief コマンド引数の optionName の後ろに書いた値（無ければ空、空白を含む場所は "" で囲む） */
std::wstring ReadOptionValue(const wchar_t* optionName) {
    const std::wstring commandLine = engine::experimentLog::Arguments().remaining;
    const size_t option = commandLine.find(optionName);
    if (option == std::wstring::npos) {
        return std::wstring();
    }
    size_t begin = commandLine.find_first_not_of(L' ', option + std::wcslen(optionName));
    if (begin == std::wstring::npos) {
        return std::wstring();
    }
    size_t end = std::wstring::npos;
    if (commandLine[begin] == L'"') {
        ++begin;
        end = commandLine.find(L'"', begin);
    } else {
        end = commandLine.find(L' ', begin);
    }
    return commandLine.substr(begin, end == std::wstring::npos ? std::wstring::npos : end - begin);
}

/** @brief 結果のファイルに書かれた再生ファイルの場所（書かれていなければ空） */
std::string FindReplayPath(const fs::path& reportPath) {
    std::ifstream file(reportPath);
    for (std::string line; std::getline(file, line);) {
        if (line.rfind(kReplayLinePrefix, 0) != 0) {
            continue;
        }
        // 場所の後ろに続く説明を除く
        const std::string rest = line.substr(std::strlen(kReplayLinePrefix));
        return rest.substr(0, rest.find(kReplayLineEnd));
    }
    return std::string();
}

/**
 * @brief 報告のフォルダにある結果ファイルのうち、since より後に書かれた一番新しいもの（無ければ空）
 * @param runLabel 同時に回した時の印（空でなければ、名前の後ろにこの印が付いたファイルだけを見る）
 */
fs::path FindNewestReport(const fs::path& projectDirectory, fs::file_time_type since, const std::string& runLabel) {
    const fs::path directory = projectDirectory / kReportDirectory;
    std::error_code error;
    if (!fs::exists(directory, error)) {
        return fs::path();
    }
    fs::path newest;
    fs::file_time_type newestTime = since;
    for (const fs::directory_entry& entry : fs::directory_iterator(directory, error)) {
        const std::string name = entry.path().filename().string();
        if (!entry.is_regular_file() || name.rfind(kReportPrefix, 0) != 0) {
            continue;
        }
        const std::string labelEnd = "_" + runLabel + ".txt";
        if (!runLabel.empty() && (name.size() < labelEnd.size() || name.compare(name.size() - labelEnd.size(), labelEnd.size(), labelEnd) != 0)) {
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

/** @brief 落ちた時の報告が since より後に書かれていれば、その場所を返す（無ければ空） */
fs::path FindNewCrashReport(const fs::path& projectDirectory, fs::file_time_type since) {
    const fs::path directory = projectDirectory / kCrashDirectory;
    std::error_code error;
    if (!fs::exists(directory, error)) {
        return fs::path();
    }
    for (const fs::directory_entry& entry : fs::directory_iterator(directory, error)) {
        if (entry.is_regular_file() && entry.last_write_time(error) > since) {
            return entry.path();
        }
    }
    return fs::path();
}

/** @brief 結果ファイルを読み、見つけたおかしな所と最初の数行を出す（見つけた件数を返す、読めなければ -1） */
int PrintReport(const fs::path& reportPath) {
    std::ifstream file(reportPath);
    if (!file) {
        return -1;
    }
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) {
        lines.push_back(line);
    }
    int issueCount = 0;
    bool inIssues = false;
    Print("\n==== バグ探しの結果 ====\n");
    // 実行範囲は結果ファイルのどこにあっても表示する
    for (const std::string& line : lines) {
        if (line.rfind(kRunScopePrefix, 0) == 0) {
            Print(kScopeLineFormat, line.c_str());
        }
    }
    for (const std::string& line : lines) {
        if (line.rfind(kRunScopePrefix, 0) == 0) {
            continue;
        }
        if (line.rfind(kIssueSectionHeader, 0) == 0) {
            inIssues = true;
            Print("\n[見つけたおかしな所]\n");
            continue;
        }
        if (line.rfind(kStepSectionHeader, 0) == 0) {
            break;
        }
        if (inIssues) {
            // 1件は [種類] の行で始まり、続く字下げの行に様子とその時の手順が書いてある
            if (!line.empty() && line.front() == '[') {
                ++issueCount;
            }
            Print("%s\n", line.c_str());
        } else {
            Print("%s\n", line.c_str());
        }
    }
    Print("\n結果のファイル: %s\n", ToUtf8(reportPath).c_str());
    return issueCount;
}

/**
 * @brief ゲームを --bug-hunt（再生の時は --replay）で起動し、終わるまで待つ（起動できなければ false）
 * @param replayPath 再生ファイルの場所（空ならふつうのバグ探し）
 */
bool RunGame(const fs::path& gameExe, const fs::path& projectDirectory, bool realtime, bool all, const std::wstring& replayPath,
    uint32_t seed, const std::wstring& agent, const std::string& runLabel, int speed, DWORD& exitCode) {
    std::wstring commandLine = L"\"" + gameExe.wstring() + L"\" "
        + (replayPath.empty() ? std::wstring(kBugHuntFlag) : std::wstring(kReplayFlag) + L" \"" + replayPath + L"\"");
    if (replayPath.empty()) {
        commandLine += L" --stop-event " + StopEventName();
    }
    const auto& options = engine::experimentLog::Arguments();
    if (options.method) {
        commandLine += L" --method " + engine::experimentLog::QuoteArgument(*options.method);
    }
    if (options.directory) {
        commandLine += L" --experiment-dir " + engine::experimentLog::QuoteArgument(*options.directory);
    }
    // 比べる時は手法ごとの学び方を、ふだんは起動引数の学び方を渡す
    const std::wstring agentName = !agent.empty() ? agent : options.agent.value_or(std::wstring());
    if (!agentName.empty()) {
        commandLine += L" --agent " + engine::experimentLog::QuoteArgument(agentName);
    }
    // 種を決めて回す時は、回ごとに1つずつずらした種を渡す（手法を変えても同じ種の組で比べられる）
    if (seed != 0) {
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
    if (speed > 0) {
        commandLine += std::wstring(L" ") + kSpeedFlag + L" " + std::to_wstring(speed);
    }
    // この画面が前にある時も、ゲームが速さのキーを読めるようにする
    if (sConsoleWindow != nullptr) {
        commandLine += std::wstring(L" ") + kSpeedWindowFlag + L" " + std::to_wstring(reinterpret_cast<uintptr_t>(sConsoleWindow));
    }
    STARTUPINFOW startup {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process {};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, replayPath.empty() ? CREATE_NEW_PROCESS_GROUP : kNormalLaunch, nullptr,
            projectDirectory.wstring().c_str(), &startup, &process)) {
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
        Print("1時間たっても終わらないので、ゲームを止めました（どこかで固まっています）\n");
        TerminateProcess(process.hProcess, static_cast<UINT>(kExitFailed));
        WaitForSingleObject(process.hProcess, INFINITE);
    }
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

/** @brief コンソールから実行した時だけ、結果を読めるように Enter まで待つ */
void WaitForEnterIfInteractive() {
    DWORD mode = 0;
    if (GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        Print("\nEnter で閉じます\n");
        std::getchar();
    }
}
/** @brief 1回分の結果 */
struct RunResult {
    bool passed = false; ///< 最後まで回り落ちなかったか
    bool interrupted = false; ///< 中断の報告が残ったか
    int issueCount = 0; ///< 見つけたおかしな所の件数
    fs::path report; ///< 結果のファイル（書かれなかった時は空）
};

/** @brief コマンド引数の --seed N を読む（無いか読めなければ kNoSeed） */
uint32_t ReadSeedArgument() {
    const std::wstring value = ReadOptionValue(kSeedFlag);
    return value.empty() ? kNoSeed : static_cast<uint32_t>(std::wcstoul(value.c_str(), nullptr, kDecimalBase));
}

/** @brief コマンド引数の --runs N を読む（無いか読めなければ 0） */
int ReadRunsArgument() {
    const std::wstring commandLine = engine::experimentLog::Arguments().remaining;
    const size_t found = commandLine.find(kRunsFlag);
    if (found == std::wstring::npos) {
        return 0;
    }
    const wchar_t* number = commandLine.c_str() + found + std::wcslen(kRunsFlag);
    return static_cast<int>(std::wcstol(number, nullptr, kDecimalBase));
}

/** @brief コンソールから1行読み、前後の空白を除いて返す（読めなければ空の optional） */
std::optional<std::string> ReadInputLine() {
    std::string line;
    if (!std::getline(std::cin, line)) {
        return std::nullopt;
    }
    const size_t begin = line.find_first_not_of(kInputBlanks);
    if (begin == std::string::npos) {
        return std::string();
    }
    return line.substr(begin, line.find_last_not_of(kInputBlanks) - begin + 1);
}

/** @brief 回数の入力を読む（空なら1回、半角の数字だけで 1〜kMaxRuns の時だけ受け付け、それ以外は空の optional） */
std::optional<int> ParseRunCount(const std::string& text) {
    if (text.empty()) {
        return 1;
    }
    const bool digitsOnly = std::all_of(text.begin(), text.end(), [](char c) {
        return c >= '0' && c <= '9';
    });
    if (!digitsOnly || text.size() > kMaxRunDigits) {
        return std::nullopt;
    }
    const int runs = std::stoi(text);
    if (runs < 1 || runs > kMaxRuns) {
        return std::nullopt;
    }
    return runs;
}

/**
 * @brief Enter だけか、決めた1文字かを聞く（それ以外を入れたら聞き直す）
 * @param prompt 質問の文
 * @param choice はいと答える時の文字（小文字）
 * @param choiceUpper 同じ文字の大文字
 * @param retryMessage 答え方が違った時に出す文
 * @return 決めた文字を入れた時 true（Enter だけ・読めなかった時は false）
 */
bool AskSingleChoice(const char* prompt, char choice, char choiceUpper, const char* retryMessage) {
    for (;;) {
        Print("%s", prompt);
        const std::optional<std::string> line = ReadInputLine();
        if (!line || line->empty()) {
            return false;
        }
        if (line->size() == 1 && ((*line)[0] == choice || (*line)[0] == choiceUpper)) {
            return true;
        }
        Print("%s", retryMessage);
    }
}

/** @brief 何回回すかを決める（--runs があればそれ、コンソールから実行した時は聞く、どちらでもなければ1回） */
int DecideRunCount() {
    const int runs = ReadRunsArgument();
    if (runs > 0) {
        return (std::min)(runs, kMaxRuns);
    }
    DWORD mode = 0;
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        return 1;
    }
    // 数字以外・範囲の外を入れた時は、黙って読み替えずに聞き直す
    for (;;) {
        Print("何回回しますか？（1〜%d。Enter だけなら1回。毎回ちがう遊び方にするには bug_hunt.json の seed を 0 にしておく）: ", kMaxRuns);
        const std::optional<std::string> line = ReadInputLine();
        if (!line) {
            return 1;
        }
        if (const std::optional<int> parsed = ParseRunCount(*line)) {
            return *parsed;
        }
        Print(kRunsRetryFormat, kMaxRuns);
    }
}

/** @brief 全部回す指定がなければコンソールで回す範囲を聞く */
bool DecideRunScope() {
    if (HasFlag(kAllFlag)) {
        return true;
    }
    DWORD mode = 0;
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        return false;
    }
    return AskSingleChoice(kScopePrompt, kAllChoice, kAllChoiceUpper, kScopeRetryMessage);
}

/** @brief 全回終了後に今回の記録を反映する */
void UpdateState(const fs::path& projectDirectory, fs::file_time_type startTime, bool allPassed) {
    const fs::path directory = projectDirectory / kReportDirectory;
    const fs::path next = directory / kNextStateFile;
    const fs::path state = directory / kStateFile;
    std::error_code error;
    if (!allPassed) {
        Print(kStateRetainedMessage);
        return;
    }
    // 今回書かれた記録だけを使う
    const fs::file_time_type written = fs::last_write_time(next, error);
    if (error || written <= startTime) {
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

/**
 * @brief バグ探しを1回回して、結果を一覧にして出す
 * @param replayPath 再生ファイルの場所（空ならふつうのバグ探し）
 */
RunResult RunOnce(const fs::path& gameExe, const fs::path& projectDirectory, bool realtime, bool all, const std::wstring& replayPath,
    uint32_t seed, const std::wstring& agent = std::wstring(), const std::string& runLabel = std::string(), int speed = 0) {
    RunResult result;
    // 結果ファイルは時刻で見分けるので、始める前の時刻を覚えておく（ファイルの時刻と同じ時計で測る）
    const fs::file_time_type startTime = fs::file_time_type::clock::now();
    DWORD exitCode = 0;
    const bool launched = RunGame(gameExe, projectDirectory, realtime, all, replayPath, seed, agent, runLabel, speed, exitCode);
    // 同時に回した回の結果は、1回分ずつまとめて出す
    const std::lock_guard<std::mutex> outputLock(sOutputMutex);
    if (!runLabel.empty()) {
        Print("\n######## %s の結果 ########\n", runLabel.c_str());
    }
    if (!launched) {
        const DWORD launchError = GetLastError();
        Print("%s を起動できませんでした（エラー %lu）\n", ToUtf8(gameExe.filename()).c_str(), launchError);
        return result;
    }

    result.report = FindNewestReport(projectDirectory, startTime, runLabel);
    // 落ちた時の報告は時刻でしか見分けられないので、同時に回した時は最後まで回れなかった回にだけ結び付ける
    fs::path crashReport = FindNewCrashReport(projectDirectory, startTime);
    if (!runLabel.empty() && !result.report.empty()) {
        std::ifstream verdictLine(result.report);
        std::string verdict;
        std::getline(verdictLine, verdict);
        if (verdict == "成功") {
            crashReport.clear();
        }
    }
    if (!crashReport.empty()) {
        Print("\nゲームが落ちました。落ちた時の報告: %s\n", ToUtf8(crashReport).c_str());
    }
    if (result.report.empty()) {
        Print("\n結果のファイルが書かれていません（途中で落ちたか、閉じられました。終了コード %lu）\n", exitCode);
        return result;
    }
    result.issueCount = (std::max)(0, PrintReport(result.report));
    std::ifstream firstLine(result.report);
    std::string verdict;
    std::getline(firstLine, verdict);
    result.passed = verdict == "成功" && crashReport.empty();
    result.interrupted = verdict == "中断";
    if (result.interrupted) {
        Print("\nこの回を中断しました\n");
    } else if (!result.passed) {
        Print("\n途中で止まりました（上の「理由」を見てください）\n");
    } else if (result.issueCount > 0) {
        Print("\n最後まで回りました。おかしな所が %d 件見つかりました\n", result.issueCount);
    } else {
        Print("\n最後まで回りました。おかしな所は見つかりませんでした\n");
    }
    return result;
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

/** @brief 同時に回すゲームの数（--lanes N、無ければ既定、ふだんの速さで見る時は1） */
int DecideLanes(bool realtime) {
    if (realtime) {
        return 1;
    }
    const std::wstring value = ReadOptionValue(kLanesFlag);
    if (value.empty()) {
        return kDefaultLanes;
    }
    return std::clamp(static_cast<int>(std::wcstol(value.c_str(), nullptr, kDecimalBase)), 1, kMaxLanes);
}
} // namespace

/** @brief バグ探しを決めた回数だけ回し、回ごとの結果と合計を出す */
int wmain(int argc, wchar_t* argv[]) {
    // 起動した直後はこの画面が前にあるので、速さのキーを読ませる窓として覚えておく
    sConsoleWindow = GetForegroundWindow();
    const fs::path exeDirectory = ExecutableDirectory();
    // 起動先の名前は空白や日本語を含めて引数ひとつとして受け取る
    const wchar_t* exeName = kGameExeName;
    for (int i = 1; i < argc; ++i) {
        const std::wstring argument = argv[i];
        if (argument == L"--method" || argument == L"--experiment-dir" || argument == L"--agent") {
            ++i;
            continue;
        }
        if (argument == kExeFlag) {
            if (++i >= argc || !*argv[i]) {
                Print("--exe の後に起動するファイル名を指定してください\n");
                return 1;
            }
            exeName = argv[i];
            break;
        }
    }
    const fs::path gameExe = exeDirectory / exeName;
    const fs::path projectDirectory = FindProjectDirectory(exeDirectory);
    std::error_code error;
    if (!fs::exists(gameExe, error)) {
        Print("%s が見つかりません: %s（先に Game をビルドしてください）\n", ToUtf8(gameExe.filename()).c_str(), ToUtf8(gameExe).c_str());
        WaitForEnterIfInteractive();
        return kExitFailed;
    }
    if (!fs::exists(projectDirectory / "Resources", error)) {
        Print("ゲームの作業フォルダが見つかりません: %s\n", ToUtf8(projectDirectory).c_str());
        WaitForEnterIfInteractive();
        return kExitFailed;
    }

    const bool realtime = HasFlag(kRealtimeFlag);
    // 再生ファイルを渡された時は、その動きを1回見せて終える（記録は書き換えない）
    const std::wstring replayPath = ReadOptionValue(kReplayFlag);
    if (!replayPath.empty()) {
        Print("再生します: %s（見つけた所の少し手前までは速回し、そこからふつうの速さ）\n", ToUtf8(fs::path(replayPath)).c_str());
        const RunResult replayed = RunOnce(gameExe, projectDirectory, realtime, false, replayPath, kNoSeed);
        WaitForEnterIfInteractive();
        return replayed.passed ? (replayed.issueCount > 0 ? kExitIssuesFound : kExitPassed) : kExitFailed;
    }
    // 比べる時は全部のステージを、手法ごとに同じ種の組で回す
    DWORD consoleMode = 0;
    const bool compare = HasFlag(kCompareFlag)
        || (GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &consoleMode) && AskSingleChoice(kModePrompt, kCompareChoice, kCompareChoiceUpper, kModeRetryMessage));
    if (compare) {
        Print("今の手順・AI の操作でいつもでたらめ・表の Q 学習・ネットの Q 学習を、同じ種で1組ずつ回します。次の回数は手法ごとの回数です\n");
    }
    const int runCount = DecideRunCount();
    const bool all = compare || DecideRunScope();
    sStopEvent = CreateEventW(nullptr, TRUE, FALSE, StopEventName().c_str());
    if (!sStopEvent) {
        Print("中断イベントを作れませんでした（エラー %lu）\n", GetLastError());
        return kExitFailed;
    }
    const BOOL handlerInstalled = SetConsoleCtrlHandler(HandleConsoleControl, TRUE);
    if (!handlerInstalled && GetLastError() != ERROR_INVALID_HANDLE) {
        Print("Ctrl+C を受け付けられませんでした（エラー %lu）\n", GetLastError());
        CloseHandle(sStopEvent);
        return kExitFailed;
    }
    Print("Q で中断（このコンソールで Ctrl+C でも中断できます）\n");
    if (all) {
        Print("バグ探しを %d 回回します（%s）。1回で全ステージとラスボス戦を回します（ふだんの速さだと十数分。速さは前にキーで選んだ速さ、無ければ bug_hunt.json の speed）\n",
            runCount, realtime ? "ふだんの速さ" : "速回し");
    } else {
        Print(kChangedStartFormat, runCount, realtime ? "ふだんの速さ" : "速回し");
    }
    Print("ゲーム: %s\n作業フォルダ: %s\n", ToUtf8(gameExe).c_str(), ToUtf8(projectDirectory).c_str());
    Print("走っている間は、ゲームの窓で PageUp / PageDown（テンキーの + / -）を押すと速さを上げ下げできます（今の速さは窓の題名に出ます）\n");

    // 全回に同じ記録を使い、開始後に書かれた次の記録を最後に反映する
    const fs::file_time_type startTime = fs::file_time_type::clock::now();
    std::vector<RunResult> results;
    bool interrupted = false;
    const uint32_t seedArgument = ReadSeedArgument();
    const fs::path experimentDirectory = engine::experimentLog::Directory(projectDirectory);
    const int lanes = DecideLanes(realtime);
    std::mutex resultsMutex;
    // 1回回して結果を足す（同時に回す時は印と一番速い速さを渡す）
    const auto runJob = [&](const RunJob& job, bool allStages) {
        const int speed = job.label.empty() ? 0 : kFastestSpeed;
        RunResult result = RunOnce(gameExe, projectDirectory, realtime, allStages, std::wstring(), job.seed, job.agent, job.label, speed);
        const bool keepGoing = !result.interrupted && !PollStop();
        const std::lock_guard<std::mutex> lock(resultsMutex);
        results.push_back(std::move(result));
        return keepGoing;
    };
    if (compare) {
        const uint32_t firstSeed = seedArgument == kNoSeed ? kDefaultCompareSeed : seedArgument;
        const size_t firstRow = bugHunt::CountExperimentRows(experimentDirectory);
        const std::vector<bugHunt::CompareMethod>& methods = bugHunt::CompareMethods();
        if (lanes >= static_cast<int>(methods.size())) {
            // 手法ごとに1列にして同時に回す（同じ手法の回は種の順に続けるので、AI は前の回の続きから学ぶ）
            Print("%zu つの手法を同時に、速さ x%d で回します（ゲームの窓が %zu 個開きます。重い時は --lanes 1 で1回ずつ）\n",
                methods.size(), kFastestSpeed, methods.size());
            std::vector<std::vector<RunJob>> methodLanes(methods.size());
            for (size_t m = 0; m < methods.size(); ++m) {
                for (int run = 0; run < runCount; ++run) {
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
    } else if (lanes > 1 && runCount > 1 && !engine::experimentLog::Arguments().agent) {
        // AI を使わない回はどれも前の回に関係しないので、列に振り分けて同時に回す
        // （AI の回は学んだ中身を次の回へ受け継ぐので、下で1回ずつ回す）
        const int laneCount = (std::min)(lanes, runCount);
        Print("%d 回を %d つずつ同時に、速さ x%d で回します（重い時は --lanes 1 で1回ずつ）\n", runCount, laneCount, kFastestSpeed);
        std::vector<std::vector<RunJob>> runLanes(static_cast<size_t>(laneCount));
        for (int run = 0; run < runCount; ++run) {
            const uint32_t seed = seedArgument == kNoSeed ? kNoSeed : seedArgument + static_cast<uint32_t>(run);
            runLanes[static_cast<size_t>(run % laneCount)].push_back({ seed, std::wstring(), "r" + std::to_string(run + 1) });
        }
        interrupted = !RunLanes(runLanes, [&](const RunJob& job) {
            return runJob(job, all);
        });
    } else {
        for (int run = 1; run <= runCount && !PollStop(); ++run) {
            Print("\n######## %d / %d 回目 ########\n", run, runCount);
            const uint32_t seed = seedArgument == kNoSeed ? kNoSeed : seedArgument + static_cast<uint32_t>(run - 1);
            if (!runJob({ seed, std::wstring(), std::string() }, all)) {
                interrupted = true;
                break;
            }
        }
    }

    interrupted = PollStop() || interrupted;
    if (handlerInstalled) {
        SetConsoleCtrlHandler(HandleConsoleControl, FALSE);
    }
    CloseHandle(sStopEvent);
    sStopEvent = nullptr;

    // 回ごとの結果と合計（1回だけの時は上の結果がそのまま全部なので出さない）
    int totalIssues = 0;
    bool allPassed = true;
    for (const RunResult& result : results) {
        totalIssues += result.issueCount;
        allPassed = allPassed && result.passed;
    }
    if (results.size() > 1) {
        Print("\n==== %zu 回のまとめ ====\n", results.size());
        for (size_t i = 0; i < results.size(); ++i) {
            const RunResult& result = results[i];
            Print("%zu 回目: %s・おかしな所 %d 件  %s\n", i + 1, result.passed ? "最後まで回った" : (result.interrupted ? "中断" : "途中で止まった"),
                result.issueCount, result.report.empty() ? "（結果のファイル無し）" : ToUtf8(result.report).c_str());
        }
        Print("合計: おかしな所 %d 件\n", totalIssues);
    }
    Print("比べる記録: %s\n", experimentDirectory.empty() ? "保存先を取得できませんでした" : ToUtf8(experimentDirectory / "runs.csv").c_str());
    UpdateState(projectDirectory, startTime, allPassed && !interrupted);
    if (interrupted) {
        Print("バグ探しを途中で止めました\n");
        WaitForEnterIfInteractive();
        return kExitInterrupted;
    }
    // おかしな所が見つかった回があれば、コンソールから実行した時だけ、その場で再生して見るか聞く
    DWORD mode = 0;
    for (const RunResult& result : results) {
        const std::string found = result.report.empty() ? std::string() : FindReplayPath(result.report);
        if (found.empty() || !GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
            continue;
        }
        if (AskSingleChoice(kReplayPrompt, kYesChoice, kYesChoiceUpper, kReplayRetryMessage)) {
            RunOnce(gameExe, projectDirectory, false, false, (projectDirectory / fs::path(found)).wstring(), kNoSeed);
        }
        break;
    }
    WaitForEnterIfInteractive();
    if (!allPassed) {
        return kExitFailed;
    }
    return totalIssues > 0 ? kExitIssuesFound : kExitPassed;
}
