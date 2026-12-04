/** @file BugHuntOptions.cpp
 * @brief 起動先を確認し、引数と対話から回し方を決める
 */
#include "BugHuntOptions.h"
#include "TestReport.h"
#include "../Engine/core/h/AutoTest/SmokeTestExperimentLog.h"
#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <iostream>

namespace bugHunt {
namespace {
namespace fs = std::filesystem;
using engine::tests::testReport::Print;

constexpr const wchar_t* kExeFlag = L"--exe";
constexpr const wchar_t* kGameExeName = L"Game.exe";
constexpr const wchar_t* kRunsFlag = L"--runs"; // 続けて回す回数（例: --runs 5）
constexpr const wchar_t* kSeedFlag = L"--seed"; // 1回目の乱数の種（2回目からは1ずつ足す、例: --seed 100）
constexpr const wchar_t* kLanesFlag = L"--lanes"; // 同時に回すゲームの数（例: --lanes 1 で前のように1回ずつ）
constexpr int kDefaultLanes = 4; // 同時に回すゲームの数の既定（比べる手法の数と同じ、PC が重い時は --lanes で減らす）
constexpr int kMaxLanes = 8; // 同時に回すゲームの数の上限
constexpr const wchar_t* kCompareFlag = L"--compare"; // 今の手順と AI を同じ種の組で比べる
constexpr const char* kModePrompt = "何をしますか？（Enter だけならバグ探し / c なら今の手順と AI を同じ種で比べる）: ";
constexpr char kCompareChoice = 'c'; // 比べる時に入れる文字
constexpr char kCompareChoiceUpper = 'C'; // 大文字でも受け付ける
constexpr const char* kModeRetryMessage = "Enter だけか c で答えてください\n";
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
constexpr const char* kScopePrompt = "どこを回しますか？（Enter だけなら前回から変えた所だけ / a なら全部）: ";
constexpr char kAllChoice = 'a'; // 全部回す時に入れる文字
constexpr char kAllChoiceUpper = 'A'; // 大文字でも受け付ける
constexpr int kOutputDirectoryDepth = 3; // 出力先（Generated/Outputs/構成）からリポジトリの一番上までの深さ
constexpr const char* kProjectFolderName = "project";
constexpr size_t kOneCharacter = 1;
constexpr int kInvalidArguments = 1;
constexpr int kUnspecifiedRuns = 0;
constexpr int kFirstArgument = 1;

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
    for (int i{}; i < kOutputDirectoryDepth; ++i) {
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
        return kUnspecifiedRuns;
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
    return line.substr(begin, line.find_last_not_of(kInputBlanks) - begin + kOneCharacter);
}

/** @brief 回数の入力を読む（空なら1回、半角の数字だけで 1〜kMaxRuns の時だけ受け付け、それ以外は空の optional） */
std::optional<int> ParseRunCount(const std::string& text) {
    if (text.empty()) {
        return kFirstRun;
    }
    const bool digitsOnly = std::all_of(text.begin(), text.end(), [](char c) {
        return c >= '0' && c <= '9';
    });
    if (!digitsOnly || text.size() > kMaxRunDigits) {
        return std::nullopt;
    }
    const int runs = std::stoi(text);
    if (runs < kFirstRun || runs > kMaxRuns) {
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
        if (line->size() == kOneCharacter && (line->front() == choice || line->front() == choiceUpper)) {
            return true;
        }
        Print("%s", retryMessage);
    }
}

/** @brief 何回回すかを決める（--runs があればそれ、コンソールから実行した時は聞く、どちらでもなければ1回） */
int DecideRunCount() {
    const int runs = ReadRunsArgument();
    if (runs >= kFirstRun) {
        return (std::min)(runs, kMaxRuns);
    }
    DWORD mode{};
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        return kFirstRun;
    }
    // 数字以外・範囲の外を入れた時は、黙って読み替えずに聞き直す
    for (;;) {
        Print("何回回しますか？（1〜%d、Enter だけなら1回、毎回ちがう遊び方にするには bug_hunt.json の seed を 0 にしておく）: ", kMaxRuns);
        const std::optional<std::string> line = ReadInputLine();
        if (!line) {
            return kFirstRun;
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
    DWORD mode{};
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        return false;
    }
    return AskSingleChoice(kScopePrompt, kAllChoice, kAllChoiceUpper, kScopeRetryMessage);
}

/** @brief 同時に回すゲームの数（--lanes N、無ければ既定、ふだんの速さで見る時は1） */
int DecideLanes(bool realtime) {
    if (realtime) {
        return kFirstRun;
    }
    const std::wstring value = ReadOptionValue(kLanesFlag);
    if (value.empty()) {
        return kDefaultLanes;
    }
    return std::clamp(static_cast<int>(std::wcstol(value.c_str(), nullptr, kDecimalBase)), kFirstRun, kMaxLanes);
}
}

/** @brief 場所を表示用の UTF-8 の文字にする（Print は UTF-8 で受け取る） */
std::string ToUtf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

/** @brief コンソールから実行した時だけ、結果を読めるように Enter まで待つ */
void WaitForEnterIfInteractive() {
    DWORD mode{};
    if (GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode)) {
        Print("\nEnter で閉じます\n");
        std::getchar();
    }
}

/** @brief 見つけた所を再生するか聞く、y で再生、Enter だけなら再生しない、ほかの入力は聞き直す */
bool AskReplay() {
    return AskSingleChoice(kReplayPrompt, kYesChoice, kYesChoiceUpper, kReplayRetryMessage);
}

/**
 * @brief 引数を読み、足りない設定はコンソールで聞いて決める
 * @return 続けて回してよければ kExitPassed、起動先が無い時などはそのまま終える終了コード
 */
int BugHuntOptions::Read(int argc, wchar_t* argv[]) {
    const fs::path exeDirectory = ExecutableDirectory();
    // 起動先の名前は空白や日本語を含めて引数ひとつとして受け取る
    const wchar_t* exeName = kGameExeName;
    for (int i = kFirstArgument; i < argc; ++i) {
        const std::wstring argument = argv[i];
        if (argument == L"--method" || argument == L"--experiment-dir" || argument == L"--agent") {
            ++i;
            continue;
        }
        if (argument == kExeFlag) {
            if (++i >= argc || !*argv[i]) {
                Print("--exe の後に起動するファイル名を指定してください\n");
                return kInvalidArguments;
            }
            exeName = argv[i];
            break;
        }
    }
    gameExe = exeDirectory / exeName;
    projectDirectory = FindProjectDirectory(exeDirectory);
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

    realtime = HasFlag(kRealtimeFlag);
    // 再生ファイルを渡された時は、その動きを1回見せて終える（記録は書き換えない）
    replayPath = ReadOptionValue(kReplayFlag);
    const auto& arguments = engine::experimentLog::Arguments();
    method = arguments.method;
    directory = arguments.directory;
    agent = arguments.agent;
    if (!replayPath.empty()) {
        return kExitPassed;
    }
    // 比べる時は全部のステージを、手法ごとに同じ種の組で回す
    DWORD consoleMode{};
    compare = HasFlag(kCompareFlag)
        || (GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &consoleMode) && AskSingleChoice(kModePrompt, kCompareChoice, kCompareChoiceUpper, kModeRetryMessage));
    if (compare) {
        Print("今の手順・AI の操作でいつもでたらめ・表の Q 学習・ネットの Q 学習を同じ種で1組ずつ回します、次の回数は手法ごとの回数です\n");
    }
    runCount = DecideRunCount();
    all = compare || DecideRunScope();
    seed = ReadSeedArgument();
    lanes = DecideLanes(realtime);
    return kExitPassed;
}
} // namespace bugHunt
