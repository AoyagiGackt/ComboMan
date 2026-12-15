/** @file BugHuntHistory.cpp
 * @brief 見つけた物と重さを前の記録と比べる処理の実装
 */
#include "BugHuntHistory.h"
#include "BugHuntOptions.h"
#include "TestReport.h"
#include "json.hpp"
#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>

namespace bugHunt {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using engine::tests::testReport::Print;
constexpr const char* kHistoryDirectory = "smoke_test";
constexpr const char* kIssueHistoryFile = "bug_hunt_issues.json"; // 今までに見つけた物
constexpr const char* kPerfHistoryFile = "bug_hunt_perf.json"; // 今までの重さ
constexpr const char* kFirstKey = "first"; // 初めて見つけた日
constexpr const char* kMissedKey = "missed"; // 続けて出なかった回数
constexpr int kForgetMissed = 5; // これだけ続けて出なければ記録から外す
constexpr int kJsonIndent = 1; // 記録のJSONの字下げ
constexpr size_t kDateCapacity = 16; // 日付を文字にする置き場の大きさ
constexpr size_t kKeptTimes = 5; // 重さを何回分まで覚えるか
constexpr double kHeavierRatio = 1.3; // ふだんのこの倍以上なら重くなったとみなす
constexpr double kHeavierMs = 0.5; // 差がこれ未満なら揺れとみなす（ミリ秒）
constexpr double kBusyRatio = 0.8; // 比べた所のこの割合以上が重くなっていたらPCが忙しいのを疑う
constexpr size_t kMinBusyPlaces = 5; // PCが忙しいかを決めるのに要る比べた所の数
constexpr size_t kMaxPerfLines = 12; // 重くなった所を並べる数の上限
constexpr double kPercent = 100.0; // 割合を百分率にする

/** @brief 記録のJSONを読む（無い・壊れている時は空のオブジェクト） */
Json LoadObject(const fs::path& path) {
    std::ifstream file(path);
    if (!file) {
        return Json::object();
    }
    Json json = Json::parse(file, nullptr, false);
    return json.is_object() ? json : Json::object();
}

/** @brief 記録のJSONを書く（途中で止まっても前の記録を壊さないよう、別の名前で書いてから置き換える） */
void SaveJson(const fs::path& path, const Json& json) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    fs::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary);
        // 文字コードの壊れた文が混ざっていても例外で落ちないように置き換える
        file << json.dump(kJsonIndent, ' ', false, Json::error_handler_t::replace);
        if (!file) {
            Print("前の回と比べる記録を書けませんでした: %s\n", ToUtf8(path).c_str());
            return;
        }
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        Print("前の回と比べる記録を書けませんでした: %s\n", ToUtf8(path).c_str());
    }
}

/** @brief 今日の日付 */
std::string Today() {
    SYSTEMTIME now;
    GetLocalTime(&now);
    char text[kDateCapacity];
    std::snprintf(text, sizeof(text), "%04d-%02d-%02d", now.wYear, now.wMonth, now.wDay);
    return text;
}

/** @brief 記録の中の数を読む（数でなければ0） */
int IntAt(const Json& json, const char* key) {
    const auto found = json.find(key);
    return found != json.end() && found->is_number_integer() ? found->get<int>() : 0;
}

/** @brief 記録の中の文字を読む（文字でなければ空） */
std::string TextAt(const Json& json, const char* key) {
    const auto found = json.find(key);
    return found != json.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/** @brief 並びの中央値（空なら0） */
double Median(std::vector<double> values) {
    if (values.empty()) {
        return 0.0;
    }
    std::sort(values.begin(), values.end());
    const size_t middle = values.size() / 2;
    return values.size() % 2 == 1 ? values[middle] : (values[middle - 1] + values[middle]) / 2.0;
}

/** @brief 場所ごとの区間の時間 */
using PlaceTimes = std::map<std::string, std::map<std::string, std::vector<double>>>;

/** @brief ゲームが書いた重さの記録を集める */
PlaceTimes ReadPerfFiles(const std::vector<fs::path>& perfFiles) {
    PlaceTimes times;
    for (const fs::path& path : perfFiles) {
        const Json json = LoadObject(path);
        for (const auto& [place, sections] : json.items()) {
            if (!sections.is_object()) {
                continue;
            }
            for (const auto& [section, ms] : sections.items()) {
                if (ms.is_number()) {
                    times[place][section].push_back(ms.get<double>());
                }
            }
        }
    }
    return times;
}

/** @brief 重くなった所1つ */
struct HeavierPlace {
    std::string name; ///< 場所と区間
    double before = 0.0; ///< ふだんの時間
    double now = 0.0; ///< 今回の時間
};
} // namespace

/** @brief 新しい物・前からある物・今回は出なかった物に分けて表示する */
void CompareIssueHistory(const fs::path& projectDirectory, const std::set<std::string>& found, bool complete) {
    const fs::path path = projectDirectory / kHistoryDirectory / kIssueHistoryFile;
    std::error_code error;
    const bool firstTime = !fs::exists(path, error);
    const Json before = LoadObject(path);
    Json after = Json::object();
    std::vector<std::string> fresh;
    std::vector<std::string> known;
    std::vector<std::string> missing;
    for (const std::string& issue : found) {
        const auto recorded = before.find(issue);
        const bool seen = recorded != before.end() && recorded->is_object();
        const std::string first = seen ? TextAt(*recorded, kFirstKey) : Today();
        after[issue] = { { kFirstKey, first }, { kMissedKey, 0 } };
        if (!seen) {
            fresh.push_back(issue);
            continue;
        }
        const int missed = IntAt(*recorded, kMissedKey);
        known.push_back(issue + "（" + first + " から" + (missed > 0 ? "、" + std::to_string(missed) + " 回出ていなかったのがまた出た）" : "）"));
    }
    for (const auto& [issue, recorded] : before.items()) {
        if (found.contains(issue) || !recorded.is_object()) {
            continue;
        }
        Json kept = recorded;
        if (complete) {
            const int missed = IntAt(recorded, kMissedKey) + 1;
            missing.push_back(issue + "（" + std::to_string(missed) + " 回続けて出ていない" + (missed >= kForgetMissed ? "ので一覧から外した）" : "）"));
            if (missed >= kForgetMissed) {
                continue;
            }
            kept[kMissedKey] = missed;
        }
        after[issue] = kept;
    }
    SaveJson(path, after);

    Print("\n==== 前の回との差（おかしな所） ====\n");
    if (firstTime) {
        Print("初めての記録なので次の回から比べます（今回は %zu 件）\n", found.size());
        return;
    }
    const auto show = [](const char* label, const std::vector<std::string>& issues) {
        Print("%s: %zu 件\n", label, issues.size());
        for (const std::string& issue : issues) {
            Print("    %s\n", issue.c_str());
        }
    };
    show("新しく出た", fresh);
    show("前からある", known);
    if (complete) {
        show("今回は出なかった", missing);
    } else {
        Print("今回は出なかった物は数えません（全部の場所を最後まで回していないため）\n");
    }
}

/** @brief ふだんの時間と比べて重くなった所を差の大きい順に表示する */
void ComparePerfHistory(const fs::path& projectDirectory, const fs::path& gameExe, const std::vector<fs::path>& perfFiles) {
    if (perfFiles.empty()) {
        return;
    }
    const fs::path path = projectDirectory / kHistoryDirectory / kPerfHistoryFile;
    Json history = LoadObject(path);
    Json& records = history[ToUtf8(gameExe)];
    if (!records.is_object()) {
        records = Json::object();
    }
    size_t compared = 0;
    std::vector<HeavierPlace> heavier;
    for (const auto& [place, sections] : ReadPerfFiles(perfFiles)) {
        Json& placeRecord = records[place];
        if (!placeRecord.is_object()) {
            placeRecord = Json::object();
        }
        for (const auto& [section, values] : sections) {
            Json& record = placeRecord[section];
            std::vector<double> past;
            if (record.is_array()) {
                for (const Json& value : record) {
                    if (value.is_number()) {
                        past.push_back(value.get<double>());
                    }
                }
            }
            const double now = Median(values);
            if (!past.empty()) {
                ++compared;
                const double usual = Median(past);
                if (now >= usual * kHeavierRatio && now - usual >= kHeavierMs) {
                    heavier.push_back({ place + " の " + section, usual, now });
                }
            }
            past.push_back(now);
            if (past.size() > kKeptTimes) {
                past.erase(past.begin(), past.end() - static_cast<std::ptrdiff_t>(kKeptTimes));
            }
            record = past;
        }
    }
    SaveJson(path, history);

    Print("\n==== 前の回との差（重さ） ====\n");
    if (compared == 0) {
        Print("初めての記録なので次の回から比べます\n");
        return;
    }
    if (heavier.empty()) {
        Print("重くなった所はありません（%zu か所を比べました）\n", compared);
        return;
    }
    std::sort(heavier.begin(), heavier.end(), [](const HeavierPlace& a, const HeavierPlace& b) {
        return a.now - a.before > b.now - b.before;
    });
    Print("重くなった: %zu か所（%zu か所を比べました）\n", heavier.size(), compared);
    for (size_t i = 0; i < (std::min)(heavier.size(), kMaxPerfLines); ++i) {
        const HeavierPlace& item = heavier[i];
        Print("    %s: %.2f → %.2f ミリ秒（+%.0f%%）\n", item.name.c_str(), item.before, item.now, (item.now / item.before - 1.0) * kPercent);
    }
    if (compared >= kMinBusyPlaces && static_cast<double>(heavier.size()) >= static_cast<double>(compared) * kBusyRatio) {
        Print("ほとんど全部が重いので、ほかのアプリで PC が忙しかったのかもしれません\n");
    }
}
} // namespace bugHunt
