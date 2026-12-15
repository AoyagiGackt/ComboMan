/**
 * @file CompareSummary.cpp
 * @brief 比べた回の記録を手法ごとに集計して画面とまとめのファイルへ書き出す
 */
#include "CompareSummary.h"
#include "TestReport.h"
#include "json.hpp"
#include <Windows.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace bugHunt {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using engine::tests::testReport::Print;
constexpr const char* kRowsFile = "runs.jsonl"; // 比べる記録の細かい方
constexpr const char* kSummaryPrefix = "compare_"; // まとめのファイルの名前の頭
constexpr const char* kSummaryExtension = ".md"; // まとめのファイルの拡張子
constexpr double kFramesPerSecond = 60.0; // ゲームの1秒の更新数
constexpr double kPercent = 100.0; // 割合を百分率にする
constexpr size_t kTimestampCapacity = 32; // 日時を文字にする置き場の大きさ
constexpr int kOneDecimal = 1; // 小数1桁で出す
constexpr int kTwoDecimals = 2; // 小数2桁で出す
constexpr const char* kCoverageKey = "網羅の合計"; // 記録の網羅の欄
constexpr const char* kMethodKey = "手法"; // 記録の手法の欄
constexpr const char* kIssueCountKey = "見つけたおかしな所の件数"; // 記録の不具合の件数の欄
constexpr const char* kWallSecondsKey = "実際にかかった秒"; // 記録の実時間の欄
constexpr const char* kFirstIssueKey = "最初のおかしな所までのフレーム"; // 記録の最初の不具合までの欄
constexpr const char* kIssuesKey = "おかしな所"; // 記録の不具合の一覧の欄
constexpr const char* kMetricsKey = "追加の値"; // 記録の追加の値の欄
constexpr const char* kBlanks = " \t"; // 数の前後から除く空白
constexpr size_t kAiPrefixLength = 3; // AIの値の名前の頭のAI_の長さ（画面には付けずに出す）
/** @brief 手法ごとに平均を出すAIの値 */
constexpr const char* kAiMetricNames[] = {
    "AI_判断の平均ミリ秒", "AI_学びの平均ミリ秒", "AI_でたらめに選んだ割合", "AI_終えた時の経験", "AI_報酬の合計",
};

/** @brief 手法1つ分の合計 */
struct MethodTotals {
    int runs = 0; ///< 回した数
    double tried = 0.0; ///< 試した物の数の合計
    double possible = 0.0; ///< 試せる物の数の合計
    double issues = 0.0; ///< 不具合の件数の合計
    double wallSeconds = 0.0; ///< 実際にかかった秒の合計
    int firstIssueRuns = 0; ///< 不具合が見つかった回の数
    double firstIssueSeconds = 0.0; ///< 最初の不具合までのゲームの秒の合計
    std::map<std::string, double> aiSums; ///< AIの値の合計
    std::map<std::string, int> aiCounts; ///< AIの値があった回の数
    std::set<std::string> issueKeys; ///< 見つけた不具合（種類と相手）
};

/** @brief 集計した全部（手法の並び順・手法ごとの合計・条件・読めなかった行の数） */
struct ComparisonTotals {
    std::vector<std::string> order; ///< 手法が初めて出た順
    std::map<std::string, MethodTotals> methods; ///< 手法ごとの合計
    std::string conditions; ///< ビルドやPCなどの条件（最初の行から）
    int unreadableRows = 0; ///< 形が崩れていて数えなかった行の数
};

/** @brief 小数を決めた桁で文字にする */
std::string Fixed(double value, int digits) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(digits);
    out << value;
    return out.str();
}

/** @brief 前後の空白を除いた文字の範囲 */
std::string_view Trim(std::string_view text) {
    const size_t begin = text.find_first_not_of(kBlanks);
    if (begin == std::string_view::npos) {
        return {};
    }
    return text.substr(begin, text.find_last_not_of(kBlanks) - begin + 1);
}

/** @brief 文字の全部が1つの数として読めた時だけ、その数を入れてtrueを返す */
bool ParseWholeNumber(std::string_view text, double& value) {
    const std::string_view trimmed = Trim(text);
    if (trimmed.empty()) {
        return false;
    }
    const char* end = trimmed.data() + trimmed.size();
    const auto [stopped, error] = std::from_chars(trimmed.data(), end, value);
    return error == std::errc() && stopped == end;
}

/** @brief 試した数/全部の数 の文字を読む（どちらかが数として読めなければfalse） */
bool ParseRatio(const std::string& text, double& tried, double& possible) {
    const size_t slash = text.find('/');
    if (slash == std::string::npos) {
        return false;
    }
    const std::string_view view(text);
    return ParseWholeNumber(view.substr(0, slash), tried) && ParseWholeNumber(view.substr(slash + 1), possible) && possible > 0.0;
}

/** @brief 記録のうちoffsetから後ろの行を読む（前の回の分は読まない） */
std::vector<std::string> ReadRowsFrom(const fs::path& directory, std::uintmax_t offset) {
    std::vector<std::string> rows;
    std::ifstream in(directory / kRowsFile, std::ios::binary);
    if (!in) {
        return rows;
    }
    in.seekg(static_cast<std::streamoff>(offset));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            rows.push_back(line);
        }
    }
    return rows;
}

/** @brief 今の日時をファイル名に使える文字にする */
std::string FileTimestamp() {
    SYSTEMTIME now {};
    GetLocalTime(&now);
    char buffer[kTimestampCapacity];
    std::snprintf(buffer, sizeof(buffer), "%04d%02d%02d_%02d%02d%02d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    return buffer;
}

/** @brief 記録の1行を手法の合計へ足す（網羅の欄の形が崩れていたらfalse） */
bool AddRow(const Json& row, MethodTotals& total) {
    ++total.runs;
    double tried = 0.0;
    double possible = 0.0;
    const bool coverageRead = ParseRatio(row.value(kCoverageKey, std::string()), tried, possible);
    if (coverageRead) {
        total.tried += tried;
        total.possible += possible;
    }
    total.issues += row.value(kIssueCountKey, 0.0);
    total.wallSeconds += row.value(kWallSecondsKey, 0.0);
    const Json& first = row.contains(kFirstIssueKey) ? row[kFirstIssueKey] : Json();
    if (first.is_number()) {
        ++total.firstIssueRuns;
        total.firstIssueSeconds += first.get<double>() / kFramesPerSecond;
    }
    for (const Json& issue : row.value(kIssuesKey, Json::array())) {
        total.issueKeys.insert(issue.value("種類", std::string()) + " / " + issue.value("相手", std::string()));
    }
    const Json metrics = row.value(kMetricsKey, Json::object());
    for (const char* name : kAiMetricNames) {
        if (metrics.contains(name) && metrics[name].is_number()) {
            total.aiSums[name] += metrics[name].get<double>();
            ++total.aiCounts[name];
        }
    }
    return coverageRead;
}

/** @brief 書き足された行を手法ごとに集計する */
ComparisonTotals Collect(const fs::path& directory, std::uintmax_t startOffset) {
    ComparisonTotals totals;
    for (const std::string& line : ReadRowsFrom(directory, startOffset)) {
        const Json row = Json::parse(line, nullptr, false);
        if (!row.is_object()) {
            ++totals.unreadableRows;
            continue;
        }
        const std::string method = row.value(kMethodKey, std::string("?"));
        if (!totals.methods.contains(method)) {
            totals.order.push_back(method);
        }
        if (!AddRow(row, totals.methods[method])) {
            ++totals.unreadableRows;
        }
        if (totals.conditions.empty()) {
            totals.conditions = "ビルド " + row.value("ビルド", std::string()) + "、速さ " + row.value("速さの設定", std::string()) + "、CPU "
                + row.value("CPU の名前", std::string()) + "、GPU " + row.value("GPU の名前", std::string());
        }
    }
    return totals;
}

/** @brief 手法ごとの平均の表（画面とまとめのファイルで同じ物を使う） */
std::string BuildTable(const ComparisonTotals& totals) {
    std::ostringstream table;
    table << "| 手法 | 回数 | 網羅の平均 | 網羅の割合 | おかしな所の平均 | 種類と相手の数 | 最初のおかしな所までの秒 | 1回の実時間の秒 |\n";
    table << "|---|---|---|---|---|---|---|---|\n";
    for (const std::string& method : totals.order) {
        const MethodTotals& t = totals.methods.at(method);
        const double runs = static_cast<double>(t.runs);
        table << "| " << method << " | " << t.runs << " | " << Fixed(t.tried / runs, kOneDecimal) << " / " << Fixed(t.possible / runs, kOneDecimal)
              << " | " << (t.possible > 0.0 ? Fixed(t.tried / t.possible * kPercent, kOneDecimal) + "%" : std::string("-"))
              << " | " << Fixed(t.issues / runs, kOneDecimal) << " | " << t.issueKeys.size()
              << " | " << (t.firstIssueRuns > 0 ? Fixed(t.firstIssueSeconds / t.firstIssueRuns, kOneDecimal) : std::string("-"))
              << " | " << Fixed(t.wallSeconds / runs, kOneDecimal) << " |\n";
    }
    return table.str();
}

/** @brief AIの代償（判断と学びの重さなど）の一覧 */
std::string BuildCost(const ComparisonTotals& totals) {
    std::ostringstream cost;
    for (const std::string& method : totals.order) {
        const MethodTotals& t = totals.methods.at(method);
        if (t.aiCounts.empty()) {
            continue;
        }
        cost << "- " << method << ":";
        for (const char* name : kAiMetricNames) {
            const auto found = t.aiCounts.find(name);
            if (found != t.aiCounts.end() && found->second > 0) {
                cost << " " << std::string(name).substr(kAiPrefixLength) << " " << Fixed(t.aiSums.at(name) / found->second, kTwoDecimals);
            }
        }
        cost << "\n";
    }
    return cost.str().empty() ? std::string("- AI の回はありませんでした\n") : cost.str();
}

/** @brief ある手法でだけ見つかった不具合の一覧（AIが新しく見つけた物があるか） */
std::string BuildUnique(const ComparisonTotals& totals) {
    std::ostringstream unique;
    for (const std::string& method : totals.order) {
        for (const std::string& key : totals.methods.at(method).issueKeys) {
            const bool others = std::any_of(totals.order.begin(), totals.order.end(), [&](const std::string& other) {
                return other != method && totals.methods.at(other).issueKeys.contains(key);
            });
            if (!others) {
                unique << "- " << method << " だけ: " << key << "\n";
            }
        }
    }
    return unique.str().empty() ? std::string("- どの手法でも同じ物だけでした\n") : unique.str();
}
} // namespace

/** @brief 比べる記録の今の大きさ */
std::uintmax_t ExperimentLogSize(const fs::path& directory) {
    if (directory.empty()) {
        return 0;
    }
    std::error_code error;
    const std::uintmax_t size = fs::file_size(directory / kRowsFile, error);
    return error ? 0 : size;
}

/** @brief 書き足された行を手法ごとにまとめて画面に出してまとめのファイルを書く */
fs::path SummarizeComparison(const fs::path& directory, std::uintmax_t startOffset, uint32_t firstSeed, int runsPerMethod) {
    if (directory.empty()) {
        return {};
    }
    const ComparisonTotals totals = Collect(directory, startOffset);
    if (totals.unreadableRows > 0) {
        Print("比べる記録に形が崩れた行が %d 行ありました（その行の網羅や全体は数えていません）\n", totals.unreadableRows);
    }
    if (totals.order.empty()) {
        Print("比べる記録に新しい行がありませんでした\n");
        return {};
    }
    const std::string table = BuildTable(totals);
    const std::string costText = BuildCost(totals);
    const std::string uniqueText = BuildUnique(totals);
    Print("\n==== 比べた結果（種 %u から %d 組） ====\n%s\nAI の代償:\n%s\nある手法でだけ見つかったおかしな所:\n%s",
        firstSeed, runsPerMethod, table.c_str(), costText.c_str(), uniqueText.c_str());
    const std::string timestamp = FileTimestamp();
    const fs::path path = directory / (kSummaryPrefix + timestamp + kSummaryExtension);
    std::ofstream out(path, std::ios::binary);
    out << "# 比べた結果 " << timestamp << "\n\n"
        << "- 種 " << firstSeed << " から " << runsPerMethod << " 組（どの手法も同じ種の組、全部のステージ）\n"
        << "- 条件: " << totals.conditions << "\n"
        << "- 網羅は試した技・部屋・とどめなどの数、おかしな所は見張りが見つけた件数（種類と相手が同じ物は1件）\n\n"
        << table << "\n## AI の代償\n" << costText << "\n## ある手法でだけ見つかったおかしな所\n" << uniqueText;
    if (!out) {
        return {};
    }
    Print("まとめのファイル: %s\n", reinterpret_cast<const char*>(path.u8string().c_str()));
    return path;
}

} // namespace bugHunt
