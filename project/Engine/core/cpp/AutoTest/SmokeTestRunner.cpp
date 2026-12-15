/**
 * @file SmokeTestRunner.cpp
 * @brief 自動テストプレイの手順の読み込み・実行・不具合の記録・結果の書き出しを実装するファイル
 */
#include "SmokeTestRunner.h"
#include "SmokeTestExperimentLog.h"
#include "StringUtility.h"
#include "TestCoverage.h"
#include "CrashBreadcrumbs.h"
#include "DirectXCommon.h"
#include "FrameProfiler.h"
#include "EngineConstants.h"
#include "Input.h"
#include "JsonHelper.h"
#include "Logger.h"
#include "RandomSeed.h"
#include "TestCoverage.h"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <crtdbg.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

namespace engine {
namespace {
constexpr const wchar_t* kCommandLineFlag = L"--smoke-test";
constexpr DWORD kCheckWithoutWaiting = 0; // イベントの状態だけを調べる待ち時間
constexpr size_t kFirstStepNumber = 1; // 報告での最初の手順番号
constexpr int kAsyncKeyHeldBit = 0x8000; // GetAsyncKeyStateで、今押されていることを表すビット
constexpr const wchar_t* kStopEventOption = L"--stop-event"; // 起動役が渡す中断イベントの名前
constexpr const wchar_t* kBugHuntFlag = L"--bug-hunt";
constexpr const wchar_t* kScriptOption = L"--script"; // 手順の表を別の場所から読む時に続けて場所を書く
constexpr const wchar_t* kReplayOption = L"--replay"; // 再生ファイルから同じ動きをもう一度見る時に、続けて場所を書く
constexpr const wchar_t* kAllowInputFlag = L"--allow-input"; // 自動テストの間も本物の入力を使う（同じ動きの再現はできなくなる）
constexpr float kDefaultReplayLeadSeconds = 10.0f; // 再生で、見つけた所のこれだけ手前からふつうの速さにする
constexpr float kDefaultReplayAfterSeconds = 5.0f; // 再生で見つけた所の後これだけ見せてから終える
constexpr const wchar_t* kAllFlag = L"--all"; // 前回の記録に関係なく全部遊ぶ
constexpr const wchar_t* kSpeedOption = L"--update-speed"; // 手順の表のspeedと前に選んだ速さの代わりに使う速さ、続けて数を書く
constexpr const wchar_t* kRunLabelOption = L"--run-label"; // 結果のファイル名の後ろに付ける印、続けて英数字を書く
constexpr const wchar_t* kSeedOption = L"--seed"; // 手順の表のseedの代わりに使う種、続けて数を書く
constexpr int kSeedRadix = 10; // 種を10進数で読む
constexpr const char* kAgentModelFolder = "models"; // 比べる記録の場所の中で、AIの学んだ中身を置くフォルダ
constexpr const char* kAgentSnapshotFolder = "smoke_test/agent_models"; // 再生のために始めた時の学んだ中身を写しておくフォルダ
constexpr const char* kAgentModelExtension = ".bin"; // 学んだ中身のファイルの拡張子
constexpr uint32_t kAgentSeedSalt = 0x9E3779B9u; // AIの乱数を手順の乱数と別の並びにするために種に混ぜる数
constexpr const wchar_t* kRealtimeFlag = L"--realtime";
constexpr const wchar_t* kSpeedWindowOption = L"--speed-window"; // 速さのキーを読む窓（起動役のコンソール）、続けて窓の番号を書く
constexpr int kDecimalBase = 10; // 窓の番号を読む時の進数
constexpr float kDefaultTimeoutSeconds = 20.0f;
constexpr float kDefaultIntervalSeconds = 0.5f;
constexpr float kDefaultSettleSeconds = 0.5f;
constexpr float kDefaultRandomHoldSeconds = 0.4f;
constexpr float kDefaultRandomChance = 0.35f;
constexpr float kHitchSeconds = 1.0f; // 画面が落ち着いている時に1フレームでこれ以上かかったら固まりかけとみなす
constexpr int kMaxRepeatDepth = 4; // 繰り返しの入れ子の深さの上限（書き間違いで無限に展開しないように）
constexpr int kMillisecondsPerSecond = 1000;

/** @brief 秒をフレーム数に直す（少なくとも1フレーム） */
int SecondsToFrames(float seconds) {
    return (std::max)(1, static_cast<int>(std::lround(seconds / engineConstants::kFrameDeltaTime)));
}

/** @brief 手順の説明（報告とパンくずに出す） */
std::string Describe(const nlohmann::json& step) {
    std::string text = step.value("action", std::string("?"));
    for (const char* key : { "scene", "key", "seconds", "text" }) {
        const auto found = step.find(key);
        if (found != step.end()) {
            text += std::string(" ") + key + "=" + (found->is_string() ? found->get<std::string>() : found->dump());
        }
    }
    for (const char* key : { "keys", "hold" }) {
        const auto found = step.find(key);
        if (found != step.end()) {
            text += std::string(" ") + key + "=" + found->dump();
        }
    }
    return text;
}

/** @brief テスト中はassertやabortのダイアログで止まらないようにする（止まると無人で回せないため、報告はCrashHandlerが書く） */
void SuppressErrorDialogs() {
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_DEBUG);
}

/** @brief コマンド引数のoptionNameの後ろに書いた値を取り出す（無ければ空、空白を含む場所は""で囲む） */
std::wstring WideOptionValue(const std::wstring& commandLine, const wchar_t* optionName) {
    const size_t option = commandLine.find(optionName);
    if (option == std::wstring::npos) {
        return {};
    }
    size_t begin = commandLine.find_first_not_of(L' ', option + std::wcslen(optionName));
    if (begin == std::wstring::npos) {
        return {};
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

/** @brief コマンド引数の値をUTF-8で返す */
std::string OptionValue(const std::wstring& commandLine, const wchar_t* optionName) {
    const std::wstring wide = WideOptionValue(commandLine, optionName);
    if (wide.empty()) {
        return std::string();
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>((std::max)(length, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), utf8.data(), length, nullptr, nullptr);
    return utf8;
}

/** @brief 手順の表に書いた監視の決め事を読む、書いていない項目は監視の初期値のまま返す */
SmokeTestMonitors::Settings MonitorSettingsFromScript(const nlohmann::json& script) {
    SmokeTestMonitors::Settings monitorSettings;
    monitorSettings.updateSpikeMs = script.value("updateSpikeMs", monitorSettings.updateSpikeMs);
    monitorSettings.slowUpdateMs = script.value("slowUpdateMs", monitorSettings.slowUpdateMs);
    monitorSettings.memoryGrowthMb = script.value("memoryGrowthMb", monitorSettings.memoryGrowthMb);
    monitorSettings.maxScreenshots = script.value("maxScreenshots", monitorSettings.maxScreenshots);
    return monitorSettings;
}

/** @brief 手順の表に書いた画面の見た目の監視の決め事を読む、割合と大きさは使える範囲に収めて返す */
SmokeTestScreenAudit::Settings AuditSettingsFromScript(const nlohmann::json& script) {
    SmokeTestScreenAudit::Settings auditSettings;
    auditSettings.intervalSeconds = script.value("screenAuditSeconds", auditSettings.intervalSeconds);
    auditSettings.blownOutRatio = script.value("blownOutRatio", auditSettings.blownOutRatio);
    auditSettings.blownOutSamples = script.value("blownOutSamples", auditSettings.blownOutSamples);
    auditSettings.textContrastMin = script.value("textContrastMin", auditSettings.textContrastMin);
    auditSettings.textSamples = script.value("textSamples", auditSettings.textSamples);
    auditSettings.overflowTolerance = (std::max)(0.0f, script.value("overflowTolerance", auditSettings.overflowTolerance));
    auditSettings.panelOverlapRatio = std::clamp(script.value("panelOverlapRatio", auditSettings.panelOverlapRatio), 0.0f, 1.0f);
    auditSettings.panelMinSide = (std::max)(0.0f, script.value("panelMinSide", auditSettings.panelMinSide));
    auditSettings.panelMinAlpha = std::clamp(script.value("panelMinAlpha", auditSettings.panelMinAlpha), 0.0f, 1.0f);
    return auditSettings;
}

/** @brief 印から英数字と_と- だけを順に残した文字列を返す、ファイル名にそのまま使える */
std::string SanitizeRunLabel(const std::string& label) {
    std::string sanitized;
    for (const char c : label) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') {
            sanitized.push_back(c);
        }
    }
    return sanitized;
}
} // namespace

/** @brief 手順の表の場所をコマンド引数から決める */
std::string SmokeTestRunner::ScriptPathFromCommandLine(const std::wstring& commandLine, const SmokeTestConfig& config) {
    if (commandLine.find(kBugHuntFlag) != std::wstring::npos) {
        const std::string custom = OptionValue(commandLine, kScriptOption);
        return custom.empty() ? config.bugHuntScriptPath : custom;
    }
    if (commandLine.find(kCommandLineFlag) != std::wstring::npos) {
        return config.defaultScriptPath;
    }
    return std::string();
}

/** @brief 自動テストで起動していれば乱数の元の種を決める */
void SmokeTestRunner::ApplySeedFromCommandLine(const SmokeTestGame& game) {
    const std::wstring commandLine = experimentLog::Arguments().remaining;
    // 種を書いてあるファイル（再生ファイルか手順の表）を決める、どちらも無ければ自動テストではない
    std::string seedSource = OptionValue(commandLine, kReplayOption);
    if (seedSource.empty()) {
        seedSource = ScriptPathFromCommandLine(commandLine, game.GetConfig());
    }
    if (seedSource.empty()) {
        return;
    }
    const nlohmann::json file = JsonHelper::Load(seedSource);
    uint32_t seed = file.is_object() ? file.value("seed", 0u) : 0u;
    // 再生でない時は、起動役が渡した種を手順の表の種より優先する（手法を変えても同じ種で比べるため）
    const std::string seedOption = OptionValue(commandLine, kSeedOption);
    if (!seedOption.empty() && OptionValue(commandLine, kReplayOption).empty()) {
        seed = static_cast<uint32_t>(std::strtoul(seedOption.c_str(), nullptr, kSeedRadix));
    }
    // 0なら毎回変える（決めた種は報告と再生ファイルに残るので、あとで同じ動きを試せる）
    if (seed == 0) {
        seed = std::random_device {}();
    }
    // 元の種の0は決まっていない印なので使わない
    if (seed == 0) {
        seed = 1;
    }
    sStartSeed = seed;
    engine::RandomSeed::SetBase(seed);
}

/** @brief コマンド引数に--smoke-testか--bug-huntか--replayがあれば手順を読み込んで始める */
bool SmokeTestRunner::StartIfRequested(engine::Input* input, engine::DirectXCommon* dxCommon, SmokeTestGame& game) {
    game_ = &game;
    config_ = game.GetConfig();
    const std::wstring commandLine = experimentLog::Arguments().remaining;
    nlohmann::json script;
    if (!LoadScript(commandLine, script)) {
        return false;
    }
    input_ = input;
    dxCommon_ = dxCommon;
    if (!script.is_object() || !script.contains("steps")) {
        Logger::LogError("[SmokeTest] 手順のファイルを読めませんでした: " + scriptPath_);
        return false;
    }
    ApplyScriptOptions(commandLine, script);
    game_->LoadSettings(script);
    ApplyStartSpeed(commandLine, script);
    PrepareSteps(commandLine, script);
    StartMonitors(commandLine, script);
    game_->OnStart();
    ResetRunState();
    LogRunStart();
    if (!OpenStopEvent(commandLine)) {
        return true;
    }
    CrashBreadcrumbs::Add("smoke", "自動テスト開始");
    return true;
}

/** @brief 再生ファイルか手順の表から手順を読んでscriptに入れる、replayPath_とscriptPath_を決め、読めなければfalseを返す */
bool SmokeTestRunner::LoadScript(const std::wstring& commandLine, nlohmann::json& script) {
    // 再生の時は、再生ファイルに入れておいた手順の表を使う（あとで表を書き換えても同じ手順になる）
    replayPath_ = OptionValue(commandLine, kReplayOption);
    if (!replayPath_.empty()) {
        if (!replay_.Load(replayPath_)) {
            Logger::LogError("[SmokeTest] 再生ファイルを読めませんでした: " + replayPath_);
            return false;
        }
        script = replay_.Data().script;
        scriptPath_ = replay_.Data().scriptPath;
    } else {
        scriptPath_ = ScriptPathFromCommandLine(commandLine, config_);
        if (scriptPath_.empty()) {
            return false;
        }
        script = JsonHelper::Load(scriptPath_);
    }
    return true;
}

/** @brief AIの学び方をscriptに書き込んでから表を覚え、速さの窓と種とバグ探しの状態を決める */
void SmokeTestRunner::ApplyScriptOptions(const std::wstring& commandLine, nlohmann::json& script) {
    // AIに任せる時は学び方を手順の表に書き込む（再生ファイルに表ごと残るので、再生でも同じ学び方になる）
    const auto& agentOption = experimentLog::Arguments().agent;
    if (agentOption && replayPath_.empty()) {
        script["agent"]["learner"] = StringUtility::ConvertString(*agentOption);
        script["agent"]["replaceExploration"] = true;
    }
    agentReplacesExploration_ = script.contains("agent") && script["agent"].value("replaceExploration", false);
    script_ = script;
    realtimeRequested_ = commandLine.find(kRealtimeFlag) != std::wstring::npos;
    // 起動役のコンソールが前に出ていても速さのキーを読めるよう、その窓を覚える
    const std::string speedWindow = OptionValue(commandLine, kSpeedWindowOption);
    launcherWindow_ = reinterpret_cast<void*>(static_cast<uintptr_t>(std::strtoull(speedWindow.c_str(), nullptr, kDecimalBase)));
    settleFrames_ = SecondsToFrames(script.value("settleSeconds", kDefaultSettleSeconds));
    // 種は起動の最初に決めてある（ApplySeedFromCommandLine）、呼ばれていなければここで決める
    seed_ = sStartSeed != 0 ? sStartSeed : script.value("seed", 0u);
    if (seed_ == 0) {
        seed_ = std::random_device {}();
    }
    rng_.seed(seed_);
    bugHunt_ = replay_.IsPlaying() ? replay_.Data().bugHunt : commandLine.find(kBugHuntFlag) != std::wstring::npos;
    if (bugHunt_ && !replay_.IsPlaying()) {
        const std::lock_guard<std::mutex> lock(sIssueMutex);
        experimentStart_ = std::chrono::steady_clock::now();
        experimentMetrics_.clear();
        sActiveBugHunt = this;
    }
}

/** @brief 手順の表と前に選んだ速さと起動引数から始める速さを決め、題名に出す */
void SmokeTestRunner::ApplyStartSpeed(const std::wstring& commandLine, const nlohmann::json& script) {
    // 描くのを間引いて速く回す（ゲームの時間は1回ごとに決まった長さだけ進むので、何回進めても動きは同じ）
    updatesPerDraw_ = std::clamp(script.value("speed", 1), 1, kMaxUpdatesPerDraw);
    // 前に速さのキーで選んだ速さがあれば、手順の表のspeedよりそちらで始める（速さを変えても動きは同じ）
    ApplyRememberedSpeed();
    // 起動役が速さを決めた時はそれを使う（比べる時はいつも一番速く回す）
    if (const std::string speed = OptionValue(commandLine, kSpeedOption); !speed.empty() && replayPath_.empty()) {
        updatesPerDraw_ = std::clamp(static_cast<int>(std::strtol(speed.c_str(), nullptr, kDecimalBase)), 1, kMaxUpdatesPerDraw);
        realtimeRequested_ = commandLine.find(kRealtimeFlag) != std::wstring::npos;
    }
    ShowSpeedInTitle();
}

/** @brief 回す所と技の表と手順をsteps_に用意して本物の入力と再生の進め方を決める */
void SmokeTestRunner::PrepareSteps(const std::wstring& commandLine, const nlohmann::json& script) {
    // バグ探しの時は、前回の記録から変えた所だけを遊ぶ（再生の時は、記録した時と同じ所を回す）
    if (bugHunt_) {
        PrepareChanges(commandLine, replay_.IsPlaying() ? &replay_.Data().selection : nullptr);
    }
    LoadMonkeyMoves(script.value("monkeyMoves", nlohmann::json::array()));
    steps_.clear();
    AppendSteps(script["steps"], 0);
    SuppressErrorDialogs();
    // 本物の入力を切り、人の操作が混ざらないようにする（混ざると同じ動きを再現できない）
    if (commandLine.find(kAllowInputFlag) == std::wstring::npos) {
        input_->SetPhysicalInputEnabled(false);
    }
    // 再生の時は見つけた所の少し手前まで速回しで進める
    if (replay_.IsPlaying()) {
        replayTargetFrame_ = replay_.TargetFrame();
        replayLeadFrames_ = static_cast<uint64_t>(SecondsToFrames(script.value("replayLeadSeconds", kDefaultReplayLeadSeconds)));
        replayAfterFrames_ = static_cast<uint64_t>(SecondsToFrames(script.value("replayAfterSeconds", kDefaultReplayAfterSeconds)));
    }
}

/** @brief 印とrunTag_を決めて監視と画面の見た目の監視と生存の知らせを始める、steps_を用意した後に呼ぶ */
void SmokeTestRunner::StartMonitors(const std::wstring& commandLine, const nlohmann::json& script) {
    // ゲームの中身とは別の監視を始める（決め事は手順の表で変えられる）
    SmokeTestMonitors::Settings monitorSettings = MonitorSettingsFromScript(script);
    // ファイル名に使えるよう、印は英数字と_と- だけにする
    sRunLabel = SanitizeRunLabel(OptionValue(commandLine, kRunLabelOption));
    runTag_ = std::filesystem::path(ReportPath(replay_.IsPlaying() ? "replay_view" : "run", "txt")).stem().string();
    monitors_.Start(dxCommon_, monitorSettings, runTag_);
    ConfigureAgent();
    // 画面を間を空けて写し取り、白飛びと文字の見づらさを調べる（決め事は手順の表で変えられる）
    SmokeTestScreenAudit::Settings auditSettings = AuditSettingsFromScript(script);
    screenAudit_.Start(dxCommon_, auditSettings, static_cast<uint64_t>(SecondsToFrames(auditSettings.intervalSeconds)));
    sMonitors = &monitors_;
    sMainThread = std::this_thread::get_id();
    heartbeat_.Start();
    heartbeat_.Beat(totalFrames_, "最初の手順を始める前");
}

/** @brief 走っている印を立てて不具合の記録と手順の位置と切り替え回数を最初に戻す */
void SmokeTestRunner::ResetRunState() {
    running_ = true;
    sActive = true;
    sIssues.clear();
    stepIndex_ = 0;
    stepFrame_ = 0;
    lastSwitchCount_ = game_->GetSceneSwitchCount();
    switchCountAtStep_ = lastSwitchCount_;
}

/** @brief 再生の見せ所と始めた時の決め事と回す所を報告とログに書く */
void SmokeTestRunner::LogRunStart() {
    if (replay_.IsPlaying()) {
        log_.push_back("再生: " + replayPath_ + "（frame " + std::to_string(replayTargetFrame_) + " で見つけた所を見せる）");
    }
    Logger::LogInfo("[SmokeTest] 自動テストを始めます（" + scriptPath_ + "、手順 " + std::to_string(steps_.size())
        + " 個、種 " + std::to_string(seed_) + "、速さ " + std::to_string(updatesPerDraw_) + " 倍）");
    if (bugHunt_) {
        Logger::LogInfo("[SmokeTest] 回す所: " + changes_.Summary());
        log_.push_back("回す所: " + changes_.Summary());
    }
}

/** @brief バグ探しで起動役が名前を渡していれば中断イベントを開く、開けずに失敗として終えた時だけfalseを返す */
bool SmokeTestRunner::OpenStopEvent(const std::wstring& commandLine) {
    if (bugHunt_ && !replay_.IsPlaying()) {
        const std::wstring name = WideOptionValue(commandLine, kStopEventOption);
        if (!name.empty()) {
            stopEvent_ = OpenEventW(SYNCHRONIZE, FALSE, name.c_str());
            if (!stopEvent_) {
                Fail("中断イベントを開けませんでした");
                return false;
            }
        }
    }
    return true;
}

/** @brief キーの名前の配列を、押せるキーの番号へ直す（Escなど押せないキーは飛ばす） */
std::vector<uint8_t> SmokeTestRunner::ParseKeys(const nlohmann::json& names) {
    std::vector<uint8_t> keys;
    std::vector<std::string> keyNames;
    if (names.is_string()) {
        keyNames.push_back(names.get<std::string>());
    } else if (names.is_array()) {
        for (const nlohmann::json& name : names) {
            if (name.is_string()) {
                keyNames.push_back(name.get<std::string>());
            }
        }
    }
    for (const std::string& name : keyNames) {
        const BYTE key = engine::Input::KeyFromName(name);
        // Escはゲームを閉じてしまうので押させない
        if (key == 0 || key == DIK_ESCAPE) {
            Logger::LogWarning("[SmokeTest] 押せないキーを飛ばしました: " + name);
            continue;
        }
        keys.push_back(key);
    }
    return keys;
}

/** @brief JSONの手順の配列を、繰り返しを展開しながらsteps_へ積む */
void SmokeTestRunner::AppendSteps(const nlohmann::json& steps, int depth) {
    if (!steps.is_array() || depth > kMaxRepeatDepth) {
        return;
    }
    for (const nlohmann::json& value : steps) {
        if (!value.is_object()) {
            continue;
        }
        const std::string action = value.value("action", std::string());
        // 繰り返しはここで展開して、実行時は平らな手順として扱う
        if (action == "repeat") {
            const int count = (std::max)(0, value.value("count", 1));
            for (int i = 0; i < count; ++i) {
                SmokeTestStep mark;
                mark.action = "mark";
                mark.raw = value;
                mark.label = "繰り返し " + std::to_string(i + 1) + "/" + std::to_string(count) + " 回目";
                steps_.push_back(mark);
                AppendSteps(value.value("steps", nlohmann::json::array()), depth + 1);
            }
            continue;
        }
        SmokeTestStep step;
        step.action = action;
        step.label = Describe(value);
        step.scene = value.value("scene", std::string());
        step.frames = SecondsToFrames(value.value("seconds", 0.0f));
        step.timeoutFrames = SecondsToFrames(value.value("timeout", kDefaultTimeoutSeconds));
        const float defaultInterval = action == "random" ? kDefaultRandomHoldSeconds : kDefaultIntervalSeconds;
        step.intervalFrames = SecondsToFrames(value.value("interval", defaultInterval));
        step.chance = value.value("chance", kDefaultRandomChance);
        step.expectProgress = value.value("expectProgress", false);
        step.sameStage = value.value("sameStage", false);
        step.raw = value;
        step.moveNames = value.value("moves", std::vector<std::string>());
        if (value.contains("key")) {
            step.keys = ParseKeys(value["key"]);
        }
        if (value.contains("keys")) {
            const std::vector<uint8_t> more = ParseKeys(value["keys"]);
            step.keys.insert(step.keys.end(), more.begin(), more.end());
        }
        if (value.contains("hold")) {
            step.holdKeys = ParseKeys(value["hold"]);
        }
        if (action == "mark") {
            step.label = value.value("text", std::string("目印"));
        }
        // AIと比べる時は、ステージの中で自由に遊ぶ区間（押し続けるキーが無いランダム探索）を同じ長さだけAIに任せる
        // 右へ進み続ける区間は手順のまま残すので、先へ進む部分は手法によらず同じになる
        if (agentReplacesExploration_ && (action == "random" || action == "monkey") && step.sameStage && step.holdKeys.empty()) {
            step.action = "agent";
            step.label = "AI に任せる（元は " + step.label + "）";
        }
        steps_.push_back(std::move(step));
    }
}

/** @brief 手順を1フレーム進める */
bool SmokeTestRunner::Update() {
    if (!running_) {
        return false;
    }
    if (finished_) {
        return true;
    }
    if (HandleInterruptRequest()) {
        return true;
    }
    UpdateSpeedKeys();
    ++totalFrames_;
    sFrame = totalFrames_;
    heartbeat_.Beat(totalFrames_, sContext);
    const uint32_t switchCount = TrackSceneSwitch();
    TickMonitors();
    UpdateCheckpoint();
    if (UpdateReplay()) {
        return true;
    }
    CheckFrameHitch();
    game_->OnFrame();
    ConfirmStageEntry(switchCount);

    if (stepIndex_ >= steps_.size()) {
        ReleaseKeys();
        sExpectProgress = false;
        Finish();
        WriteReport(Outcome::kPassed, "");
        return true;
    }
    return RunCurrentStep(switchCount);
}

/** @brief 起動役の中断イベントかゲームの窓でのEscを見つけたらバグ探しを中断する、中断した時はtrueを返す */
bool SmokeTestRunner::HandleInterruptRequest() {
    if (stopEvent_ && WaitForSingleObject(stopEvent_, kCheckWithoutWaiting) == WAIT_OBJECT_0) {
        InterruptActiveBugHunt("起動役からの中断操作");
        return true;
    }
    // バグ探しの間は本物の入力を切っているので、ゲームの窓が前にある時のEscはWindowsから直接読む
    const bool escapeHeld = input_ != nullptr && GetForegroundWindow() == input_->GetWindowHandle()
        && (GetAsyncKeyState(VK_ESCAPE) & kAsyncKeyHeldBit) != 0;
    if (sActiveBugHunt == this && escapeHeld) {
        InterruptActiveBugHunt("Esc キーで終了");
        return true;
    }
    return false;
}

/** @brief 画面の切り替え回数を見て落ち着くまでのフレーム数を数え直すか進める、今の切り替え回数を返す */
uint32_t SmokeTestRunner::TrackSceneSwitch() {
    // 画面が切り替わったら、落ち着くまでの数え直しを始める
    const uint32_t switchCount = game_->GetSceneSwitchCount();
    if (switchCount != lastSwitchCount_) {
        lastSwitchCount_ = switchCount;
        framesSinceSwitch_ = 0;
    } else {
        ++framesSinceSwitch_;
    }
    return switchCount;
}

/** @brief 更新の重さとプールと画面の見た目の監視を1フレーム進める、TrackSceneSwitchの後に呼ぶ */
void SmokeTestRunner::TickMonitors() {
    // 1回の更新の重さを数え、プールが溢れていないかを見る
    const bool settled = !game_->IsChangingScene() && framesSinceSwitch_ >= settleFrames_;
    monitors_.EndUpdate(settled, game_->GetCurrentSceneName());
    monitors_.CheckPools(totalFrames_);
    // 選ぶ画面で後ろを暗くしている間は、落ち着いていない時と同じく見やすさを調べない
    screenAudit_.Tick(settled && !game_->IsBackgroundDimmed(), game_->GetCurrentSceneName());
}

/** @brief 再生中は状態の指紋を記録と比べてずれを不具合として残す、再生でなければ指紋を記録する */
void SmokeTestRunner::UpdateCheckpoint() {
    // 状態の指紋: 再生の時は記録と比べ、そうでなければ残す
    if (replay_.IsPlaying()) {
        if (const std::optional<std::string> divergence = replay_.VerifyCheckpoint(totalFrames_, *game_)) {
            ReportIssue("再現のずれ", "状態の指紋", *divergence);
        }
    } else {
        replay_.RecordCheckpoint(totalFrames_, *game_);
    }
}

/** @brief 待っていたステージが落ち着いたらステージの中にいる印とswitchCountを覚え、メモリの量を測る */
void SmokeTestRunner::ConfirmStageEntry(uint32_t switchCount) {
    // 手順で入ったステージが落ち着いたら、その時の切り替え回数を覚える（以後に変わったらステージを出たとみなす）
    if (pendingStageEntry_ && IsSettledOn(config_.stageScene)) {
        pendingStageEntry_ = false;
        inStage_ = true;
        stageSwitchCount_ = switchCount;
        // 入るたびにメモリの量を測り、出入りで増え続けていないかを見る
        monitors_.OnStageEntered(game_->GetStageLabel());
    }
}

/** @brief 今の手順を飛ばすか1フレーム進め、終わったら記録して次の手順へ移る、自動テストを終えたらtrueを返す */
bool SmokeTestRunner::RunCurrentStep(uint32_t switchCount) {
    game_->BeforeAction();
    const SmokeTestStep& step = steps_[stepIndex_];
    if (stepFrame_ == 0) {
        switchCountAtStep_ = switchCount;
        sExpectProgress = step.expectProgress;
        CrashBreadcrumbs::Add("smoke", "手順 " + std::to_string(stepIndex_ + 1) + ": " + step.label);
    }
    sContext = "手順 " + std::to_string(stepIndex_ + 1) + "（" + step.label + "）画面 " + game_->GetCurrentSceneName()
        + game_->GetContextSuffix(step);
    // ステージの中だけの手順は、自分でクリアした・やられてリトライした等で画面が変わっていたら飛ばして次のステージへ進む
    // 変えていないステージを飛ばしている間は、ステージに入るのを待つ手順も飛ばす
    const bool skippedStage = skippingStage_ && (step.sameStage || (step.action == "waitScene" && step.scene == config_.stageScene));
    const bool skipped = skippedStage || (step.sameStage && HasLeftStage());
    const bool done = skipped || UpdateStep(step);
    game_->AfterAction(step);
    if (finished_) {
        return true;
    }
    ++stepFrame_;
    if (done) {
        log_.push_back((skipped ? "--  手順 " : "OK  手順 ") + std::to_string(stepIndex_ + 1) + " (" + std::to_string(stepFrame_) + " フレーム): " + step.label
            + (skippedStage ? "（変えていないステージなので飛ばした）" : (skipped ? "（ステージから画面が変わったので飛ばした）" : "")));
        ReleaseKeys();
        sExpectProgress = false;
        screenAudit_.CancelLayout();
        // 途中で飛ばした計測は場所が変わって比べられないので捨てる
        perf_.Cancel();
        game_->OnStepFinished();
        ++stepIndex_;
        stepFrame_ = 0;
    }
    return false;
}

/** @brief 今の手順を待つ上限を超えていたら失敗にする */
void SmokeTestRunner::FailIfTimedOut(const SmokeTestStep& step) {
    if (stepFrame_ < step.timeoutFrames) {
        return;
    }
    Fail("止まりました: " + step.label + "（" + std::to_string(step.timeoutFrames) + " フレーム待っても進まない、今の画面は "
        + game_->GetCurrentSceneName() + "）");
}

/** @brief 画面の切り替わりを待つ手順を1フレーム進める（待つ手順でなければ何も返さない） */
std::optional<bool> SmokeTestRunner::UpdateWaitStep(const SmokeTestStep& step) {
    if (step.action == "waitScene") {
        if (IsSettledOn(step.scene)) {
            return true;
        }
        FailIfTimedOut(step);
        return false;
    }
    if (step.action == "waitSettled") {
        // どの画面でもよいので切り替えが落ち着くまで待つ
        if (!game_->IsChangingScene() && framesSinceSwitch_ >= settleFrames_) {
            return true;
        }
        FailIfTimedOut(step);
        return false;
    }
    if (step.action == "waitSceneChange") {
        const bool changed = game_->GetSceneSwitchCount() != switchCountAtStep_
            && framesSinceSwitch_ >= settleFrames_ && !game_->IsChangingScene();
        if (changed) {
            return true;
        }
        FailIfTimedOut(step);
        return false;
    }
    return std::nullopt;
}

/** @brief 決まったキーを押す手順を1フレーム進める（キーを押す手順でなければ何も返さない） */
std::optional<bool> SmokeTestRunner::UpdateKeyStep(const SmokeTestStep& step) {
    if (step.action == "pressUntilScene") {
        if (IsSettledOn(step.scene)) {
            return true;
        }
        // 間隔ごとに1フレームだけ押して、押した瞬間の判定を毎回起こす
        const bool press = stepFrame_ % step.intervalFrames == 0;
        for (const uint8_t key : step.keys) {
            InjectKey(key, press);
        }
        FailIfTimedOut(step);
        return false;
    }
    if (step.action == "press") {
        // 1フレーム目に押して2フレーム目に離す（押した瞬間の判定が1回だけ起きる）
        for (const uint8_t key : step.keys) {
            InjectKey(key, stepFrame_ == 0);
        }
        return stepFrame_ >= 1;
    }
    if (step.action == "hold") {
        for (const uint8_t key : step.keys) {
            InjectKey(key, true);
        }
        return stepFrame_ + 1 >= step.frames;
    }
    return std::nullopt;
}

/** @brief 今の手順を1フレーム進める（終わったらtrue） */
bool SmokeTestRunner::UpdateStep(const SmokeTestStep& step) {
    if (const std::optional<bool> waited = UpdateWaitStep(step)) {
        return *waited;
    }
    if (const std::optional<bool> pressed = UpdateKeyStep(step)) {
        return *pressed;
    }
    if (step.action == "agent") {
        return UpdateAgent(step);
    }
    if (step.action == "random") {
        return UpdateRandom(step);
    }
    if (step.action == "monkey") {
        return UpdateMonkey(step);
    }
    if (step.action == "measure") {
        return UpdateMeasure(step);
    }
    if (step.action == "wait") {
        return stepFrame_ + 1 >= step.frames;
    }
    if (step.action == "changeScene") {
        game_->ChangeScene(step.scene);
        return true;
    }
    if (step.action == "mark") {
        Logger::LogInfo("[SmokeTest] " + step.label);
        return true;
    }
    bool done = false;
    if (game_->UpdateAction(step, done)) {
        return done;
    }
    Fail("知らない手順です: " + step.label + "（手順の表の action を確認してください）");
    return false;
}

/** @brief 立ったまま決まった長さだけ重さを測る */
bool SmokeTestRunner::UpdateMeasure(const SmokeTestStep& step) {
    const bool done = stepFrame_ + 1 >= step.frames;
    // 再生は動きを見せるだけなので測らず記録した時と同じ長さだけ待つ
    if (replay_.IsPlaying()) {
        return done;
    }
    if (stepFrame_ == 0) {
        perf_.Begin(game_->GetStageLabel() + " " + step.raw.value("name", std::string("重さ")));
    }
    // 等速では画面を出すまでの待ちが入り速回しの時の記録と比べられない
    if (WantsRealtime()) {
        perf_.Cancel();
    }
    if (done && !perf_.End()) {
        AddLog("    重さを測れなかった（等速で回しているか、描いた回数が足りない）");
    }
    return done;
}

/** @brief 手順にAIの区間があれば、AIの決め事と学んだ中身の場所を用意する */
void SmokeTestRunner::ConfigureAgent() {
    const bool hasAgentStep = std::any_of(steps_.begin(), steps_.end(), [](const SmokeTestStep& step) { return step.action == "agent"; });
    if (!hasAgentStep) {
        return;
    }
    nlohmann::json& settings = script_["agent"];
    if (!settings.is_object()) {
        settings = nlohmann::json::object();
    }
    playtestAgent::AgentSettings defaults;
    defaults.Load(settings);
    // 学んだ中身は比べる記録と同じ場所に、学び方ごとに1つ置き、回すたびに続きから学ぶ
    std::filesystem::path modelDirectory = experimentLog::Directory(std::filesystem::current_path());
    modelDirectory = modelDirectory.empty() ? std::filesystem::path(kAgentSnapshotFolder) : modelDirectory / kAgentModelFolder;
    const std::filesystem::path modelPath = modelDirectory / (defaults.learner + kAgentModelExtension);
    const uint32_t agentSeed = seed_ ^ kAgentSeedSalt;
    if (replay_.IsPlaying()) {
        // 再生の時は、記録した時に始めた中身の写しから同じように学び直す（保存はしない）
        const std::string startModel = settings.value("startModel", std::string());
        agent_.Configure(settings, modelPath, startModel.empty() ? std::filesystem::path() : std::filesystem::path(startModel), false, agentSeed);
        return;
    }
    // 始めた時の中身を写しておき、再生ファイルの表に場所を書く（再生ファイルを書かなかったら最後に消す）
    std::error_code error;
    settings["startModel"] = std::string();
    if (std::filesystem::exists(modelPath, error)) {
        std::filesystem::create_directories(kAgentSnapshotFolder, error);
        const std::filesystem::path snapshot = std::filesystem::path(kAgentSnapshotFolder) / (runTag_ + "_" + defaults.learner + kAgentModelExtension);
        if (std::filesystem::copy_file(modelPath, snapshot, std::filesystem::copy_options::overwrite_existing, error)) {
            agentSnapshot_ = snapshot.generic_string();
            settings["startModel"] = agentSnapshot_;
        }
    }
    agent_.Configure(settings, modelPath, modelPath, true, agentSeed);
    // 学んだ中身を読むのは最初の判断の時なので、その重さを監視に数えないよう読むのはここではしない
}

/** @brief AIの操作を選ぶ（ゲームから状態と報酬の元を集めてAIに渡す） */
size_t SmokeTestRunner::ChooseAgentAction() {
    if (!agent_.IsConfigured()) {
        return std::uniform_int_distribution<size_t>(0, agentActions_.size() - 1)(rng_);
    }
    // 画面が切り替わったら新しいステージ（やられてやり直した時も含む）として、初めて進んだ所の目安を戻す
    const uint32_t switches = game_->GetSceneSwitchCount();
    if (switches != agentSwitchCount_) {
        agentSwitchCount_ = switches;
        agent_.NewEpisode();
    }
    std::vector<float> state;
    game_->ObserveAgentState(state);
    playtestAgent::AgentSignals signals;
    signals.progress = game_->GetAgentProgress();
    signals.coveredCount = testCoverage::CoveredCount();
    signals.hotspotCount = game_->GetAgentHotspotCount();
    {
        const std::lock_guard<std::mutex> lock(sIssueMutex);
        signals.issueCount = sIssues.size();
    }
    const bool firstDecision = !agentUsed_;
    agentUsed_ = true;
    const size_t action = agent_.Decide(state, agentActions_.size(), signals);
    // 最初の判断では学んだ中身のファイルを読むので、その重さを自動テスト自身の物として監視から外す
    if (firstDecision) {
        ExcludeCurrentUpdateFromTiming();
    }
    return action;
}

/** @brief 操作の同時押しと間隔を保って指定の時間だけ進める */
bool SmokeTestRunner::UpdateAgent(const SmokeTestStep& step) {
    if (stepFrame_ == 0) {
        AddLog(agent_.IsConfigured() ? "AI に任せる: " + agent_.MethodLabel() : std::string("AI の決め事が無いので等確率で選ぶ"));
        agentKeys_.clear();
        agentActions_ = game_->GetAgentActions();
        agentChoice_ = agentActions_.size();
    }
    if (!agentActions_.empty()) {
        if (agentChoice_ == agentActions_.size()) {
            agentChoice_ = ChooseAgentAction();
            agentGroup_ = 0;
            agentFrame_ = 0;
        }
        const auto& action = agentActions_[agentChoice_];
        if (agentGroup_ < action.sequence.size()) {
            const auto down = static_cast<uint64_t>((std::max)(1, action.downFrames));
            if (agentFrame_ == 0 || agentFrame_ == down) {
                for (const auto key : agentKeys_) {
                    InjectKey(key, false);
                }
                agentKeys_.clear();
                if (agentFrame_ == 0) {
                    agentKeys_ = ParseKeys(action.sequence[agentGroup_]);
                    for (const auto key : agentKeys_) {
                        InjectKey(key, true);
                    }
                }
            }
            if (++agentFrame_ >= down + (std::max)(0, action.gapFrames)) {
                ++agentGroup_;
                agentFrame_ = 0;
            }
        }
        if (agentGroup_ == action.sequence.size()) {
            agentChoice_ = agentActions_.size();
        }
    }
    for (const auto key : step.holdKeys) {
        InjectKey(key, true);
    }
    const bool done = stepFrame_ + 1 >= step.frames;
    // 区間が終わったら、次の区間の始めへ報酬がつながらないよう前の判断を学ばずに捨てる
    if (done) {
        agent_.Cut();
    }
    return done;
}

/** @brief randomの手順を1フレーム進める（終わったらtrue） */
bool SmokeTestRunner::UpdateRandom(const SmokeTestStep& step) {
    // 押し続けるキー（右へ歩くなど）は毎フレーム押す
    for (const uint8_t key : step.holdKeys) {
        InjectKey(key, true);
    }
    // 一定間隔で、候補のキーからいくつかを選んで押し直す（同時押しや連打の組み合わせを試す）
    if (stepFrame_ % step.intervalFrames == 0 && !step.keys.empty()) {
        std::bernoulli_distribution pressed(std::clamp(step.chance, 0.0f, 1.0f));
        for (const uint8_t key : step.keys) {
            // 押し続けるキーと同じキーは離さない
            if (std::find(step.holdKeys.begin(), step.holdKeys.end(), key) != step.holdKeys.end()) {
                continue;
            }
            InjectKey(key, pressed(rng_));
        }
    }
    return stepFrame_ + 1 >= step.frames;
}

/** @brief 前のフレームから実時間でかかりすぎていたら、固まりかけとして記録する */
void SmokeTestRunner::CheckFrameHitch() {
    const auto now = std::chrono::steady_clock::now();
    const bool hadLast = hasLastUpdateTime_;
    const auto last = lastUpdateTime_;
    lastUpdateTime_ = now;
    hasLastUpdateTime_ = true;
    // 自動テスト自身が重い処理をした更新は、ゲームの固まりかけではない
    const bool excluded = sSkipFrameHitch;
    sSkipFrameHitch = false;
    if (excluded) {
        return;
    }
    // 画面の切り替え中と直後は読み込みで時間がかかって当然なので数えない
    if (!hadLast || game_->IsChangingScene() || framesSinceSwitch_ < settleFrames_) {
        return;
    }
    const float seconds = std::chrono::duration<float>(now - last).count();
    if (seconds >= kHitchSeconds) {
        ReportIssue("固まりかけ", game_->GetCurrentSceneName(),
            "1フレームに " + std::to_string(static_cast<int>(seconds * kMillisecondsPerSecond)) + " ミリ秒かかった" + DescribeFramePhases());
    }
}

/** @brief どの段階で時間がかかったかの文（前のフレームの更新・描画と、このフレームの始まりからの時間） */
std::string SmokeTestRunner::DescribeFramePhases() {
    using engine::graphics::FramePhase;
    const auto* profiler = engine::graphics::FrameProfiler::GetInstance();
    const auto ms = [](float value) {
        return std::to_string(static_cast<int>(value));
    };
    return "（前のフレーム: 更新 " + ms(profiler->GetLastPhaseMs(FramePhase::kUpdate))
        + " ・描画 " + ms(profiler->GetLastPhaseMs(FramePhase::kDraw))
        + " のうち GPU 待ち " + ms(profiler->GetLastPhaseMs(FramePhase::kGpuWait))
        + " ・画面へ出す " + ms(profiler->GetLastPhaseMs(FramePhase::kPresent))
        + "、このフレームの始まりから " + ms(profiler->GetMsSinceFrameStart()) + " ミリ秒）";
}

/** @brief 入ったステージから画面が変わっていたらtrue（sameStageの手順を飛ばす目安） */
bool SmokeTestRunner::HasLeftStage() const {
    return !inStage_ || game_->GetSceneSwitchCount() != stageSwitchCount_;
}

/** @brief 遊んでいる間に見つけた不具合を記録する */
void SmokeTestRunner::ReportIssue(const std::string& kind, const std::string& subject, const std::string& detail) {
    if (!sActive) {
        return;
    }
    const std::lock_guard<std::mutex> lock(sIssueMutex);
    for (Issue& issue : sIssues) {
        if (issue.kind == kind && issue.subject == subject) {
            ++issue.count;
            return;
        }
    }
    Issue issue;
    issue.kind = kind;
    issue.subject = subject;
    issue.detail = detail;
    issue.context = sContext;
    issue.firstFrame = sFrame;
    issue.count = 1;
    // 初めて見つけた時の画面を保存する（描画を記録するスレッドから届いた時は、画面の保存を頼めないので飛ばす）
    if (sMonitors != nullptr && std::this_thread::get_id() == sMainThread) {
        issue.screenshot = sMonitors->RequestScreenshot(sIssues.size() + 1);
    }
    sIssues.push_back(std::move(issue));
    Logger::LogWarning("[SmokeTest] おかしな所: " + kind + " " + subject + ": " + detail);
    CrashBreadcrumbs::Add("smoke", "おかしな所: " + kind + " " + subject);
}

/** @brief 今の画面がsceneで、切り替えも落ち着いているか */
bool SmokeTestRunner::IsSettledOn(const std::string& scene) const {
    return game_->GetCurrentSceneName() == scene && !game_->IsChangingScene() && framesSinceSwitch_ >= settleFrames_;
}

/** @brief 押したことにしているキーを全部離す */
void SmokeTestRunner::ReleaseKeys() {
    if (input_ != nullptr) {
        input_->ClearInjectedKeys();
    }
}

/** @brief 実行中のバグ探しの手順と中断理由を報告する */
void SmokeTestRunner::InterruptActiveBugHunt(const std::string& reason) {
    if (!sActiveBugHunt) {
        return;
    }
    auto& runner = *sActiveBugHunt;
    const size_t index = runner.stepIndex_;
    const std::string step = index < runner.steps_.size()
        ? "手順 " + std::to_string(index + kFirstStepNumber) + "（" + runner.steps_[index].label + "）"
        : "全手順の終了直後";
    runner.ReleaseKeys();
    sExpectProgress = false;
    runner.log_.push_back("中断  " + step);
    runner.Finish();
    runner.WriteReport(Outcome::kInterrupted, reason + "、" + step);
}

/** @brief 失敗として記録して終える */
void SmokeTestRunner::Fail(const std::string& reason) {
    ReleaseKeys();
    sExpectProgress = false;
    log_.push_back("NG  手順 " + std::to_string(stepIndex_ + 1) + ": " + reason);
    Finish();
    WriteReport(Outcome::kFailed, reason);
}

/** @brief 前回の記録と比べて、遊ぶステージと近くで試す配置物を決める（--bug-huntの時だけ） */
void SmokeTestRunner::PrepareChanges(const std::wstring& commandLine, const nlohmann::json* importedSelection) {
    const auto stages = game_->GetStages();
    // 再生の時は記録した時と同じステージと配置物を回す
    if (importedSelection != nullptr) {
        changes_.ImportSelection(stages, *importedSelection);
        return;
    }
    changes_.Prepare(stages, commandLine.find(kAllFlag) != std::wstring::npos, scriptPath_);
}

/** @brief 残りの手順を飛ばして成功として終える（変えた所を全部回り終えた時） */
void SmokeTestRunner::FinishEarly(const std::string& reason) {
    ReleaseKeys();
    sExpectProgress = false;
    log_.push_back("終わり: " + reason);
    Finish();
    WriteReport(Outcome::kPassed, "");
}

/** @brief 指定したキーを押すか離す */
void SmokeTestRunner::InjectKey(uint8_t key, bool pressed) {
    input_->InjectKey(key, pressed);
}

} // namespace engine
