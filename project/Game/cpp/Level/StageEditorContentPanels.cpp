/**
 * @file StageEditorContentPanels.cpp
 * @brief 階層と詳細パネルの入口、ゲームビュー、ツールバー、部品の棚を描画する
 */
#include "StageEditor.h"
#include "StageEditorGameModePanel.h"
#include "ObjectKind.h"
#include "TextBufferCapacity.h"
#ifdef USE_IMGUI
#include "Camera.h"
#include "DiagnosticsDraw.h"
#include "EditorUI.h"
#include "EnemyEntity.h"
#include "GameFlags.h"
#include "GraphEditor.h"
#include "JsonConfigEditor.h"
#include "KnightEnemy.h"
#include "StageEditorPanels.h"
#include "SceneManager.h"
#include "StringUtility.h"
#include "StageEditorPrefabService.h"
#include "StageEditorUiStyle.h"
#include "ModelThumbnailBaker.h"
#include "UILayout.h"
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include "json.hpp"
#include "WinApp.h"
#include <algorithm>
#include <iterator>
#include <imgui.h>
#endif
using namespace engine::graphics;

namespace engine::game {
#ifdef USE_IMGUI
namespace {
namespace editorUi = engine::game::stageEditorUiStyle;

constexpr ImVec2 kContentWindowMinSize = { 320.0f, 240.0f };
constexpr ImVec4 kModeLabelColor = { 0.55f, 0.78f, 1.0f, 1.0f };
constexpr ImVec4 kUnsavedColor = { 1.0f, 0.8f, 0.35f, 1.0f };
constexpr ImVec4 kSavedColor = { 0.5f, 0.8f, 0.65f, 1.0f };
constexpr ImVec4 kActiveToolColor = { 0.2f, 0.46f, 0.75f, 1.0f };
constexpr ImVec4 kStopPlayTestColor = { 0.65f, 0.32f, 0.15f, 1.0f };
constexpr ImVec4 kStartPlayTestColor = { 0.16f, 0.48f, 0.34f, 1.0f };
constexpr float kToolbarSnapStepWidth = 55.0f;
constexpr ImU32 kPanelSplitterHoverColor = IM_COL32(90, 150, 255, 160);
constexpr float kDebugStartSceneComboWidth = 240.0f;
constexpr ImVec2 kPlayTestOverlayPos = { 10.0f, 10.0f };
constexpr float kPlayTestOverlayAlpha = 0.85f;
constexpr float kAssetTileSize = 96.0f;

/** @brief ファイルパスをUTF-8文字列へ揃える */
std::string AssetPathUtf8(const std::filesystem::path& path) {
    const auto value = path.generic_u8string();
    return std::string(value.begin(), value.end());
}

/** @brief 比較用パスの区切りと英字の大小を揃える */
std::string AssetPathKey(const std::filesystem::path& path) {
    return StringUtility::ToLower(AssetPathUtf8(path.lexically_normal()));
}
/** @brief 見つけたモデルに合うテクスチャを探す（同名.png → 同名Palette.png → .mtlのmap_Kd → glTFの最初の画像 → 白） */
std::string GuessAssetTexture(const std::filesystem::path& model) {
    constexpr const char* kFallbackTexture = "Resources/white.png";
    std::error_code error;
    auto exists = [&](const std::filesystem::path& path) {
        return std::filesystem::is_regular_file(path, error);
    };
    std::filesystem::path candidate = model;
    candidate.replace_extension(".png");
    if (exists(candidate)) {
        return AssetPathUtf8(candidate);
    }
    candidate = model.parent_path() / (model.stem().native() + L"Palette.png");
    if (exists(candidate)) {
        return AssetPathUtf8(candidate);
    }
    // OBJは同名の .mtlに書かれた拡散テクスチャを使う
    candidate = model;
    candidate.replace_extension(".mtl");
    if (exists(candidate)) {
        std::ifstream mtl(candidate);
        std::string line;
        while (std::getline(mtl, line)) {
            constexpr const char* kDiffuseMap = "map_Kd ";
            if (line.rfind(kDiffuseMap, 0) == 0) {
                std::string name = line.substr(std::strlen(kDiffuseMap));
                name.erase(name.find_last_not_of(" \r\t") + 1);
                const std::filesystem::path texture = model.parent_path() / std::filesystem::path(std::u8string(name.begin(), name.end()));
                if (exists(texture)) {
                    return AssetPathUtf8(texture);
                }
            }
        }
    }
    // glTFはimagesの最初の画像を使う（埋め込みのデータURIは使えないので飛ばす）
    if (AssetPathKey(model.extension()) == ".gltf") {
        std::ifstream file(model);
        const nlohmann::json gltf = nlohmann::json::parse(file, nullptr, false);
        if (gltf.is_object() && gltf.contains("images") && gltf["images"].is_array()) {
            for (const nlohmann::json& image : gltf["images"]) {
                const std::string uri = image.value("uri", std::string());
                if (uri.empty() || uri.rfind("data:", 0) == 0) {
                    continue;
                }
                const std::filesystem::path texture = model.parent_path() / std::filesystem::path(std::u8string(uri.begin(), uri.end()));
                if (exists(texture)) {
                    return AssetPathUtf8(texture);
                }
            }
        }
    }
    return kFallbackTexture;
}
using stageEditorUiStyle::kAssetPresets;
} // namespace

/** @brief Hierarchyツリーに1エントリ＋その子を再帰的に描く */
void StageEditor::DrawHierarchyEntry(int index, int depthLevel) {
    if (depthLevel > editorUi::kMaxHierarchyDepth) {
        return;
    } // 循環参照の安全弁

    const ObjectDesc& desc = objects_[index].desc;
    bool sel = std::find(selectedObjectIndices_.begin(), selectedObjectIndices_.end(), index)
        != selectedObjectIndices_.end();

    // 種類が一目で分かるようタグを付ける（配置物はタグ無し）
    const char* kindTag = ObjectKind::Of(desc.kind).ListTag();

    // 深さぶんインデントして親子関係を視覚化する
    char label[textBufferCapacity::kLabel];
    std::string indent(static_cast<size_t>(depthLevel) * 2, ' ');
    snprintf(label, sizeof(label), "%s%s%s%s##obj%d",
        indent.c_str(), (depthLevel > 0) ? "└ " : "", kindTag, desc.name.c_str(), index);
    if (editorUi::SelectionRow(label, sel)) {
        SelectClickedObject(index, ImGui::GetIO().KeyCtrl);
    }
    // ダブルクリックでその配置物へカメラを寄せる（画面外の物を探しに行く手間を省く）
    const bool screenSpaceObject = ObjectKind::Of(desc.kind).IsScreenSpace(desc);
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !screenSpaceObject) {
        FocusCameraOn(WorldPositionOf(desc));
    }

    // 階層内のドラッグ＆ドロップで親子付け（他の項目へ落とすとその子になる、見た目の位置は変わらない）
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
        ImGui::SetDragDropPayload("STAGE_OBJECT", &index, sizeof(int));
        ImGui::Text("%s を親にする物の上へ", desc.name.c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("STAGE_OBJECT")) {
            const int childIndex = *static_cast<const int*>(payload->Data);
            SetParentPreservingWorld(childIndex, index);
        }
        ImGui::EndDragDropTarget();
    }

    // このエントリを親にしている子を直下に描く
    for (int i = 0; i < static_cast<int>(objects_.size()); ++i) {
        if (i != index && objects_[i].desc.parent == desc.name) {
            DrawHierarchyEntry(i, depthLevel + 1);
        }
    }
}

/** @brief 階層パネルの実際の編集内容を描画する（StageEditorHierarchyPanel::Renderへ委譲） */
void StageEditor::RenderHierarchy() {
    StageEditorHierarchyPanel::Render(*this);
}

/** @brief ゲーム画面のプレビューを描き、ビューポートでの入力をエディタへ渡す */
void StageEditor::RenderGameViewport() {
    // 前のフレームの表示位置を消してから、今回のゲームビューの位置と大きさを決め直す
    viewport_.ClearImageRect();
    diagnosticsDraw::SetImageViewport();
    const auto* display = ImGui::GetMainViewport();
    // 大きく表示: 画面全体に縦横比を保って中央へ収め、パネルを出さない
    if (viewportFocusMode_) {
        const float scale = (std::min)(display->Size.x / WinApp::kClientWidth,
            display->Size.y / WinApp::kClientHeight);
        const ImVec2 size(WinApp::kClientWidth * scale, WinApp::kClientHeight * scale);
        const ImVec2 origin(display->Pos.x + (display->Size.x - size.x) * 0.5f,
            display->Pos.y + (display->Size.y - size.y) * 0.5f);
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        // 画面の上に浮いているウィンドウの操作を、ビューの操作として扱わない
        const bool hovered = !ImGui::GetIO().WantCaptureMouse
            && mouse.x >= origin.x && mouse.x < origin.x + size.x
            && mouse.y >= origin.y && mouse.y < origin.y + size.y;
        viewport_.SetImageRect(origin.x, origin.y, size.x, size.y, hovered);
        diagnosticsDraw::SetImageViewport(origin, size, ImGui::GetForegroundDrawList());
        return;
    }
    // ゲーム画面の取り込みがまだ無ければ何も出さない
    if (previewTextureId_ == 0) {
        return;
    }

    // 左右のパネルとツールバーに挟まれた中央の領域に毎フレーム固定する（補助パネルを開いている間は、下をその領域に譲る）
    const float columnHeight = display->Size.y - kToolbarHeight;
    const float viewHeight = HasOpenAuxPanel() ? columnHeight * (1.0f - editorUi::kAuxPanelHeightRatio) : columnHeight;
    ImGui::SetNextWindowPos(ImVec2(display->Pos.x + sLeftPanelWidth,
        display->Pos.y + kToolbarHeight), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(
        (std::max)(kContentWindowMinSize.x, display->Size.x - sLeftPanelWidth - sRightPanelWidth),
        (std::max)(kContentWindowMinSize.y, viewHeight)), ImGuiCond_Always);
    // ウィンドウの中に、縦横比を保ったまま入る最大の大きさでゲーム画面を中央に置く
    ImGui::Begin("ゲームビュー", nullptr,
        editorUi::kFixedPanelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::TextDisabled("F4で大きく表示");
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float ratio = static_cast<float>(WinApp::kClientWidth) / WinApp::kClientHeight;
    const float width = (std::max)(1.0f, (std::min)(available.x, available.y * ratio));
    const ImVec2 size(width, width / ratio);
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const ImVec2 origin(cursor.x + (std::max)(0.0f, (available.x - size.x) * 0.5f),
        cursor.y + (std::max)(0.0f, (available.y - size.y) * 0.5f));
    ImGui::SetCursorScreenPos(origin);
    ImGui::Image((ImTextureID)previewTextureId_, size, { previewU0_, previewV0_ }, { previewU1_, previewV1_ });
    // マウス判定とデバッグ描画が、表示した画像の位置に合うよう伝える
    viewport_.SetImageRect(origin.x, origin.y, size.x, size.y, ImGui::IsItemHovered());
    AcceptPlacementDrop();
    diagnosticsDraw::SetImageViewport(origin, size, ImGui::GetWindowDrawList());
    ImGui::End();
}
/** @brief 左右のパネルとゲームビューの境目に、幅を変えるつまみを出す */
void StageEditor::RenderPanelSplitters() {
    const auto* display = ImGui::GetMainViewport();
    const float maxWidth = (std::max)(editorUi::kPanelMinWidth, display->Size.x * editorUi::kPanelMaxWidthRatio);
    const float height = (std::max)(1.0f, display->Size.y - kToolbarHeight);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    // つまみ1本を描く（directionは右へ動かした時に幅が増えるなら1、減るなら-1）
    const auto splitter = [&](const char* name, float seamX, float& width, float direction) {
        ImGui::SetNextWindowPos(ImVec2(seamX - editorUi::kPanelSplitterWidth * 0.5f, display->Pos.y + kToolbarHeight), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(editorUi::kPanelSplitterWidth, height), ImGuiCond_Always);
        // ウィンドウの最小サイズに広げられないよう、つまみの間だけ最小サイズと余白を小さくする
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::Begin(name, nullptr, flags);
        ImGui::InvisibleButton("##grip", ImVec2(editorUi::kPanelSplitterWidth, height));
        if (ImGui::IsItemActive()) {
            width = std::clamp(width + ImGui::GetIO().MouseDelta.x * direction, editorUi::kPanelMinWidth, maxWidth);
        }
        // 掴めることが分かるよう、乗っている間はカーソルと色を変える
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kPanelSplitterHoverColor);
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
    };
    splitter("##leftPanelSplitter", display->Pos.x + sLeftPanelWidth, sLeftPanelWidth, 1.0f);
    splitter("##rightPanelSplitter", display->Pos.x + display->Size.x - sRightPanelWidth, sRightPanelWidth, -1.0f);
}

/** @brief 中央シーンビューの上部に編集モードと補助パネルの操作を表示する */
void StageEditor::RenderEditorToolbar() {
    // 画面上端に固定した、タイトルバー無しの細長いウィンドウにする
    const auto* display = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(display->Pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(display->Size.x, kToolbarHeight), ImGuiCond_Always);
    const ImGuiWindowFlags flags = editorUi::kFixedPanelFlags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar;
    ImGui::Begin("シーンビューツールバー", nullptr, flags);

    RenderToolbarSaveAndHistoryControls();
    RenderToolbarTransformAndPlayTestControls();
    RenderToolbarPanelToggles();
    RenderToolbarToolRow();

    ImGui::SameLine();
    RenderToolbarStatusText();
    ImGui::End();
}

/** @brief ツールバーの1段目の前半に今のモードとここから遊ぶと保存と未保存の印と戻すとやり直すを並べる */
void StageEditor::RenderToolbarSaveAndHistoryControls() {
    // 今のモード・保存・未保存の表示・元に戻す/やり直す
    ImGui::TextColored(kModeLabelColor, playTestMode_ ? "テスト中" : "ステージ編集");
    ImGui::SameLine();
    ImGui::BeginDisabled(playTestMode_);
    ImGui::PushStyleColor(ImGuiCol_Button, kStartPlayTestColor);
    if (ImGui::Button("ここから遊ぶ")) {
        PlayFromHere();
    }
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
        editorUI::TooltipWrapped("Ctrl+Enter で選んだ物の位置から遊びます、何も選んでいない時は画面の中央から始めます");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("保存 (Ctrl+S)")) {
        Save();
    }
    ImGui::SameLine();
    // 保存し忘れに気付けるよう、未保存の変更があれば色を変えて出す（Ctrl+Sで一緒に保存する画面UIの位置も含める）
    const bool hasUnsaved = dirty_ || UILayout::HasUnsavedLayouts();
    ImGui::TextColored(hasUnsaved ? kUnsavedColor : kSavedColor,
        hasUnsaved ? "未保存" : "保存済み");
    ImGui::SameLine();
    // 戻せる履歴・やり直せる履歴が無い間はボタンを押せなくする
    ImGui::BeginDisabled(!history_.CanUndo());
    if (ImGui::Button("戻す")) {
        Undo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!history_.CanRedo());
    if (ImGui::Button("やり直す")) {
        Redo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
}

/** @brief ツールバーの1段目の後半に変形ツールとスナップと編集とテストの切り替えを並べ、区切り線で段を閉じる */
void StageEditor::RenderToolbarTransformAndPlayTestControls() {
    // 選択中の変形ツールのボタンだけ色を変えて並べる
    auto toolButton = [&](const char* label, TransformTool tool) {
        const bool active = transformTool_ == tool;
        if (active) {
            ImGui::PushStyleColor(ImGuiCol_Button, kActiveToolColor);
        }
        if (ImGui::Button(label)) {
            transformTool_ = tool;
        }
        if (active) {
            ImGui::PopStyleColor();
        }
        ImGui::SameLine();
    };
    // 変形ツールとスナップはテストプレイ中は触らせない
    ImGui::BeginDisabled(playTestMode_);
    toolButton("移動 W", TransformTool::kMove);
    toolButton("回転 E", TransformTool::kRotate);
    toolButton("拡縮 R", TransformTool::kScale);
    // スナップのオンオフと揃える間隔
    ImGui::Checkbox("座標を揃える", &snap_.Enabled());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(kToolbarSnapStepWidth);
    ImGui::DragFloat("##toolbarSnapStep", &snap_.Step(), editorUi::kDragStepPosition, editorUi::kMinSnapStep, editorUi::kMaxSnapStep, "%.1f");
    ImGui::EndDisabled();
    ImGui::SameLine();
    // 編集とテストプレイの切り替えボタン
    ImGui::PushStyleColor(ImGuiCol_Button, playTestMode_ ? kStopPlayTestColor : kStartPlayTestColor);
    if (ImGui::Button(playTestMode_ ? "編集へ戻る" : "遊んで確認")) {
        SetPlayTestMode(!playTestMode_);
    }
    ImGui::PopStyleColor();
    ImGui::Separator();
}

/** @brief ツールバーの2段目に補助パネルの開け閉めのボタンを並べる、押すと対応する表示の印が反転する */
void StageEditor::RenderToolbarPanelToggles() {
    // 2段目: よく使う補助パネルの開け閉め（開いているパネルのボタンは色を変える）
    auto panelToggle = [](const char* label, bool& open) {
        const bool wasOpen = open;
        if (wasOpen) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        if (ImGui::Button(label)) {
            open = !open;
        }
        if (wasOpen) {
            ImGui::PopStyleColor();
        }
        ImGui::SameLine();
    };
    ImGui::TextUnformatted("パネル");
    ImGui::SameLine();
    panelToggle("このレベル", showLevelPanel_);
    panelToggle("グラフ", showGraphPanel_);
    panelToggle("イベントをつなぐ", showNoCodeEventPanel_);
    panelToggle("敵の出現", showWavePanel_);
    panelToggle("フラグ", showFlagsPanel_);
    panelToggle("保存前チェック", showWorkflowPanel_);
    ImGui::NewLine();
    ImGui::Separator();
}

/** @brief ツールバーの3段目に置き方と追加と調整値と敵を作る画面と表示のメニューと使い方の操作を並べる */
void StageEditor::RenderToolbarToolRow() {
    // 3段目: 追加ボタンと表示の切り替えのメニュー
    RenderToolbarPlacementControls();
    ImGui::SameLine();
    // プレイヤー・敵・演出などの数値を、JSONを手で書かずに直す画面を開く
    if (ImGui::Button("調整値")) {
        engine::graphics::JsonConfigEditor::GetInstance()->Toggle();
    }
    ImGui::SameLine();
    // 動き方・見た目・武器・強さを選んで新しい敵の種類を作る画面を開く
    if (ImGui::Button("敵を作る")) {
        showEnemyTypeEditor_ = !showEnemyTypeEditor_;
    }
    ImGui::SameLine();
    RenderToolbarDisplayMenu();
    ImGui::SameLine();
    // 使い方パネルとゲームビューを広く見る切り替え
    if (ImGui::Button("? 操作・使い方")) {
        showEditorHelp_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("広く見る F4")) {
        viewportFocusMode_ = true;
    }
}

/** @brief 置き方の設定のポップアップと文章UIの追加ボタンを出す、テストプレイ中は押せない */
void StageEditor::RenderToolbarPlacementControls() {
    ImGui::BeginDisabled(playTestMode_);
    if (ImGui::Button("置き方")) {
        ImGui::OpenPopup("置き方の設定");
    }
    if (ImGui::BeginPopup("置き方の設定")) {
        // 座標とは別に角度と接地を設定する
        ImGui::Checkbox("回転を揃える", &angleSnap_);
        constexpr float kMaxAngleDegrees = 180.0f;
        ImGui::SliderFloat("角度の刻み", &angleStepDegrees_, 1.0f, kMaxAngleDegrees, "%.1f 度", ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("新しく置く物を床に乗せる", &autoFloor_);
        ImGui::BeginDisabled(selKind_ != SelKind::kObject);
        if (ImGui::Button("選んだ物を床に下ろす (End)")) {
            DropSelectionToFloor();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("文章UIを追加")) {
        AddUITextAt(editorUi::kScreenCenterPosition);
    }
    ImGui::EndDisabled();
}

/** @brief 表示とその他のボタンとそのポップアップを出す、ポップアップでは表示の切り替えと画面UIの印の表示を変える */
void StageEditor::RenderToolbarDisplayMenu() {
    if (ImGui::Button("表示・その他")) {
        ImGui::OpenPopup("編集追加機能");
    }
    if (ImGui::BeginPopup("編集追加機能")) {
#ifdef _DEBUG
        RenderDebugStartSceneSelector();
#endif
        // 表示の切り替え（補助パネルはツールバーの2段目のボタンで開く）
        ImGui::MenuItem("配置したテキストを表示", nullptr, &showUIText_);
        ImGui::MenuItem("グリッド線を表示", nullptr, &showGrid_);
        // 画面UIの印が配置物のクリックの邪魔になる時に隠す
        if (ImGui::MenuItem("画面UIの印とパネルを表示", "U", UILayout::IsEditingEnabled())) {
            ToggleUILayoutEditing();
        }
        ImGui::EndPopup();
    }
}

#ifdef _DEBUG
/** @brief Debug起動の開始画面を選ぶ欄を出す、選んだら設定ファイルへ保存して結果を案内に出す */
void StageEditor::RenderDebugStartSceneSelector() {
    ImGui::SeparatorText("Debugの開始位置");
    // 開始シーンの一覧はSceneManagerの表から読む
    auto* manager = SceneManager::GetInstance();
    const int sceneCount = SceneManager::GetDebugStartSceneCount();
    // 今の開始シーンが一覧の何番目かを探して、初期の選択にする
    int selected = 0;
    for (int i = 0; i < sceneCount; ++i) {
        if (manager->GetDebugStartScene() == SceneManager::GetDebugStartSceneName(i)) {
            selected = i;
        }
    }
    ImGui::SetNextItemWidth(kDebugStartSceneComboWidth);
    const auto labelOf = [](void*, int index) {
        return SceneManager::GetDebugStartSceneLabel(index);
    };
    if (ImGui::Combo("開始画面", &selected, labelOf, nullptr, sceneCount)) {
        // 選んだ時点で設定ファイルへ保存して結果を右端の案内に出す
        const bool saved = manager->SetDebugStartScene(SceneManager::GetDebugStartSceneName(selected));
        statusMessage_ = saved ? std::string("次回のDebug起動は「") + SceneManager::GetDebugStartSceneLabel(selected) + "」から開始します"
                               : "Debugの開始位置を保存できませんでした";
        statusTimer_ = StageEditor::kStatusLongSeconds;
    }
    ImGui::TextDisabled("自動保存され次回のDebug起動に反映します");
    ImGui::Separator();
}
#endif

/** @brief ツールバーの右端に直前の操作の結果か今の状態に合った操作の案内を1行出す */
void StageEditor::RenderToolbarStatusText() {
    // 右端には直前の操作結果を出して無ければ今の状態に合った操作の案内を出す
    if (statusTimer_ > 0.0f) {
        ImGui::TextUnformatted(statusMessage_.c_str());
    } else if (playTestMode_) {
        ImGui::TextUnformatted("ゲーム操作で確認 / 「編集へ戻る」で調整を再開");
    } else if (selKind_ == SelKind::kNone) {
        ImGui::TextUnformatted("素材で配置 / クリックで選択 / 右ボタン+WASDでカメラ / ホイールでズーム / Uで画面UIの印を隠す");
    } else {
        // 今の変形ツールでできること（TransformToolの並び順）
        static constexpr const char* kToolHints[] = {
            "つかんで移動 (Shift:奥行き Ctrl:揃える) / Fでカメラ / Ctrl+Dで複製",
            "輪をつかんで回す (Ctrl:15度刻み) / Fでカメラ / Ctrl+Dで複製",
            "軸か中央をつかんで拡縮 (Ctrl:0.1刻み) / Fでカメラ / Ctrl+Dで複製",
        };
        ImGui::TextUnformatted(kToolHints[static_cast<size_t>(transformTool_)]);
    }
}
/** @brief ゲーム画面を広く確認するための最小操作バーを表示する */
void StageEditor::RenderViewportFocusBar() {
    // ゲーム画面を遮る範囲を抑えつつ、通常レイアウトへ戻る操作だけを残す
    ImGui::SetNextWindowPos(kPlayTestOverlayPos, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(kPlayTestOverlayAlpha);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize
        | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoSavedSettings;
    ImGui::Begin("画面優先モード", nullptr, flags);
    ImGui::TextDisabled("編集状態とギズモを維持してパネルを隠している");
    if (ImGui::Button("編集パネルを表示 (F4)")) {
        viewportFocusMode_ = false;
    }
    ImGui::End();
}

/** @brief 詳細パネルの実際の編集内容を描画する（StageEditorInspectorPanel::Renderへ委譲） */
void StageEditor::RenderInspector() {
    StageEditorInspectorPanel::Render(*this);
}

/** @brief モデル/テクスチャをプリセットから選んで置ける一覧パネル選択中の配置物があればそれに適用、無ければ新規追加する */
void StageEditor::RenderAssetPalette() {
    // 階層パネルの下、左端の残りの高さいっぱいに置く
    const auto* display = ImGui::GetMainViewport();
    const float availableHeight = (std::max)(1.0f, display->Size.y - kToolbarHeight);
    const float hierarchyHeight = availableHeight * editorUi::kHierarchyHeightRatio;
    ImGui::SetNextWindowPos(ImVec2(display->Pos.x, display->Pos.y + kToolbarHeight + hierarchyHeight), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(sLeftPanelWidth, availableHeight - hierarchyHeight), ImGuiCond_Always);
    ImGui::Begin("素材を配置", nullptr, editorUi::kFixedPanelFlags);

    const bool applyToSelection = RenderAssetPaletteModeControls();

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##素材検索", "素材名で検索", paletteSearch_, sizeof(paletteSearch_));
    const bool refresh = ImGui::Button("一覧を更新");
    // Resourcesを全部たどるのは重いので、最初の1回と更新ボタンを押した時だけにする
    if (refresh || !assetsScanned_) {
        ScanDiscoveredAssets();
    }

    RenderAssetPaletteGrid(applyToSelection);

    ImGui::End();
}

/** @brief 新規配置と見た目の変更を切り替える選択欄を描画する、選択中の配置物へ差し替える状態ならtrueを返す */
bool StageEditor::RenderAssetPaletteModeControls() {
    // どちらの動作になるかを隠れた自動判定にせず、ラジオボタンで明示的に選ばせる
    // 見た目を差し替えられるのは、装飾の配置物を1つ選んでいる時だけ
    bool hasPropSel = (selKind_ == SelKind::kObject && selIndex_ >= 0
        && selIndex_ < static_cast<int>(objects_.size())
        && ObjectKind::Of(objects_[selIndex_].desc.kind).IsDecoration());

    if (ImGui::RadioButton("新規配置", paletteMode_ == PaletteMode::kPlaceNew)) {
        paletteMode_ = PaletteMode::kPlaceNew;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!hasPropSel);
    if (ImGui::RadioButton("見た目を変更", paletteMode_ == PaletteMode::kReplaceSelection)) {
        paletteMode_ = PaletteMode::kReplaceSelection;
    }
    ImGui::EndDisabled();
    editorUI::HelpMarker("新規配置: クリックしたプリセットを画面中央に追加します\n選択へ差し替え: 選択中の配置物のモデルを置き換えます（配置物を選択中のみ有効）");

    // 差し替え対象がなくなった時に、意図せず新規配置しないようモードを戻す
    if (!hasPropSel) {
        paletteMode_ = PaletteMode::kPlaceNew;
    }
    bool applyToSelection = (paletteMode_ == PaletteMode::kReplaceSelection && hasPropSel);
    ImGui::TextDisabled(applyToSelection ? "クリックで選択中の配置物のモデルを差し替え" : "クリックで画面中央に配置、ドラッグで好きな場所に配置");
    return applyToSelection;
}

/** @brief Resources配下のモデルファイルを走査して既知のプリセット以外を一覧へ収集する */
void StageEditor::ScanDiscoveredAssets() {
    assetsScanned_ = true;
    discoveredAssets_.clear();
    std::unordered_set<std::string> known;
    for (const auto& preset : kAssetPresets) {
        const std::string model = preset.model;
        known.insert(AssetPathKey(std::filesystem::path(std::u8string(model.begin(), model.end()))));
    }
    std::error_code error;
    std::filesystem::recursive_directory_iterator it("Resources",
        std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    while (it != end) {
        const auto path = it->path();
        if (it->is_regular_file(error) && !error) {
            const std::string extension = AssetPathKey(path.extension());
            if ((extension == ".obj" || extension == ".gltf" || extension == ".glb")
                && known.insert(AssetPathKey(path)).second) {
                discoveredAssets_.push_back({ AssetPathUtf8(path.stem()), AssetPathUtf8(path), GuessAssetTexture(path) });
            }
        }
        error.clear();
        it.increment(error);
        if (error) {
            break;
        }
    }
    std::sort(discoveredAssets_.begin(), discoveredAssets_.end(), [](const auto& a, const auto& b) {
        return a.model < b.model;
    });
}

/** @brief 推奨部品とプリセットと検出済み素材をタイル状に並べて描画する */
void StageEditor::RenderAssetPaletteGrid(bool applyToSelection) {
    // 生成はパレット表示中に1フレーム1件だけ進める
    thumbnailBaker_.Update();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float frame = ImGui::GetStyle().FramePadding.x;
    const float tileWidth = kAssetTileSize + frame + frame;
    const int columns = (std::max)(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (tileWidth + spacing)));
    int visibleCount = 0;
    ImGui::BeginDisabled(playTestMode_);
    // 選んでいるゲームの型でよく使う部品を先に並べる
    StageEditorGameModePanel::RenderRecommendedParts(*this);
    // 保存してある部屋のひな形
    StageEditorGameModePanel::RenderRoomShelf(*this);
    if (ImGui::CollapsingHeader("配置プリセット")) {
        RenderPlacementPresets(false);
    }
    ImGui::SeparatorText("素材");
    int column = 0;
    for (const auto& preset : kAssetPresets) {
        if (RenderAssetPaletteTile(preset.label, preset.model, preset.texture, columns, applyToSelection, column)) {
            ++visibleCount;
        }
    }
    ImGui::SeparatorText("見つけた素材");
    column = 0;
    for (const auto& asset : discoveredAssets_) {
        if (RenderAssetPaletteTile(asset.label.c_str(), asset.model.c_str(), asset.texture.c_str(), columns, applyToSelection, column)) {
            ++visibleCount;
        }
    }
    ImGui::EndDisabled();
    if (visibleCount == 0) {
        ImGui::TextWrapped("一致する素材がありません、検索語を短くしてみてください");
    }
}

/** @brief 検索条件に一致した素材1件のタイルを描画してクリック時の配置か差し替えを行う、描画したらtrueを返す */
bool StageEditor::RenderAssetPaletteTile(const char* label, const char* model, const char* texture,
    int columns, bool applyToSelection, int& column) {
    if (paletteSearch_[0] != '\0' && std::string(label).find(paletteSearch_) == std::string::npos) {
        return false;
    }
    if (column++ % columns != 0) {
        ImGui::SameLine();
    }
    const float frame = ImGui::GetStyle().FramePadding.x;
    const float tileWidth = kAssetTileSize + frame + frame;
    ImGui::PushID(model);
    const uint64_t thumbnail = thumbnailBaker_.RequestThumbnail(model, texture);
    const bool clicked = thumbnail != 0
        ? ImGui::ImageButton("##thumbnail", (ImTextureID)thumbnail, ImVec2(kAssetTileSize, kAssetTileSize))
        : ImGui::Button(label, ImVec2(tileWidth, kAssetTileSize + ImGui::GetStyle().FramePadding.y * 2.0f));
    if (ImGui::IsItemActive()) {
        ObjectDesc part;
        part.name = "obj";
        part.model = model;
        part.texture = texture;
        PlacementSource(label, part);
    }
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(label);
        ImGui::TextUnformatted(model);
        ImGui::EndTooltip();
    }
    ImGui::PopID();
    if (clicked) {
        if (applyToSelection) {
            RecordUndoSnapshotNow();
            ObjectEntry& entry = objects_[selIndex_];
            entry.desc.model = model;
            entry.desc.texture = texture;
            RegenerateInstances(entry);
        } else {
            AddPropAtScreenCenter(model, texture);
        }
    }
    return true;
}

#else

/** @brief 右クリックメニューを描く（RenderEditorPanelsから毎フレーム呼ぶ） */
void StageEditor::RenderViewportContextMenu() { }
/** @brief 階層パネルの実際の編集内容を描画する（StageEditorHierarchyPanel::Renderへ委譲） */
void StageEditor::RenderHierarchy() { }
/** @brief 中央シーンビューの上部に編集モードと補助パネルの操作を表示する */
void StageEditor::RenderEditorToolbar() { }
/** @brief ゲーム画面を広く確認するための最小操作バーを表示する */
void StageEditor::RenderViewportFocusBar() { }
/** @brief ImGuiを使わない構成では何もしない */
void StageEditor::RenderGameViewport() { }
/** @brief 詳細パネルの実際の編集内容を描画する（StageEditorInspectorPanel::Renderへ委譲） */
void StageEditor::RenderInspector() { }
/** @brief モデル/テクスチャをプリセットから選んで置ける一覧パネル選択中の配置物があればそれに適用、無ければ新規追加する */
void StageEditor::RenderAssetPalette() { }

/** @brief Hierarchyツリーに1エントリ＋その子を再帰的に描く */
void StageEditor::DrawHierarchyEntry(int, int) { }

#endif

} // namespace engine::game
