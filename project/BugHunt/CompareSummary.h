/**
 * @file CompareSummary.h
 * @brief 比べた回の記録を手法ごとに集計して画面とまとめのファイルへ書き出す
 * @note 回し方はCompareRuns、集計の指標や表の形を変える時はこのファイルだけを直す
 */
#pragma once
#include <cstdint>
#include <filesystem>

namespace bugHunt {

/**
 * @brief 比べる記録の今の大きさ（比べ始める前に覚えて、後から書き足された分だけをまとめる）
 * @param directory 比べる記録の場所
 * @return 記録のファイルのバイト数（無ければ0）
 */
std::uintmax_t ExperimentLogSize(const std::filesystem::path& directory);

/**
 * @brief 書き足された行を手法ごとにまとめて画面に出してまとめのファイルを書く
 * @param directory 比べる記録の場所
 * @param startOffset 比べ始める前の記録の大きさ（ここから後ろだけを読む）
 * @param firstSeed 1回目の種
 * @param runsPerMethod 手法ごとに回した回数
 * @return 書いたまとめのファイル（書けなければ空）
 */
std::filesystem::path SummarizeComparison(const std::filesystem::path& directory, std::uintmax_t startOffset, uint32_t firstSeed, int runsPerMethod);

} // namespace bugHunt
