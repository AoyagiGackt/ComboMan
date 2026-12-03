/**
 * @file CompareRuns.cpp
 * @brief 今の手順と AI の学び方を同じ種の組で回し、結果を手法ごとにまとめる
 */
#include "CompareRuns.h"
#include "TestReport.h"
#include "json.hpp"
#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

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
constexpr size_t kAiPrefixLength = 3; // AI の値の名前の頭の AI_ の長さ（画面には付けずに出す）
/** @brief 手法ごとに平均を出す AI の値 */
constexpr const char* kAiMetricNames[] = {
    "AI_判断の平均ミリ秒", "AI_学びの平均ミリ秒", "AI_でたらめに選んだ割合", "AI_終えた時の経験", "AI_報酬の合計",
};

/** @brief 手法1つ分の合計 */
struct MethodTotals {
    int runs = 0; ///< 回した数
    double tried = 0.0; ///< 試した物の数の合計
    double possible = 0.0; ///< 試せる物の数の合計
    double issues = 0.0; ///< おかしな所の件数の合計
    double wallSeconds = 0.0; ///< 実際にかかった秒の合計
    int firstIssueRuns = 0; ///< おかしな所が見つかった回の数
    double firstIssueSeconds = 0.0; ///< 最初のおかしな所までのゲームの秒の合計
    std::map<std::string, double> aiSums; ///< AI の値の合計
    std::map<std::string, int> aiCounts; ///< AI の値があった回の数
    std::set<std::string> issueKeys; ///< 見つけたおかしな所（種類と相手）
};

/** @brief 小数を決めた桁で文字にする */
std::string Fixed(double value, int digits) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(digits);
    out << value;
    return out.str();
}

/** @brief 試した数/全部の数 の文字を読む */
bool ParseRatio(const std::string& text, double& tried, double& possible) {
    const size_t slash = text.find('/');
    if (slash == std::string::npos) {
        return false;
    }
    tried = std::atof(text.substr(0, slash).c_str());
    possible = std::atof(text.substr(slash + 1).c_str());
    return possible > 0.0;
}

/** @brief 記録の全部の行を読む */
std::vector<std::string> ReadRows(const fs::path& directory) {
    std::vector<std::string> rows;
    std::ifstream in(directory / kRowsFile, std::ios::binary);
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
} // namespace

/** @brief 比べる手法の一覧 */
const std::vector<CompareMethod>& CompareMethods() {
    static const std::vector<CompareMethod> sMethods = {
        { L"", "今の手順（でたらめ）" },
        { L"random", "AI の操作をいつもでたらめに選ぶ（学ばない時と比べる対照）" },
        { L"qtable", "AI（Q学習・表）" },
        { L"network", "AI（Q学習・ニューラルネット）" },
    };
    return sMethods;
}

/** @brief 手法を入れ替えながら同じ種の組で回す */
bool RunComparison(int runsPerMethod, uint32_t firstSeed, const std::function<bool(const CompareMethod&, uint32_t)>& runOne) {
    const std::vector<CompareMethod>& methods = CompareMethods();
    for (int run = 0; run < runsPerMethod; ++run) {
        const uint32_t seed = firstSeed + static_cast<uint32_t>(run);
        for (size_t m = 0; m < methods.size(); ++m) {
            Print("\n######## 比べる %d / %d 組目（種 %u）: %s ########\n", run + 1, runsPerMethod, seed, methods[m].label.c_str());
            if (!runOne(methods[m], seed)) {
                return false;
            }
        }
    }
    return true;
}

/** @brief 比べる記録の今の行数 */
size_t CountExperimentRows(const fs::path& directory) {
    return directory.empty() ? 0 : ReadRows(directory).size();
}

/** @brief 増えた行を手法ごとにまとめて画面に出し、まとめのファイルを書く */
fs::path SummarizeComparison(const fs::path& directory, size_t firstRow, uint32_t firstSeed, int runsPerMethod) {
    if (directory.empty()) {
        return {};
    }
    const std::vector<std::string> rows = ReadRows(directory);
    std::vector<std::string> order;
    std::map<std::string, MethodTotals> totals;
    std::string conditions;
    for (size_t i = firstRow; i < rows.size(); ++i) {
        const Json row = Json::parse(rows[i], nullptr, false);
        if (!row.is_object()) {
            continue;
        }
        const std::string method = row.value(kMethodKey, std::string("?"));
        if (!totals.contains(method)) {
            order.push_back(method);
        }
        MethodTotals& total = totals[method];
        ++total.runs;
        double tried = 0.0, possible = 0.0;
        if (ParseRatio(row.value(kCoverageKey, std::string()), tried, possible)) {
            total.tried += tried;
            total.possible += possible;
        }
        total.issues += row.value("見つけたおかしな所の件数", 0.0);
        total.wallSeconds += row.value("実際にかかった秒", 0.0);
        const Json& first = row.contains("最初のおかしな所までのフレーム") ? row["最初のおかしな所までのフレーム"] : Json();
        if (first.is_number()) {
            ++total.firstIssueRuns;
            total.firstIssueSeconds += first.get<double>() / kFramesPerSecond;
        }
        for (const Json& issue : row.value("おかしな所", Json::array())) {
            total.issueKeys.insert(issue.value("種類", std::string()) + " / " + issue.value("相手", std::string()));
        }
        const Json metrics = row.value("追加の値", Json::object());
        for (const char* name : kAiMetricNames) {
            if (metrics.contains(name) && metrics[name].is_number()) {
                total.aiSums[name] += metrics[name].get<double>();
                ++total.aiCounts[name];
            }
        }
        if (conditions.empty()) {
            conditions = "ビルド " + row.value("ビルド", std::string()) + "、速さ " + row.value("速さの設定", std::string()) + "、CPU "
                + row.value("CPU の名前", std::string()) + "、GPU " + row.value("GPU の名前", std::string());
        }
    }
    if (order.empty()) {
        Print("比べる記録に新しい行がありませんでした\n");
        return {};
    }
    // 表を組み立てる（画面とまとめのファイルで同じ物を使う）
    std::ostringstream table;
    table << "| 手法 | 回数 | 網羅の平均 | 網羅の割合 | おかしな所の平均 | 種類と相手の数 | 最初のおかしな所までの秒 | 1回の実時間の秒 |\n";
    table << "|---|---|---|---|---|---|---|---|\n";
    for (const std::string& method : order) {
        const MethodTotals& t = totals[method];
        const double runs = static_cast<double>(t.runs);
        table << "| " << method << " | " << t.runs << " | " << Fixed(t.tried / runs, kOneDecimal) << " / " << Fixed(t.possible / runs, kOneDecimal)
              << " | " << (t.possible > 0.0 ? Fixed(t.tried / t.possible * kPercent, kOneDecimal) + "%" : std::string("-"))
              << " | " << Fixed(t.issues / runs, kOneDecimal) << " | " << t.issueKeys.size()
              << " | " << (t.firstIssueRuns > 0 ? Fixed(t.firstIssueSeconds / t.firstIssueRuns, kOneDecimal) : std::string("-"))
              << " | " << Fixed(t.wallSeconds / runs, kOneDecimal) << " |\n";
    }
    // AI の代償（判断と学びの重さなど）
    std::ostringstream cost;
    for (const std::string& method : order) {
        const MethodTotals& t = totals[method];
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
    // ある手法でだけ見つかったおかしな所（AI が新しく見つけた物があるか）
    std::ostringstream unique;
    for (const std::string& method : order) {
        for (const std::string& key : totals[method].issueKeys) {
            const bool others = std::any_of(order.begin(), order.end(), [&](const std::string& other) {
                return other != method && totals[other].issueKeys.contains(key);
            });
            if (!others) {
                unique << "- " << method << " だけ: " << key << "\n";
            }
        }
    }
    const std::string costText = cost.str().empty() ? std::string("- AI の回はありませんでした\n") : cost.str();
    const std::string uniqueText = unique.str().empty() ? std::string("- どの手法でも同じ物だけでした\n") : unique.str();
    Print("\n==== 比べた結果（種 %u から %d 組） ====\n%s\nAI の代償:\n%s\nある手法でだけ見つかったおかしな所:\n%s",
        firstSeed, runsPerMethod, table.str().c_str(), costText.c_str(), uniqueText.c_str());
    const fs::path path = directory / (kSummaryPrefix + FileTimestamp() + kSummaryExtension);
    std::ofstream out(path, std::ios::binary);
    out << "# 比べた結果 " << FileTimestamp() << "\n\n"
        << "- 種 " << firstSeed << " から " << runsPerMethod << " 組（どの手法も同じ種の組、全部のステージ）\n"
        << "- 条件: " << conditions << "\n"
        << "- 網羅は試した技・部屋・とどめなどの数、おかしな所は見張りが見つけた件数（種類と相手が同じ物は1件）\n\n"
        << table.str() << "\n## AI の代償\n" << costText << "\n## ある手法でだけ見つかったおかしな所\n" << uniqueText;
    if (!out) {
        return {};
    }
    Print("まとめのファイル: %s\n", reinterpret_cast<const char*>(path.u8string().c_str()));
    return path;
}

} // namespace bugHunt
