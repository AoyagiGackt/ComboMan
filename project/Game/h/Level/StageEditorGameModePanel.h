/**
 * @file StageEditorGameModePanel.h
 * @brief レベルのゲームの型に合わせて道と部品を編集し配置上の問題を点検する
 */
#pragma once
#include "GameModeLibrary.h"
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
#ifdef USE_IMGUI
    /** @brief ゲームの型の切り替え欄と説明文と操作一覧を描画する */
    static void RenderGameModeSelector(StageEditor& editor, const GameModeDesc& mode);
    /** @brief 道を使う型では道の概要と操作欄と点の一覧を描画し使わない型では残存する道の削除欄を出す */
    static void RenderPathEditor(StageEditor& editor, const GameModeDesc& mode);
    /** @brief 道の点の追加と挿入と削除と視点移動の操作ボタンを描画して編集結果を履歴付きで反映する */
    static void RenderPathActionButtons(StageEditor& editor);
    /** @brief 道の点の一覧を描画して選択中の点の位置と速さを編集できるようにする */
    static void RenderPathPointList(StageEditor& editor);
    /** @brief 新しい型の下書きが未開始の時に案内文と開始ボタンを描画して押されたら現在の型を複製する */
    static void RenderGameModeDraftStarter(StageEditor& editor);
    /** @brief 新しい型の表示名と識別名と説明の入力欄を描画する、識別名が有効ならtrueを返す */
    static bool RenderGameModeDraftMetadata(StageEditor& editor);
    /** @brief 下書きの型を保存して適用するボタンと中止ボタンを描画して結果をステータスへ反映する */
    static void RenderGameModeDraftActions(StageEditor& editor, bool validId);
#endif
};
} // namespace engine::game
