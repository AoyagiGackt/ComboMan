/**
 * @file StageEditorWorkflowPanel.h
 * @brief 編集中のレベルの制作手順と検証結果を表示し敵の出現とチェックポイントを設定する
 */
#pragma once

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
};
} // namespace engine::game
