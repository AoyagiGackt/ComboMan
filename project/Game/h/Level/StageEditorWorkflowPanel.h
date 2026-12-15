/**
 * @file StageEditorWorkflowPanel.h
 * @brief 編集中のレベルの制作手順と検証結果を表示し敵の出現とチェックポイントを設定する
 */
#pragma once
#include <string>
#include <vector>

namespace engine::game {
class StageEditor;

/** @brief 編集中のレベルの制作手順と検証結果を表示し敵の出現とチェックポイントを設定する */
class StageEditorWorkflowPanel {
public:
    /** @brief 制作タブでプレハブや検証結果を扱い、編集中のレベルからテストを開始する */
    static void Render(StageEditor& editor);
    /** @brief 敵の種類と数と開始条件に従い、画面中央を基準に出現地点をまとめて生成する */
    static void RenderWavePanel(StageEditor& editor);
    /** @brief レベルの配置とイベント接続を調べ問題のある位置をビューで確認できるようにする */
    static void RenderStageAnalysisPanel(StageEditor& editor);
    /** @brief 最後に保存した状態と現在のレベルを比較し変更点を表示する */
    static void RenderDiffPanel(StageEditor& editor);
    /** @brief 編集操作の一覧と制作時の確認項目をヘルプ画面に表示する */
    static void RenderEditorHelpPanel(StageEditor& editor);
    /** @brief 実行中のフラグを参照しプレイヤーの開始位置を基準にチェックポイントを追加する */
    static void RenderFlagsPanel(StageEditor& editor);

private:
    /** @brief 敵グループと全滅条件の食い違いと、重なった配置物を調べてfindingsの後ろへ足す */
    static void CollectLayoutFindings(const StageEditor& editor, std::vector<std::string>& findings);
    /** @brief 出現位置の埋まりと合図のつながりとクリアの条件を点検して問題があれば対象へ移動するボタンと並べる */
    static void RenderLocationCheck(StageEditor& editor);
    /** @brief テストを始める位置のボタンと、カメラとグリッド線の補助を出す */
    static void RenderTestControls(StageEditor& editor);
    /** @brief 選択中の配置物をプレハブとして保存する欄と、画面中央へ置くボタンを出す */
    static void RenderPrefabControls(StageEditor& editor);
    /** @brief 保存前検証を実行するボタンを出して見つかった問題には対象の配置物へ移動するボタンを付けて並べる */
    static void RenderValidation(StageEditor& editor);
    /** @brief 通常保存より新しい自動保存があれば復旧するかを1度だけ聞く、復旧した内容は未保存として扱う */
    static void RenderAutoSaveRecovery(StageEditor& editor);
};
} // namespace engine::game
