/**
 * @file StageEditorWorkflowPanels.cpp
 * @brief 制作手順・配置メニュー・解析・差分・ヘルプの表示と敵の出現地点の一括生成
 */
#include "StageEditor.h"
#include "StageEditorWorkflowPanel.h"
#ifdef USE_IMGUI
#include "Camera.h"
#include "DiagnosticsDraw.h"
#include "StageEditorPlaytest.h"
#include "EditorUI.h"
#include "EnemyEntity.h"
#include "GameFlags.h"
#include "GraphEditor.h"
#include "GameRules.h"
#include "ObjectKind.h"
#include "Object3d.h"
#include "KnightEnemy.h"
#include "StageEditorPanels.h"
#include "SceneManager.h"
#include "StageEditorPrefabService.h"
#include "StageEditorUiStyle.h"
#include "WinApp.h"
#include <algorithm>
#include <cfloat>
#include <imgui.h>
#include <iterator>
#include <set>
#endif
using namespace engine::graphics;

#ifdef USE_IMGUI

namespace engine::game {
namespace {
namespace editorUi = engine::game::stageEditorUiStyle;

constexpr int kMaxWaveEnemyCount = 32;
constexpr float kMinWaveSpacing = 0.5f;
constexpr float kMaxWaveSpacing = 20.0f;
constexpr ImVec2 kWideButtonSize = { editorUi::kWideButtonWidth, 0.0f };
constexpr ImVec2 kButtonSize = { editorUi::kButtonWidth, 0.0f };


// ヘルプの操作一覧に並べるキー割り当て（HandleEditorShortcuts・StageEditorViewport::UpdateCamera等の実装と揃える）
struct ControlBinding {
    const char* key;
    const char* action;
};

/** @brief 操作ヘルプの見出しとその節に並べるキー割り当て */
struct ControlSection {
    const char* title;
    const ControlBinding* bindings;
    int count;
};

constexpr ControlBinding kGeneralControls[] = {
    { "F2", "エディタの表示/非表示" },
    { "F4", "編集パネルを隠してゲーム画面を広く見る" },
    { "Ctrl+S", "保存" },
    { "Ctrl+Z / Ctrl+Y", "元に戻す / やり直す" },
};

constexpr ControlBinding kCameraControls[] = {
    { "右ボタン押しながら WASD", "カメラを上下左右へ移動（カメラが遠いほど速い、Shiftでさらに速く）" },
    { "右ボタン押しながら Q / E", "カメラを奥 / 手前へ移動" },
    { "マウスホイール", "カーソルの位置へズーム（カメラが遠いほど大きく動く）" },
    { "中ボタンドラッグ", "カメラを平行移動" },
    { "F", "選択物へカメラを寄せる（未選択ならプレイヤー）" },
};

constexpr ControlBinding kSelectionControls[] = {
    { "左クリック", "選択（小さい物・印の近くの物を優先、複数選択の中を押すとその1つだけに）" },
    { "Ctrl+左クリック", "選択に追加 / 選択中の物は選択から外す" },
    { "何も無い所から左ドラッグ", "範囲選択" },
    { "Ctrl+A", "すべての配置物を選択" },
    { "右クリック", "その場のメニュー（配置・テスト開始など）" },
};

constexpr ControlBinding kTransformControls[] = {
    { "W / E / R", "移動 / 回転 / 拡縮ツールに切り替え" },
    { "左ドラッグ", "選択物を動かす（ハンドルの軸を掴むとその軸だけ、複数選択はまとめて動く、ビューの外へ出ても続く）" },
    { "Shift+ドラッグ", "奥行き(Z)方向へ移動" },
    { "Ctrl+Enter / End", "ここから遊ぶ / 選んだ物を床に下ろす" },
    { "Ctrl+ドラッグ", "グリッドに揃える / 回転は設定した角度刻み / 拡縮は0.1刻み" },
    { "矢印キー", "少しずつ動かす（Shift+上下で奥行き）" },
};

constexpr ControlBinding kUILayoutControls[] = {
    { "印をドラッグ", "画面UIを動かす（Ctrlで10px刻み Shiftで縦か横だけ）" },
    { "印を選んで矢印キー", "1pxずつ動かす（Shiftで10px）" },
    { "Alt+クリック", "印を無視して下の配置物を選ぶ" },
    { "U", "印と画面UIパネルの表示を切り替える" },
    { "Ctrl+S", "レベルと一緒に画面UIの位置も保存する" },
};

constexpr ControlBinding kEditControls[] = {
    { "Ctrl+D", "複製" },
    { "Ctrl+C / Ctrl+V", "コピー / 貼り付け" },
    { "Delete", "削除" },
};

constexpr ControlSection kControlSections[] = {
    { "全体", kGeneralControls, static_cast<int>(std::size(kGeneralControls)) },
    { "カメラ", kCameraControls, static_cast<int>(std::size(kCameraControls)) },
    { "選択", kSelectionControls, static_cast<int>(std::size(kSelectionControls)) },
    { "移動・回転・拡縮", kTransformControls, static_cast<int>(std::size(kTransformControls)) },
    { "画面UIの印", kUILayoutControls, static_cast<int>(std::size(kUILayoutControls)) },
    { "編集", kEditControls, static_cast<int>(std::size(kEditControls)) },
};

constexpr int kControlTableColumns = 2;
constexpr float kControlKeyColumnWidth = 190.0f;

/** @brief 操作一覧を項目ごとの表で描く */
void DrawControlsReference() {
    ImGui::TextDisabled("カメラとマウス操作は中央のシーンビュー上で行う / 文字入力中はショートカット無効");
    for (const ControlSection& section : kControlSections) {
        ImGui::SeparatorText(section.title);
        if (!ImGui::BeginTable(section.title, kControlTableColumns, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
            continue;
        }
        ImGui::TableSetupColumn("キー", ImGuiTableColumnFlags_WidthFixed, kControlKeyColumnWidth);
        ImGui::TableSetupColumn("動作", ImGuiTableColumnFlags_WidthStretch);
        for (int i = 0; i < section.count; ++i) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextColored(editorUi::kChangedColor, "%s", section.bindings[i].key);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", section.bindings[i].action);
        }
        ImGui::EndTable();
    }
}

/** @brief 点が床や壁のどれかの内側にあるかを調べる */
bool IsInsideAny(const std::vector<AABB>& floors, const Vector3& point) {
    return std::any_of(floors.begin(), floors.end(), [&](const AABB& box) {
        return point.x > box.min.x && point.x < box.max.x && point.y > box.min.y && point.y < box.max.y
            && point.z > box.min.z && point.z < box.max.z;
    });
}

/** @brief 制作の手順と配置物の種類と困った時の確認を出す */
void DrawStageMakingGuide() {
    ImGui::SeparatorText("最初のステージを作る手順");
    ImGui::TextWrapped("この手順では部屋に入ると敵が出現し全滅すると出口が開く場面を作成します");
    // 手順は見出し行とその下の補足説明を組にして並べる
    ImGui::BulletText("1  アセットパレットから床と壁を配置する");
    ImGui::TextWrapped("   配置物を選択し詳細設定の当たり判定を有効にします、床や壁はプレイヤーが通り抜けないsolid配置物にします");
    ImGui::BulletText("2  イベントパネルの戦闘部屋テンプレートを生成する");
    ImGui::TextWrapped("   進入トリガー、敵の出現地点、全滅条件、出口、カメラ演出が一括で作られます、初回はここから始めるのが簡単です");
    ImGui::BulletText("3  中央ビューで各部品を選択して位置を調整する");
    ImGui::TextWrapped("   入口に水色のトリガー、戦闘場所に敵の出現地点、奥に出口を移動します、右の詳細設定で数値も直接変更できます");
    // 後半は確認と保存の手順
    ImGui::BulletText("4  上部のテストを押し実際に入口から通して遊ぶ");
    ImGui::TextWrapped("   敵が出ない場合はイベントの現在の接続を確認します、出口が開かない場合は敵グループ名と全滅条件のグループ名を揃えます");
    ImGui::BulletText("5  制作パネルで保存前検証を行い、問題がなければ保存する");

    // 種類・イベントの考え方・困った時の確認は、必要な時だけ開く折りたたみにする
    if (ImGui::CollapsingHeader("配置物の種類")) {
        ImGui::BulletText("地形  見た目と当たり判定を持つ床や壁を作る");
        ImGui::BulletText("敵  ステージ開始時から存在する敵を置く");
        ImGui::BulletText("出現地点  条件成立後に敵を出現させる");
        ImGui::BulletText("ギミック  扉、足場、点滅、移動など条件で動く物を作る");
        ImGui::BulletText("イベント条件  敵グループ全滅などを次の動作へつなぐ");
        ImGui::BulletText("カメラ地点  条件成立時に指定位置と角度へカメラを移動する");
        ImGui::BulletText("トリガー  プレイヤーが範囲へ入ったことを条件にする");
    }
    // イベントを3つの問いに分けて説明する
    if (ImGui::CollapsingHeader("イベントの考え方")) {
        ImGui::TextWrapped("イベントはいつ、何をどうするの3項目で作ります");
        ImGui::BulletText("いつ  進入トリガー、敵グループ全滅などを選ぶ");
        ImGui::BulletText("何を  敵の出現地点、扉、カメラ地点を選ぶ");
        ImGui::BulletText("どうする  有効化または無効化と実行までの秒数を選ぶ");
        ImGui::TextWrapped("一つの条件から複数の対象へ接続できます、敵を出し扉を閉めカメラを動かす処理を同じ進入トリガーから作れます");
    }
    // よくある症状とまず確かめる場所の組
    if (ImGui::CollapsingHeader("困ったとき")) {
        ImGui::BulletText("敵が出ない  開始条件と出現地点の接続、対象の有効設定を確認する");
        ImGui::BulletText("出口が開かない  敵と全滅条件のグループ名を確認する");
        ImGui::BulletText("選択できない  中央シーンビュー内でクリックしパネル上では操作しない");
        ImGui::BulletText("カメラが戻らない  カメラ地点の保持時間と次のカメラ演出を確認する");
        ImGui::BulletText("変更が消えた  未保存表示を確認し Ctrl+Sで保存する");
        ImGui::BulletText("原因が分からない  制作パネルの保存前検証とステージ解析を実行する");
    }
}
} // namespace

/** @brief テストを始める位置のボタンと、カメラとグリッド線の補助を出す */
void StageEditorWorkflowPanel::RenderTestControls(StageEditor& editor) {
    // 画面中央・選択位置からのテスト開始と、カメラ・グリッドの補助
    ImGui::SeparatorText("テスト");
    stagePlaytest::Controls(editor);
    if (ImGui::Button("画面中央からテスト", kWideButtonSize)) {
        editor.StartPlayTestOrWarn(editor.ViewCenterOnGround());
    }
    ImGui::SameLine();
    // 何も選んでいない時は開始位置が決まらないので押せなくする
    ImGui::BeginDisabled(editor.selKind_ == StageEditor::SelKind::kNone);
    if (ImGui::Button("選択位置からテスト", kWideButtonSize)) {
        editor.PlayFromHere();
    }
    ImGui::EndDisabled();
    editorUI::HelpMarker("プレイヤーをその場所へ移してテストを始めます、後半の区画を何度も確かめる時に使います、F2で編集へ戻ります");
    if (ImGui::Button("選択へカメラ (F)", kWideButtonSize)) {
        editor.FocusCameraOnSelection();
    }
    ImGui::SameLine();
    ImGui::Checkbox("グリッド線", &editor.showGrid_);
    editorUI::HelpMarker("スナップON中、スナップ間隔のグリッド線を表示します、矢印キーで選択物をスナップ間隔ぶん動かせます（Shift+上下で奥行き）");
}

/** @brief 選択中の配置物をプレハブとして保存する欄と、画面中央へ置くボタンを出す */
void StageEditorWorkflowPanel::RenderPrefabControls(StageEditor& editor) {
    // 選択物をプレハブとして保存・画面中央へ配置
    ImGui::SeparatorText("プレハブ");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##prefabName", "英数字のプレハブ名", editor.prefabName_, sizeof(editor.prefabName_));
    // 保存できるのは配置物を選んでいる時だけ
    ImGui::BeginDisabled(editor.selKind_ != StageEditor::SelKind::kObject);
    if (ImGui::Button("選択物を保存", kWideButtonSize)) {
        editor.SaveSelectedPrefab();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("配置", kWideButtonSize)) {
        editor.InstantiatePrefab();
    }
}

/** @brief 保存前検証を実行するボタンを出して見つかった問題には対象の配置物へ移動するボタンを付けて並べる */
void StageEditorWorkflowPanel::RenderValidation(StageEditor& editor) {
    // 保存前検証を実行し問題の数を知らせる
    if (ImGui::Button("保存前検証", ImVec2(-1.0f, 0.0f))) {
        // 結果は下の一覧で見られるよう残しておく
        editor.validationIssues_ = editor.ValidateLevel();
        editor.statusMessage_ = editor.validationIssues_.empty()
            ? "検証完了: 問題はありません"
            : "検証完了: " + std::to_string(editor.validationIssues_.size()) + "件の問題があります";
        editor.statusTimer_ = StageEditor::kStatusLongSeconds;
    }
    // 問題があった時だけ、1件ずつ移動ボタンと問題文を並べる
    if (!editor.validationIssues_.empty() && ImGui::TreeNode("検証結果")) {
        for (int issueIndex = 0; issueIndex < static_cast<int>(editor.validationIssues_.size()); ++issueIndex) {
            const std::string& issue = editor.validationIssues_[issueIndex];
            // 移動ボタンが並ぶので問題の番号で区別する
            ImGui::PushID(issueIndex);
            // 問題文に名前が含まれる配置物を選び、カメラをそこへ寄せる
            if (ImGui::SmallButton("移動")) {
                for (int objectIndex = 0; objectIndex < static_cast<int>(editor.objects_.size()); ++objectIndex) {
                    if (!editor.objects_[objectIndex].desc.name.empty()
                        && issue.find(editor.objects_[objectIndex].desc.name) != std::string::npos) {
                        editor.selKind_ = StageEditor::SelKind::kObject;
                        editor.selIndex_ = objectIndex;
                        editor.selectedObjectIndices_ = { objectIndex };
                        // 奥行きは変えず横と高さだけを配置物に合わせる
                        if (editor.camera_) {
                            const Vector3 target = editor.WorldPositionOf(editor.objects_[objectIndex].desc);
                            editor.camera_->SetTranslate({ target.x, target.y, editor.camera_->GetTranslate().z });
                        }
                        break;
                    }
                }
            }
            ImGui::SameLine();
            ImGui::TextWrapped("%s", issue.c_str());
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
}

/** @brief 通常保存より新しい自動保存があれば復旧するかを1度だけ聞く、復旧した内容は未保存として扱う */
void StageEditorWorkflowPanel::RenderAutoSaveRecovery(StageEditor& editor) {
    // 通常保存より新しい自動保存が見つかったら、復旧するかを1度だけ聞く
    if (editor.recoveryAvailable_) {
        ImGui::OpenPopup("自動保存の復旧");
        editor.recoveryAvailable_ = false;
    }
    if (ImGui::BeginPopupModal("自動保存の復旧", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("通常保存より新しい自動保存データがあります");
        if (ImGui::Button("復旧する", kButtonSize)) {
            // 自動保存を読み、元に戻す履歴と同じ形にして丸ごと差し替える（復旧後は未保存扱い）
            LevelData recovered = levelLoader::Load(editor.recoveryPath_);
            StageEditor::LevelSnapshot snapshot;
            snapshot.objects = std::move(recovered.objects);
            snapshot.triggers = std::move(recovered.triggers);
            snapshot.checkpoints = std::move(recovered.checkpoints);
            snapshot.playerSpawn = recovered.playerSpawn;
            snapshot.enemySpawn = recovered.enemySpawn;
            snapshot.graphPath = recovered.graphPath;
            snapshot.flagGraphs = recovered.flagGraphs;
            snapshot.sky = recovered.sky;
            snapshot.gameMode = recovered.gameMode;
            snapshot.path = recovered.path;
            editor.ApplySnapshot(snapshot);
            editor.dirty_ = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("使用しない", kButtonSize)) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

/** @brief プレハブ、検証、自動保存、編集とテストの切り替えをまとめて表示する */
void StageEditorWorkflowPanel::Render(StageEditor& editor) {
    // 補助パネル領域のタブとして出す
    if (!ImGui::BeginTabItem("編集ワークフロー", &editor.showWorkflowPanel_)) {
        return;
    }

    // 編集とテストプレイの切り替えと、今どちらの状態かの表示
    if (ImGui::Button(editor.playTestMode_ ? "編集モードへ戻る" : "現在の配置でテスト", ImVec2(-1.0f, 0.0f))) {
        editor.SetPlayTestMode(!editor.playTestMode_);
    }
    ImGui::TextDisabled(editor.playTestMode_ ? "ゲーム更新中  F2で終了" : "ゲーム停止中  配置を安全に編集できます");

    RenderTestControls(editor);

    // ドラッグで動かす時の軸の制限
    ImGui::SeparatorText("移動ギズモ");
    ImGui::RadioButton("自由", &editor.viewDrag_.gizmoAxis, stageEditorUiStyle::kGizmoAxisFree);
    ImGui::SameLine();
    ImGui::RadioButton("X", &editor.viewDrag_.gizmoAxis, stageEditorUiStyle::kGizmoAxisX);
    ImGui::SameLine();
    ImGui::RadioButton("Y", &editor.viewDrag_.gizmoAxis, stageEditorUiStyle::kGizmoAxisY);
    ImGui::SameLine();
    ImGui::RadioButton("Z", &editor.viewDrag_.gizmoAxis, stageEditorUiStyle::kGizmoAxisZ);

    RenderPrefabControls(editor);

    // 自動保存の切り替えと、解析・差分・ヘルプの各パネルを開くボタン
    ImGui::Checkbox("30秒ごとに自動保存", &editor.autoSaveEnabled_);
    if (ImGui::Button("ステージ解析")) {
        editor.showStageAnalysis_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("保存差分")) {
        editor.showSavedDiff_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("ヘルプ")) {
        editor.showEditorHelp_ = true;
    }
    RenderValidation(editor);

    RenderAutoSaveRecovery(editor);
    ImGui::EndTabItem();
}

/** @brief 右クリックのメニューに置ける物を並べ、選ばれた種類をatに置く */
void StageEditor::RenderPlacementMenu(const Vector3& at) {
    /** @brief 右クリックの位置に置ける配置物（メニューの表示名と種類名） */
    struct PlaceMenuItem {
        const char* label;
        const char* kind;
    };
    static constexpr PlaceMenuItem kPlaceItems[] = {
        { "ブロック", "prop" },
        { "収集物", "pickup" },
        { "壊せる物", "breakable" },
        { "敵（剣）", "enemy_basic" },
        { "敵：ナイト", "enemy_knight" },
        { "出現ポイント", "spawn_point" },
        { "ギミック", "gimmick" },
    };
    static constexpr PlaceMenuItem kOtherPlaceItems[] = {
        { "カメラポイント", "camera_point" },
        { "巡回ポイント", "patrol_point" },
        { "イベント条件", "event_condition" },
    };
    // 表の順にメニューへ並べ、選ばれた種類をその場所に置く
    auto placeMenu = [&](const auto& items) {
        for (const PlaceMenuItem& item : items) {
            if (ImGui::MenuItem(item.label)) {
                AddObjectAt(item.kind, at);
            }
        }
    };
    placeMenu(kPlaceItems);
    if (ImGui::MenuItem("トリガー")) {
        AddTriggerAt(at);
    }
    if (ImGui::MenuItem("文章UI（画面に固定）")) {
        AddUITextAt(contextScreenPos_);
    }
    if (ImGui::BeginMenu("その他")) {
        placeMenu(kOtherPlaceItems);
        if (ImGui::MenuItem("ワールドテキスト")) {
            AddUITextAt(at, false);
        }
        ImGui::EndMenu();
    }
}

/** @brief 右クリックのメニューにひな形を並べ、選ばれた配置物の組をatに作る */
void StageEditor::RenderTemplateMenu(const Vector3& at) {
    // まとめて生成するテンプレート（元に戻せるよう先に履歴を取る）
    if (ImGui::BeginMenu("テンプレート")) {
        if (ImGui::MenuItem("スライド扉")) {
            RecordUndoSnapshotNow();
            AppendGeneratedContent(StageEditorContentFactory::CreateSlidingDoor(at, templateDoorCondition_, nextSerial_));
        }
        if (ImGui::MenuItem("壊せる壁")) {
            RecordUndoSnapshotNow();
            AppendGeneratedContent(StageEditorContentFactory::CreateBreakableWall(at, nextSerial_));
        }
        if (ImGui::MenuItem("区画トリガー＋案内文")) {
            RecordUndoSnapshotNow();
            AppendGeneratedContent(StageEditorContentFactory::CreateZoneGuide(at, templateGuideText_, nextSerial_));
        }
        if (ImGui::MenuItem("戦闘部屋")) {
            RecordUndoSnapshotNow();
            AppendGeneratedContent(StageEditorContentFactory::CreateBattleRoom(at, nextSerial_));
        }
        ImGui::EndMenu();
    }
}

/** @brief 右クリックメニューを描く（RenderEditorPanelsから毎フレーム呼ぶ） */
void StageEditor::RenderViewportContextMenu() {
    // ビューで右クリックされたフレームだけメニューを開く
    if (contextMenuRequested_) {
        ImGui::OpenPopup("SceneContextMenu");
        contextMenuRequested_ = false;
    }
    if (!ImGui::BeginPopup("SceneContextMenu")) {
        return;
    }

    // 配置物やトリガーの上なら、その種類のメニュー（複製・削除など）を出して終わる
    if (SelectionKindOf(contextKind_).DrawContextMenu(*this, contextIndex_)) {
        ImGui::EndPopup();
        return;
    }

    // 何も無い場所: ここに置く
    const Vector3 at = contextWorldPos_;
    ImGui::TextDisabled("ここに置く (%.1f, %.1f)", at.x, at.y);
    ImGui::Separator();
    RenderPlacementMenu(at);
    RenderTemplateMenu(at);
    ImGui::Separator();
    // その場所からのテスト開始とカメラ移動
    if (ImGui::MenuItem("ここからテスト")) {
        StartPlayTestOrWarn(at);
    }
    if (ImGui::MenuItem("ここへカメラ")) {
        FocusCameraOn(at);
    }
    ImGui::EndPopup();
}

/** @brief 敵グループと全滅条件の食い違いと、重なった配置物を調べてfindingsの後ろへ足す */
void StageEditorWorkflowPanel::CollectLayoutFindings(const StageEditor& editor, std::vector<std::string>& findings) {
    // 敵グループごとに、敵の数と、そのグループの全滅を待つ条件の数を数える
    std::map<std::string, int> groupEnemyCounts;
    std::map<std::string, int> groupConditionCounts;
    for (const auto& entry : editor.objects_) {
        if (!entry.desc.enemyGroup.empty()
            && ObjectKind::Of(entry.desc.kind).PlacesEnemy()) {
            ++groupEnemyCounts[entry.desc.enemyGroup];
        }
        if (ObjectKind::Of(entry.desc.kind).WatchesEnemyGroup(entry.desc)) {
            ++groupConditionCounts[entry.desc.enemyGroup];
        }
    }
    // 敵のいない全滅条件と、全滅しても何も起きない敵グループを知らせる
    for (const auto& [group, count] : groupConditionCounts) {
        if (group.empty() || !groupEnemyCounts.contains(group)) {
            findings.push_back("敵が存在しない全滅条件です: " + group);
        }
    }
    for (const auto& [group, count] : groupEnemyCounts) {
        if (!groupConditionCounts.contains(group)) {
            findings.push_back("全滅後の処理がない敵グループです: " + group);
        }
    }
    // ほぼ同じ位置に重なって置かれた配置物の組を知らせる
    for (size_t i = 0; i < editor.objects_.size(); ++i) {
        for (size_t j = i + 1; j < editor.objects_.size(); ++j) {
            const Vector3 a = editor.WorldPositionOf(editor.objects_[i].desc);
            const Vector3 b = editor.WorldPositionOf(editor.objects_[j].desc);
            if (std::abs(a.x - b.x) < editorUi::kOverlapEpsilon && std::abs(a.y - b.y) < editorUi::kOverlapEpsilon
                && std::abs(a.z - b.z) < editorUi::kOverlapEpsilon) {
                findings.push_back("同じ位置に配置されています: " + editor.objects_[i].desc.name + " / " + editor.objects_[j].desc.name);
            }
        }
    }
}

/** @brief 出現位置の埋まりと合図のつながりとクリアの条件を点検して問題があれば対象へ移動するボタンと並べる */
void StageEditorWorkflowPanel::RenderLocationCheck(StageEditor& editor) {
    // 遊ぶ場所とイベントを点検して名前を検索せず対象の位置へ直接移動する
    ImGui::SeparatorText("遊ぶ場所の点検");
    const auto floors = editor.CollectSolidColliders(false, true, nullptr, false);
    /** @brief 点検結果に対象を選んでカメラを寄せるボタンを付ける */
    const auto showWarning = [&](const std::string& message, StageEditor::SelKind kind, int index, const Vector3& target) {
        ImGui::PushID(static_cast<int>(kind));
        ImGui::PushID(index);
        if (ImGui::SmallButton("移動")) {
            editor.selKind_ = kind;
            editor.selIndex_ = index;
            editor.selectedObjectIndices_.clear();
            if (kind == StageEditor::SelKind::kObject) {
                editor.selectedObjectIndices_.push_back(index);
            }
            editor.FocusCameraOn(target);
        }
        ImGui::SameLine();
        ImGui::TextWrapped("%s", message.c_str());
        ImGui::PopID();
        ImGui::PopID();
    };
    bool locationWarning = false;
    if (IsInsideAny(floors, editor.playerSpawn_)) {
        locationWarning = true;
        showWarning("プレイヤーの出現位置が壁や床の中にあります", StageEditor::SelKind::kNone, -1, editor.playerSpawn_);
    }
    const auto& rules = GameRules::GetInstance()->Get();
    bool clearFound = false;
    std::set<std::string> watchedFlags;
    for (int index = 0; index < static_cast<int>(editor.objects_.size()); ++index) {
        const auto& desc = editor.objects_[index].desc;
        if (!desc.enabled) {
            continue;
        }
        const auto& kind = ObjectKind::Of(desc.kind);
        watchedFlags.insert(desc.activationFlag);
        const Vector3 world = editor.WorldPositionOf(desc);
        if (kind.PlacesEnemy() && IsInsideAny(floors, world)) {
            locationWarning = true;
            showWarning("敵の出現位置が壁や床の中にあります: " + desc.name, StageEditor::SelKind::kObject, index, world);
        }
        const char* prefix = kind.RuntimeFlagPrefix();
        clearFound |= (rules.requireBossWeaponSteal && kind.SpawnsCombatEnemy() && desc.isStageBoss)
            || (prefix && std::string(prefix) + desc.name == rules.clearFlag);
    }
    // グラフから任意のフラグを読んだりクリアしたりできる場合は断定しない
    const bool hasGraph = !editor.graphPath_.empty() || !editor.flagGraphs_.empty();
    for (int index = 0; index < static_cast<int>(editor.triggers_.size()); ++index) {
        const auto& trigger = editor.triggers_[index].GetDesc();
        const bool clearFlag = !trigger.flag.empty() && trigger.flag == rules.clearFlag;
        clearFound |= clearFlag && trigger.value;
        if (!hasGraph && !trigger.spawnsWaterSplash && !trigger.flag.empty() && !clearFlag && !watchedFlags.contains(trigger.flag)) {
            locationWarning = true;
            showWarning("この合図で動く配置物が見つかりません（ほかの条件で使っているなら問題ありません）: " + trigger.name, StageEditor::SelKind::kTrigger, index, trigger.position);
        }
    }
    if (!clearFound && !hasGraph) {
        locationWarning = true;
        ImGui::TextWrapped("クリアにつながるボスや合図が見つかりません、ゴールやクリアの条件を置いたか確かめてください");
    }
    if (!locationWarning) {
        ImGui::TextDisabled("遊ぶ場所の点検で警告はありません");
    }
}

/** @brief 配置・接続・到達性の問題を解析して一覧表示する */
void StageEditorWorkflowPanel::RenderStageAnalysisPanel(StageEditor& editor) {
    if (!editor.showStageAnalysis_) {
        return;
    }
    if (!ImGui::BeginTabItem("ステージ解析", &editor.showStageAnalysis_)) {
        return;
    }
    std::vector<std::string> findings = editor.ValidateLevel();

    CollectLayoutFindings(editor, findings);

    // 見つかった項目を一覧で出す
    if (findings.empty()) {
        ImGui::TextColored(editorUi::kOkColor, "配置と接続の問題は見つかりませんでした");
    } else {
        ImGui::Text("%d件の確認項目", static_cast<int>(findings.size()));
        for (const std::string& finding : findings) {
            ImGui::BulletText("%s", finding.c_str());
        }
    }
    RenderLocationCheck(editor);
    ImGui::Separator();
    // 選択中の配置物の位置からテストを始める
    ImGui::BeginDisabled(editor.selKind_ != StageEditor::SelKind::kObject || editor.selIndex_ < 0);
    if (ImGui::Button("選択位置からテスト開始", ImVec2(-1.0f, 0.0f))) {
        editor.StartPlayTestOrWarn(editor.WorldPositionOf(editor.objects_[editor.selIndex_].desc));
    }
    ImGui::EndDisabled();
    ImGui::EndTabItem();
}

/** @brief 最後に保存した状態との差分を一覧表示する */
void StageEditorWorkflowPanel::RenderDiffPanel(StageEditor& editor) {
    // 閉じている時は比べない
    if (!editor.showSavedDiff_) {
        return;
    }
    if (!ImGui::BeginTabItem("保存内容との差分", &editor.showSavedDiff_)) {
        return;
    }
    // 最後に保存した時の配置物を名前で引けるようにする
    std::map<std::string, const ObjectDesc*> saved;
    for (const auto& desc : editor.lastSavedSnapshot_.objects) {
        saved[desc.name] = &desc;
    }
    // 今の配置物を1つずつ保存時と比べ、無ければ追加、位置・回転・拡縮・有効・種類・フラグが違えば変更として出す
    int differenceCount = 0;
    for (const auto& entry : editor.objects_) {
        auto found = saved.find(entry.desc.name);
        if (found == saved.end()) {
            ImGui::TextColored(editorUi::kOkColor, "+ 追加  %s", entry.desc.name.c_str());
            ++differenceCount;
            continue;
        }
        const ObjectDesc& old = *found->second;
        const ObjectDesc& now = entry.desc;
        if (old.position.x != now.position.x || old.position.y != now.position.y || old.position.z != now.position.z
            || old.rotation.x != now.rotation.x || old.rotation.y != now.rotation.y || old.rotation.z != now.rotation.z
            || old.scale.x != now.scale.x || old.scale.y != now.scale.y || old.scale.z != now.scale.z
            || old.enabled != now.enabled || old.kind != now.kind || old.activationFlag != now.activationFlag) {
            ImGui::TextColored(editorUi::kChangedColor, "~ 変更  %s", now.name.c_str());
            ++differenceCount;
        }
        saved.erase(found);
    }
    // 比べ終えて保存時の側にだけ残った物は削除された物
    for (const auto& [name, desc] : saved) {
        ImGui::TextColored(editorUi::kErrorColor, "- 削除  %s", name.c_str());
        ++differenceCount;
    }
    if (differenceCount == 0) {
        ImGui::TextDisabled("最後の保存から変更はありません");
    }
    ImGui::EndTabItem();
}

/** @brief 制作手順と確認項目をエディタ内に表示する */
void StageEditorWorkflowPanel::RenderEditorHelpPanel(StageEditor& editor) {
    // 閉じている時は何も出さない、開いた時はタブで操作一覧と制作手順を切り替える
    if (!editor.showEditorHelp_) {
        return;
    }
    // 補助パネル領域のタブとして出してその中にさらにタブを並べる
    if (!ImGui::BeginTabItem("ステージ制作ヘルプ", &editor.showEditorHelp_)) {
        return;
    }
    // 中のタブが出せない時は外側のタブを閉じて終わる
    if (!ImGui::BeginTabBar("##helpTabs")) {
        ImGui::EndTabItem();
        return;
    }
    // 1つ目のタブ: キーとマウスの操作一覧
    if (ImGui::BeginTabItem("操作一覧")) {
        DrawControlsReference();
        ImGui::EndTabItem();
    }
    // 2つ目のタブ: 制作の手順・用語・困った時の確認・チェックリスト（タブが閉じていれば終わる）
    if (!ImGui::BeginTabItem("制作手順")) {
        ImGui::EndTabBar();
        ImGui::EndTabItem();
        return;
    }
    DrawStageMakingGuide();
    ImGui::SeparatorText("制作チェックリスト");
    // 保存前に目で確かめる項目（チェック状態はエディタを開いている間だけ覚える）
    static constexpr const char* kChecklistLabels[] = {
        "開始地点から出口まで移動できる",
        "すべての敵グループに全滅後の処理がある",
        "カメラ演出後に操作画面へ戻る",
        "ギミックでプレイヤーを閉じ込めない",
        "保存前検証に問題がない",
    };
    // 項目数とチェック状態の配列の大きさがずれたらコンパイル時に気付けるようにする
    static_assert(std::size(kChecklistLabels) == StageEditor::kHelpChecklistCount);
    for (int i = 0; i < StageEditor::kHelpChecklistCount; ++i) {
        ImGui::Checkbox(kChecklistLabels[i], &editor.helpChecklist_[i]);
    }
    // 中のタブ・中のタブ列・外側のタブを内側から順に閉じる
    ImGui::EndTabItem();
    ImGui::EndTabBar();
    ImGui::EndTabItem();
}

/** @brief 敵Wave用のSpawnPoint群を表形式の設定から生成する */
void StageEditorWorkflowPanel::RenderWavePanel(StageEditor& editor) {
    // 補助パネル領域のタブとして出し使い方の説明を先頭に出す
    if (!ImGui::BeginTabItem("Wave作成", &editor.showWavePanel_)) {
        return;
    }
    ImGui::TextWrapped("同じグループの敵をまとめて生成します、生成後は各出現地点を個別に移動できます");
    ImGui::TextDisabled("例  room_1、敵数 3、開始条件 room_entry");
    // グループ名・敵の種類・数・間隔を入力する（敵数は上限で丸める）
    ImGui::InputText("グループ名", editor.waveGroupName_, sizeof(editor.waveGroupName_));
    editorUI::HelpMarker("全滅判定でまとめて扱うための名前です、同じ戦闘に出す敵は同じ名前にします");
    // 出現できる敵の表から選択肢に出す表示名だけを取り出す
    const char* enemyTypes[std::size(kSpawnTypes)] = {};
    for (size_t i = 0; i < std::size(kSpawnTypes); ++i) {
        enemyTypes[i] = kSpawnTypes[i].label;
    }
    ImGui::Combo("敵種類", &editor.waveEnemyType_, enemyTypes, static_cast<int>(std::size(enemyTypes)));
    // 敵数は1体以上、上限以下に収める
    ImGui::InputInt("敵数", &editor.waveEnemyCount_);
    editor.waveEnemyCount_ = std::clamp(editor.waveEnemyCount_, 1, kMaxWaveEnemyCount);
    ImGui::DragFloat("配置間隔", &editor.waveSpacing_, editorUi::kDragStepPosition, kMinWaveSpacing, kMaxWaveSpacing);
    editorUI::HelpMarker("生成する敵同士の横方向の間隔です、単位はワールド座標です");

    // 開始条件は 開始直後 か、トリガーの中から1つを選ぶ
    // 閉じている時の表示は選んだトリガーの名前（番号が範囲外なら開始直後）
    const char* triggerPreview = "開始直後";
    if (editor.waveStartTrigger_ >= 0 && editor.waveStartTrigger_ < static_cast<int>(editor.triggers_.size())) {
        triggerPreview = editor.triggers_[editor.waveStartTrigger_].GetDesc().name.c_str();
    }
    if (ImGui::BeginCombo("開始条件", triggerPreview)) {
        // 開始直後は番号-1で表す
        if (ImGui::Selectable("開始直後", editor.waveStartTrigger_ < 0)) {
            editor.waveStartTrigger_ = -1;
        }
        // 配置済みのトリガーを順に選択肢へ並べる
        for (int i = 0; i < static_cast<int>(editor.triggers_.size()); ++i) {
            if (ImGui::Selectable(editor.triggers_[i].GetDesc().name.c_str(), editor.waveStartTrigger_ == i)) {
                editor.waveStartTrigger_ = i;
            }
        }
        ImGui::EndCombo();
    }
    editorUI::HelpMarker("開始直後ならステージ開始時に出現します、トリガーを選ぶとプレイヤーが範囲へ入った時に出現します");

    // 画面中央を基準に選んだ設定で出現地点をまとめて生成する
    if (ImGui::Button("Waveを生成", ImVec2(-1.0f, 0.0f))) {
        editor.RecordUndoSnapshotNow();
        const Vector3 center = editor.ViewCenterOnGround();
        std::string startFlag;
        if (editor.waveStartTrigger_ >= 0 && editor.waveStartTrigger_ < static_cast<int>(editor.triggers_.size())) {
            startFlag = editor.triggers_[editor.waveStartTrigger_].GetDesc().flag;
        }
        StageEditorWaveConfig config;
        config.groupName = editor.waveGroupName_;
        config.spawnType = kSpawnTypes[std::clamp(editor.waveEnemyType_, 0, static_cast<int>(std::size(kSpawnTypes)) - 1)].name;
        config.activationFlag = startFlag;
        config.enemyCount = editor.waveEnemyCount_;
        config.spacing = editor.waveSpacing_;
        config.center = center;
        editor.AppendGeneratedContent(StageEditorContentFactory::CreateWave(config, editor.nextSerial_));
        editor.statusMessage_ = std::string(editor.waveGroupName_) + "を生成しました";
        editor.statusTimer_ = StageEditor::kStatusShortSeconds;
    }
    ImGui::TextDisabled("生成後も各SpawnPointを個別に移動できます");
    ImGui::EndTabItem();
}

} // namespace engine::game
#endif
