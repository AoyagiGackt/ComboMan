/**
 * @file SmokeTestExperimentLog.cpp
 * @brief バグ探し一回分の比較記録を表と詳細な記録に追記する
 */
#include "SmokeTestRunner.h"
#include "DirectXCommon.h"
#include "Logger.h"
#include "SmokeTestExperimentLog.h"
#include "StringUtility.h"
#include "TestCoverage.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

#pragma comment(lib, "Advapi32.lib")

namespace engine {
namespace {
using Json = nlohmann::json;
namespace fs = std::filesystem;
constexpr double kFramesPerSecond = 60.0; // ゲーム内の一秒の更新数
constexpr double kBytesPerGb = 1073741824.0; // メモリの単位に含まれるバイト数
constexpr size_t kTimestampCapacity = 32; // 日時を文字にする入れ物の大きさ
constexpr DWORD kMaxModulePath = 32768; // 実行ファイル名を取得できる最大の長さ
constexpr size_t kProcessorNameCapacity = 256; // プロセッサー名を受け取る文字数
constexpr const char* kUtf8Bom = "\xEF\xBB\xBF"; // 表計算ソフトに UTF-8 と分からせる先頭の印
constexpr const char* kColumns[] = { // 表に出す順番
    "日時", "手法", "手法の設定", "結果", "乱数の種", "回した所", "かかったフレーム", "遊んだ秒",
    "実際にかかった秒", "速さの設定", "ビルド", "exe の更新日時", "CPU の名前", "GPU の名前", "メモリ GB",
    "網羅の合計", "見つけたおかしな所の件数", "おかしな所の種類の数", "最初のおかしな所までのフレーム",
    "種類ごとの件数", "網羅の種類ごと", "追加の値"
};

/** @brief ビルドの構成名を返す */
const char* BuildName() {
#if defined(_DEBUG)
    return "Debug";
#elif defined(ENGINE_DEVELOPMENT)
    return "Development";
#else
    return "Release";
#endif
}

/** @brief 現地時刻を秒までの文字列にする */
std::string Timestamp(const SYSTEMTIME& time) {
    char buffer[kTimestampCapacity];
    std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d:%02d",
        time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    return buffer;
}

/** @brief 動いている実行ファイルの最終更新日時を返す */
std::string ExeTimestamp() {
    std::wstring path(kMaxModulePath, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), kMaxModulePath);
    WIN32_FILE_ATTRIBUTE_DATA info {};
    SYSTEMTIME utc {}, local {};
    if (!length || length == kMaxModulePath || !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)
        || !FileTimeToSystemTime(&info.ftLastWriteTime, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) {
        return {};
    }
    return Timestamp(local);
}

/** @brief プロセッサーの表示名を返す */
std::string ProcessorName() {
    wchar_t name[kProcessorNameCapacity] {};
    DWORD bytes = sizeof(name);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
            L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, name, &bytes) != ERROR_SUCCESS) {
        return {};
    }
    return StringUtility::ConvertString(std::wstring(name));
}

/** @brief 試した数と試せる数を一組にする */
std::string Ratio(size_t tried, size_t total) {
    return std::to_string(tried) + "/" + std::to_string(total);
}

/** @brief 表の値を文字にし、値が無い時は空欄にする */
std::string Cell(const Json& value) {
    if (value.is_null()) {
        return {};
    }
    return value.is_string() ? value.get<std::string>() : value.dump();
}

/** @brief 名前ごとの値を表の一列にまとめる */
std::string Pairs(const Json& values) {
    std::string result;
    for (const auto& [name, value] : values.items()) {
        if (!result.empty()) {
            result += ';';
        }
        result += name + "=" + Cell(value);
    }
    return result;
}

/** @brief 区切りや改行を含む列を引用符で囲む */
std::string QuoteCell(const std::string& value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) {
        return value;
    }
    std::string result = "\"";
    for (const char c : value) {
        if (c == '"') {
            result += '"';
        }
        result += c;
    }
    return result + '"';
}

/** @brief 表の見出しか一回分の値を一行にする */
std::string CsvLine(const Json* row) {
    std::string line;
    for (size_t i = 0; i < std::size(kColumns); ++i) {
        const auto column = kColumns[i];
        if (i != 0) {
            line += ',';
        }
        line += row ? QuoteCell(Cell(row->at(column))) : column;
    }
    return line + "\r\n";
}

/** @brief 同じ場所へ書く複数のゲームの追記を順番にする */
class AppendLock {
public:
    /** @brief 前の書き込みが終わるまで待つ */
    AppendLock() {
        if (mutex_) {
            const DWORD result = WaitForSingleObject(mutex_, INFINITE);
            locked_ = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
        }
    }
    /** @brief 追記を終えて次の書き込みに渡す */
    ~AppendLock() {
        if (locked_) {
            ReleaseMutex(mutex_);
        }
        if (mutex_) {
            CloseHandle(mutex_);
        }
    }
    /** @brief 書き込みの順番を取れたか */
    bool IsLocked() const { return locked_; }
private:
    HANDLE mutex_ = CreateMutexW(nullptr, FALSE, L"Local\\EngineAiPlaytestAppend"); ///< 追記を守る鍵
    bool locked_ = false; ///< 鍵を取得したか
};

/** @brief 二つの記録へ一回分を追記し、書き込み失敗時は元の長さに戻す */
bool Append(const fs::path& directory, const Json& row, const Json& detail) {
    if (directory.empty()) {
        return false;
    }
    const AppendLock lock;
    if (!lock.IsLocked()) {
        return false;
    }
    fs::create_directories(directory);
    const auto csv = directory / "runs.csv";
    const auto jsonl = directory / "runs.jsonl";
    const bool hadCsv = fs::exists(csv), hadJson = fs::exists(jsonl);
    const auto csvSize = hadCsv ? fs::file_size(csv) : 0;
    const auto jsonSize = hadJson ? fs::file_size(jsonl) : 0;
    const auto csvLine = (hadCsv ? std::string() : kUtf8Bom + CsvLine(nullptr)) + CsvLine(&row);
    const auto jsonLine = detail.dump() + "\n";
    std::ofstream table(csv, std::ios::binary | std::ios::app);
    std::ofstream history(jsonl, std::ios::binary | std::ios::app);
    if (table && history) {
        table << csvLine;
        history << jsonLine;
    }
    table.close();
    history.close();
    if (table && history) {
        return true;
    }
    std::error_code error;
    if (hadCsv) {
        fs::resize_file(csv, csvSize, error);
    } else {
        fs::remove(csv, error);
    }
    if (hadJson) {
        fs::resize_file(jsonl, jsonSize, error);
    } else {
        fs::remove(jsonl, error);
    }
    return false;
}
} // namespace

/** @brief 実行中のバグ探しに名前付きの値を記録する */
void SmokeTestRunner::SetExperimentMetric(const std::string& name, double value) {
    const std::lock_guard<std::mutex> lock(sIssueMutex);
    if (sActiveBugHunt) {
        sActiveBugHunt->experimentMetrics_[name] = value;
    }
}

/** @brief 報告と同じ不具合の単位で一回分の比較記録を組み立てる */
void SmokeTestRunner::WriteExperiment(const std::string& verdict) const {
    try {
        SYSTEMTIME now {};
        GetLocalTime(&now);
        MEMORYSTATUSEX memory {};
        memory.dwLength = sizeof(memory);
        const auto& method = experimentLog::Arguments().method;
        // 手法の名前は 起動引数 → AI に任せた時は AI の学び方 → 手順の表 の順に決める
        const std::string defaultMethod = agentUsed_ ? agent_.MethodLabel() : script_.value("method", std::string("手順の表"));
        std::string methodNote = script_.value("methodNote", std::string());
        if (agentUsed_) {
            methodNote = methodNote.empty() ? agent_.MethodNote() : agent_.MethodNote() + "、" + methodNote;
        }
        Json row = {
            { "日時", Timestamp(now) }, { "手法", method ? StringUtility::ConvertString(*method) : defaultMethod },
            { "手法の設定", methodNote }, { "結果", verdict }, { "乱数の種", seed_ },
            { "回した所", changes_.SelectsAll() ? "全部" : "変えた所" }, { "かかったフレーム", totalFrames_ },
            { "遊んだ秒", static_cast<double>(totalFrames_) / kFramesPerSecond }, { "実際にかかった秒", experimentSeconds_ },
            { "速さの設定", realtimeRequested_ ? "等速" : "x" + std::to_string(updatesPerDraw_) }, { "ビルド", BuildName() },
            { "exe の更新日時", ExeTimestamp() }, { "CPU の名前", ProcessorName() }, { "GPU の名前", dxCommon_ ? dxCommon_->GetGpuName() : "" },
            { "メモリ GB", GlobalMemoryStatusEx(&memory) ? Json(static_cast<double>(memory.ullTotalPhys) / kBytesPerGb) : Json(nullptr) },
            { "見つけたおかしな所の件数", sIssues.size() }, { "最初のおかしな所までのフレーム", nullptr }
        };
        std::map<std::string, size_t> counts;
        Json issues = Json::array();
        for (const auto& issue : sIssues) {
            ++counts[issue.kind];
            auto& first = row["最初のおかしな所までのフレーム"];
            if (first.is_null() || issue.firstFrame < first.get<uint64_t>()) {
                first = issue.firstFrame;
            }
            issues.push_back({ { "種類", issue.kind }, { "相手", issue.subject }, { "回数", issue.count },
                { "最初のフレーム", issue.firstFrame }, { "様子", issue.detail } });
        }
        Json coverage = Json::object(), ratios = Json::object();
        size_t triedTotal = 0, possibleTotal = 0;
        testCoverage::ForEach([&](const std::string& category, const auto& declared, const auto& covered) {
            std::vector<std::string> missing;
            std::set_difference(declared.begin(), declared.end(), covered.begin(), covered.end(), std::back_inserter(missing));
            const size_t possible = covered.size() + missing.size();
            ratios[category] = Ratio(covered.size(), possible);
            coverage[category] = { { "試した", covered }, { "まだ", missing } };
            triedTotal += covered.size();
            possibleTotal += possible;
        });
        row["網羅の合計"] = Ratio(triedTotal, possibleTotal);
        row["おかしな所の種類の数"] = counts.size();
        row["種類ごとの件数"] = Pairs(counts);
        row["網羅の種類ごと"] = Pairs(ratios);
        row["追加の値"] = Pairs(experimentMetrics_);
        Json detail = row;
        detail["種類ごとの件数"] = counts;
        detail["網羅の種類ごと"] = coverage;
        detail["おかしな所"] = issues;
        detail["追加の値"] = experimentMetrics_;
        if (Append(experimentLog::Directory(fs::current_path()), row, detail)) {
            return;
        }
    } catch (const nlohmann::json::exception& error) {
        Logger::LogWarning(std::string("[SmokeTest] 比較記録の追記に失敗しました: ") + error.what());
        return;
    } catch (const fs::filesystem_error& error) {
        Logger::LogWarning(std::string("[SmokeTest] 比較記録の追記に失敗しました: ") + error.what());
        return;
    }
    Logger::LogWarning("[SmokeTest] 比較記録の保存先に書き込めませんでした");
}

} // namespace engine
