/**
 * @file CompareRuns.h
 * @brief 今の手順とAIの学び方を、同じ種の組で順番に回して比べる
 * @note 1回目の種で 今の手順 → 表のQ学習 → ネットのQ学習、2回目の種で同じ順…のように手法を入れ替えながら回す
 *       (手法ごとにまとめて回すより、PCの状態の変化がどの手法にも同じように効く)
 *       ふだんはBugHuntRunnerが手法ごとに1列にして同時に回してRunComparisonは--lanesが手法の数より少ない時の1回ずつの回し方
 *       回し終えた後のまとめとcompare_～.mdの書き出しはCompareSummaryが受け持つ
 */
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bugHunt {

/** @brief 比べる手法1つ */
struct CompareMethod {
    std::wstring agent; ///< ゲームへ渡す--agentの値（空なら今の手順のまま）
    std::string label; ///< 画面に出す名前
};

/** @brief 比べる手法の一覧（今の手順・AIの操作で常にランダム・表のQ学習・ネットのQ学習） */
const std::vector<CompareMethod>& CompareMethods();

/**
 * @brief 手法を入れ替えながら同じ種の組で回す
 * @param runsPerMethod 手法ごとに回す回数
 * @param firstSeed 1回目の種（2回目からは1ずつ足す）
 * @param runOne 1回回す（手法と種を受け取り、続けてよければtrue、中断ならfalse）
 * @return 最後まで回したらtrue
 */
bool RunComparison(int runsPerMethod, uint32_t firstSeed, const std::function<bool(const CompareMethod&, uint32_t)>& runOne);

} // namespace bugHunt
