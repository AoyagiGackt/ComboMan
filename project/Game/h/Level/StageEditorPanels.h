/**
 * @file StageEditorPanels.h
 * @brief ステージ編集の階層表示と詳細編集パネルを分担するファイル
 */
#pragma once
#include <string>

namespace engine::game {
class StageEditor;
struct ObjectDesc;

/**
 * @brief ステージ要素を階層構造で提示するパネル
 * @details 配置物、トリガー、外部エンティティの選択操作と階層表示を担当する
 */
class StageEditorHierarchyPanel {
public:
    /**
     * @brief 現在の編集内容から階層パネルを描画する
     * @param editor 編集状態を所有するエディタ
     * @return なし
     */
    static void Render(StageEditor& editor);

private:
    /** @brief 制作の4手順がどこまで済んだかを配置物から数えて出して次の手順のパネルを開くボタンを並べる */
    static void RenderProductionGuide(StageEditor& editor);
    /** @brief 制作ガイドの進捗チェックリストと、開く/保存等のファイル操作行を描画する */
    static void RenderGuideAndFileActions(StageEditor& editor);
    /** @brief オブジェクト・エンティティ・トリガーの各ツリーをまとめて描画する（RenderObjectTree等の呼び出し元） */
    static void RenderEntityBrowser(StageEditor& editor);
    // RenderEntityBrowserの下請け（責務ごとに分割）
    /** @brief ゲームカメラの位置・回転を編集するセクションを描画する */
    static void RenderCameraSection(StageEditor& editor);
    /** @brief 編集中のファイル名とレベルの一覧を出す、別のレベルが選ばれたらrequestOpenを立ててrequestedPathに入れる */
    static void RenderLevelFileCombo(StageEditor& editor, bool& requestOpen, std::string& requestedPath);
    /** @brief 新規レベル名の欄と作成ボタンを出す、未保存の変更があれば確認してから作って開く */
    static void RenderNewLevelCreation(StageEditor& editor);
    /** @brief 開くレベルのパスの欄と開くボタンを出す、押されたらrequestOpenを立ててrequestedPathを入力したパスにする */
    static void RenderLevelPathInput(StageEditor& editor, bool& requestOpen, std::string& requestedPath);
    /** @brief 頼まれたレベルを開く、未保存の変更があれば破棄してよいかを確かめてから開く */
    static void OpenRequestedLevel(StageEditor& editor, bool requestOpen, const std::string& requestedPath);
    /** @brief 元に戻すとやり直すのボタンと、選んだ発生条件のフラグを立てて試すボタンを出す */
    static void RenderUndoAndConditionTest(StageEditor& editor);
    /** @brief スナップの設定と親子付けを始めるボタンを出す */
    static void RenderSnapAndParentLink(StageEditor& editor);
    /** @brief レベルファイルの開く/保存、元に戻す/やり直す、スナップ、親子リンク等の操作行を描画する */
    static void RenderFileAndHistoryActions(StageEditor& editor);
    /** @brief 土台のレベルをファイルに書き出して書けたらそのファイルを開く（書けなければ知らせる） */
    static void CreateAndOpenNewLevel(StageEditor& editor, const std::string& newPath);
    /** @brief 階層検索ボックスを描画して小文字化した検索語を返す（空なら全件一致扱い） */
    static std::string RenderSearchBar(StageEditor& editor);
    /** @brief 追加ボタンで開くメニューを出して選ばれた種類を見えている画面の中央へ置く */
    static void RenderAddObjectMenu(StageEditor& editor);
    /** @brief 検索語と種類の両方に一致する配置物を、件数と位置を付けて平らに並べる */
    static void RenderMatchingObjects(StageEditor& editor, const std::string& searchTextLower);
    /** @brief オブジェクトのツリー（新規追加ポップアップ・検索一致時のフラット表示・通常時の親子階層表示）を描画する */
    static void RenderObjectTree(StageEditor& editor, const std::string& searchTextLower);
    /** @brief エンティティ（Player/Enemy等の外部登録実体）の一覧を描画する */
    static void RenderExternalEntityList(StageEditor& editor, const std::string& searchTextLower);
    /** @brief トリガーの一覧と新規追加ボタンを描画する */
    static void RenderTriggerList(StageEditor& editor, const std::string& searchTextLower);
    /** @brief 選択中の配置物/トリガーに対する削除・複製・コピー&ペーストのボタン行を描画する */
    static void RenderSelectionActions(StageEditor& editor);
};

/**
 * @brief 選択対象の設定を編集するパネル
 * @details 対象種別に応じたプロパティ表示、Undo記録、実体への反映を担当する
 */
class StageEditorInspectorPanel {
public:
    /**
     * @brief 現在の選択対象に対応する詳細パネルを描画する
     * @param editor 編集状態を所有するエディタ
     * @return なし
     */
    static void Render(StageEditor& editor);

    // 選択種別ごとの詳細パネル（StageEditor::ISelectionKind::DrawInspectorから呼ぶ）
    /** @brief 選択中が配置物の場合の詳細パネルをまとめて描画する（下記Render*の呼び出し元） */
    static bool RenderObjectInspector(StageEditor& editor);
    /** @brief 選択中がトリガーの場合の詳細パネル（位置・半径・フラグ・成立条件）を描画する */
    static bool RenderTriggerInspector(StageEditor& editor);
    /** @brief 選択中が外部登録エンティティ(Player/Enemy等)の場合の詳細パネル（位置のみ）を描画する */
    static bool RenderExternalInspector(StageEditor& editor);

private:
    /** @brief 有効/無効・名前・親子関係を編集するセクションを描画する */
    static void RenderObjectIdentity(StageEditor& editor, bool& structuralDirty);
    /** @brief モデル/テクスチャ/種類（static・row）等、見た目に関するセクションを描画する */
    static void RenderObjectVisual(StageEditor& editor, bool& structuralDirty);
    /** @brief アセットパスの直接入力とファイル選択を、Undo記録と再生成判定を伴って編集する */
    static void RenderAssetPath(StageEditor& editor, const char* label, const char* browseLabel,
        const char* filter, std::string& path, bool& structuralDirty);
    /** @brief 位置の欄を出して複数選択中は動かした差分をほかの選択物にも加える */
    static void RenderObjectPosition(StageEditor& editor, bool& transformDirty);
    /** @brief 回転と拡縮の欄を出して複数選択中は変わった差分をほかの選択物にも加える */
    static void RenderObjectRotationAndScale(StageEditor& editor, bool& transformDirty);
    /** @brief ライティングと当たり判定の切り替えを出す、押すたびに元に戻せる履歴を残す */
    static void RenderObjectLightingAndSolid(StageEditor& editor, ObjectDesc& desc, bool& transformDirty);
    /** @brief 列配置の軸と個数と間隔を編集する、軸か個数が変わると実体の作り直しを要求する */
    static void RenderRowPlacement(StageEditor& editor, bool& structuralDirty, bool& transformDirty);
    /** @brief 位置・回転・スケール・並べ方（軸/個数/間隔）を編集するセクションを描画する */
    static void RenderObjectTransform(StageEditor& editor, bool& structuralDirty, bool& transformDirty);
    /** @brief 有効化フラグ・敵グループ・巡回ルート・ギミック動作等、種別固有のゲームプレイ設定を編集するセクションを描画する */
    static void RenderObjectGameplay(StageEditor& editor, bool& structuralDirty);
    /** @brief kind=="ui_text"の表示文字列・色・太字・大きさ・座標基準を編集するセクションを描画する */
    static void RenderObjectText(StageEditor& editor);
    /**
     * @brief screen座標のui_textが編集パネルの下に隠れてドラッグできない場合に警告して見える位置へ逃がすボタンを出す
     * @note RecordUndoSnapshotNow()がStageEditorのprivateなので、friendのこのクラスのメンバーとして実装する
     */
    static void RenderScreenAnchorOcclusionWarning(StageEditor& editor, ObjectDesc& desc);
};
} // namespace engine::game
