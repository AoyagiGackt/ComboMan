/** @file BugHuntHistory.h
 * @brief 前に回した時の記録と比べて見つけた物と重さの差を表示する
 */
#pragma once
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace bugHunt {
/**
 * @brief 見つけた不具合の候補を前の記録と比べて表示し記録を書き直す
 * @param found 今回見つけた物（種類と相手）
 * @param complete 全部の場所を最後まで回したか（違う時は、出なかった物を数えない）
 */
void CompareIssueHistory(const std::filesystem::path& projectDirectory, const std::set<std::string>& found, bool complete);
/**
 * @brief 決まった場所での重さを前の記録と比べて表示し記録を書き直す
 * @param gameExe 起動したゲーム（DebugとReleaseの重さを混ぜないため記録を分ける）
 * @param perfFiles 今回ゲームが書いた重さの記録
 */
void ComparePerfHistory(const std::filesystem::path& projectDirectory, const std::filesystem::path& gameExe,
    const std::vector<std::filesystem::path>& perfFiles);
} // namespace bugHunt
