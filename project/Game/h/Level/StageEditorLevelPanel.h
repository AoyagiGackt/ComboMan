/**
 * @file StageEditorLevelPanel.h
 * @brief 編集中のレベルの設定と起動するグラフを管理しひな形から別のレベルを開く
 */
#pragma once
#include <string>

namespace engine::game {
class StageEditor;

/** @brief 編集中のレベルの設定と起動するグラフを管理しひな形から別のレベルを開く */
class StageEditorLevelPanel {
public:
    /** @brief レベルタブで説明や開始位置を編集し空とゲームの型と常駐グラフを選ぶ */
    static void Render(StageEditor& editor);
    /** @brief お手本の一覧と新しいレベル名の入力欄を表示し選ばれたお手本の複製を開始する */
    static void RenderLevelTemplates(StageEditor& editor);
    /** @brief グラフタブで常駐グラフとフラグ起動の割り当てを編集し実行状態を確認する */
    static void RenderGraphPanel(StageEditor& editor);

private:
    /** @brief 空の画像候補を一覧にし選択した画像をシーンに反映する */
    static void RenderSkyPicker(StageEditor& editor);
    /** @brief 未保存の変更と同名ファイルがないことを確かめお手本とその常駐グラフを複製して開く */
    static bool CreateLevelFromTemplate(StageEditor& editor, const std::string& templatePath, const std::string& name);
    /** @brief グラフの一覧から選択されたパスを引数に反映し選択が変わったかを返す */
    static bool RenderGraphPathPicker(const char* id, std::string& path, bool allowNone);
    /** @brief フラグ起動グラフの紐付けを1行ずつ並べ、削除とノードエディタで開くボタンを付ける */
    static void RenderFlagGraphList(StageEditor& editor);
    /** @brief フラグ名とグラフを入力して紐付けを1つ足す欄を出す */
    static void RenderNewFlagGraph(StageEditor& editor);
    /** @brief 常駐グラフを選択し既存または新規のグラフを編集画面で開く */
    static void RenderResidentGraphPicker(StageEditor& editor);
    /** @brief レベル名と用途を表す接尾辞から既存ファイルと重ならないグラフのパスを求める */
    static std::string MakeNewGraphPath(const StageEditor& editor, const std::string& suffix);
};
} // namespace engine::game
