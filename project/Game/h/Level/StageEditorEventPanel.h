/**
 * @file StageEditorEventPanel.h
 * @brief 発生条件と配置物を結び付けレベル内のイベント接続を編集する
 */
#pragma once
#include <string>
#include <vector>

namespace engine::game {
class StageEditor;

/** @brief 発生条件と配置物を結び付けレベル内のイベント接続を編集する */
class StageEditorEventPanel {
public:
    /** @brief イベントタブが選ばれている間、発生条件と動作対象の選択から接続の解除までを扱う */
    static void Render(StageEditor& editor);

private:
    /** @brief 選んだひな形の配置物とトリガーを画面中央にまとめて追加する */
    static void RenderEventTemplateButtons(StageEditor& editor);
    /** @brief 配置済みの発生条件を列挙し接続元に使う項目を選ぶ */
    static void RenderEventSourceSelector(StageEditor& editor);
    /** @brief 配置物から接続先を選び、現在の選択物も候補に反映する */
    static void RenderEventTargetSelector(StageEditor& editor);
    /** @brief 接続時に対象へ設定する動作と開始までの遅延を入力する */
    static void RenderEventActionSettings(StageEditor& editor);
    /** @brief 有効な接続元と対象が選ばれた時に履歴を取り動作条件を対象に設定する */
    static void RenderEventConnectButton(StageEditor& editor);
    /** @brief 発生条件ごとに接続先を表示し選んだ対象の接続を解除できるようにする */
    static void RenderEventConnectionList(StageEditor& editor);
    /** @brief 指定フラグを有効化条件に使う配置物の添字を配置順に集める */
    static std::vector<int> CollectEventTargets(const StageEditor& editor, const std::string& flag);
};
} // namespace engine::game
