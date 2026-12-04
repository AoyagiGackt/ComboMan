/**
 * @file CompareRuns.h
 * @brief 今の手順と AI の学び方を、同じ種の組で順番に回して比べる
 * @note 1回目の種で 今の手順 → 表の Q 学習 → ネットの Q 学習、2回目の種で同じ順…のように手法を入れ替えながら回す
 *       (手法ごとにまとめて回すより、PC の状態の変化がどの手法にも同じように効く)
 *       ふだんは BugHuntRunner が手法ごとに1列にして同時に回し、RunComparison は --lanes が手法の数より少ない時の1回ずつの回し方
 *       回し終えたら、比べる記録に増えた行を手法ごとにまとめて画面に出し、同じ場所に compare_～.md を書く
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace bugHunt {

/** @brief 比べる手法1つ */
struct CompareMethod {
    std::wstring agent; ///< ゲームへ渡す --agent の値（空なら今の手順のまま）
    std::string label; ///< 画面に出す名前
};

/** @brief 比べる手法の一覧（今の手順・AI の操作で常にランダム・表の Q 学習・ネットの Q 学習） */
const std::vector<CompareMethod>& CompareMethods();

/**
 * @brief 手法を入れ替えながら同じ種の組で回す
 * @param runsPerMethod 手法ごとに回す回数
 * @param firstSeed 1回目の種（2回目からは1ずつ足す）
 * @param runOne 1回回す（手法と種を受け取り、続けてよければ true、中断なら false）
 * @return 最後まで回したら true
 */
bool RunComparison(int runsPerMethod, uint32_t firstSeed, const std::function<bool(const CompareMethod&, uint32_t)>& runOne);

/** @brief 比べる記録の今の行数（比べ始める前に覚えて、後から増えた行だけをまとめる） */
size_t CountExperimentRows(const std::filesystem::path& directory);

/**
 * @brief 増えた行を手法ごとにまとめて画面に出し、まとめのファイルを書く
 * @param directory 比べる記録の場所
 * @param firstRow 比べ始める前の行数
 * @param firstSeed 1回目の種
 * @param runsPerMethod 手法ごとに回した回数
 * @return 書いたまとめのファイル（書けなければ空）
 */
std::filesystem::path SummarizeComparison(const std::filesystem::path& directory, size_t firstRow, uint32_t firstSeed, int runsPerMethod);

} // namespace bugHunt
