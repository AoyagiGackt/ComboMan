/**
 * @file StageEditorGameModePanel.h
 * @brief レベルのゲームの型に合わせて道と部品を編集し配置上の問題を点検する
 */
#pragma once
#include "StageEditorTypes.h"
#include <string>
#include <vector>

namespace engine::game {
class StageEditor;

/** @brief レベルのゲームの型に合わせて道と部品を編集し配置上の問題を点検する */
class StageEditorGameModePanel {
public:
    /** @brief 編集中のレベルの型を切り替え型に応じて道の点を編集する */
    static void Render(StageEditor& editor);
    /** @brief 選択中の型で推奨される部品を並べ押された部品を画面中央に置く */
    static void RenderRecommendedParts(StageEditor& editor);
    /** @brief レベル検証の一覧に渡すため型ごとの点検結果から説明文を集める */
    static std::vector<std::string> CollectGameModeIssues(const StageEditor& editor);
    /** @brief 部屋のひな形を保存し棚から選ばれた部屋をレベルに配置する */
    static void RenderRoomShelf(StageEditor& editor);

private:
    /** @brief 現在の型と配置を照合し問題の説明と適用できる修正を返す */
    static std::vector<GameModeCheck> CollectGameModeChecks(const StageEditor& editor);
    /** @brief 型の点検結果を表示し修正可能な項目に操作ボタンを付ける */
    static void RenderGameModeChecks(StageEditor& editor);
    /** @brief 点検で選ばれた修正を元に戻せるよう履歴を取って適用する */
    static void ApplyGameModeFix(StageEditor& editor, const GameModeCheck& check);
    /** @brief 選択中の型を基に設定を編集し指定された識別名で保存する */
    static void RenderGameModeMaker(StageEditor& editor);
};
} // namespace engine::game
