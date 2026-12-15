/**
 * @file CompareRuns.cpp
 * @brief 今の手順とAIの学び方を同じ種の組で回す（集計と書き出しはCompareSummary.cpp）
 */
#include "CompareRuns.h"
#include "TestReport.h"

namespace bugHunt {
namespace {
using engine::tests::testReport::Print;
} // namespace

/** @brief 比べる手法の一覧 */
const std::vector<CompareMethod>& CompareMethods() {
    static const std::vector<CompareMethod> sMethods = {
        { L"", "今の手順（決まった手順とでたらめ操作）" },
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

} // namespace bugHunt
