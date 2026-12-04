/**
 * @file StageEditorRoomShelf.cpp
 * @brief 部品の棚の部屋のひな形（選んだ物をまとめて保存し、ほかのステージでも押すだけで置ける）
 * @note 保存と置き方は StageEditorPrefabService.cpp の SaveSelectedPrefab / InstantiatePrefab を使う
 */
#include "StageEditor.h"
#include "StageEditorGameModePanel.h"
#ifdef USE_IMGUI
#include "EditorFlowRow.h"
#include "EditorUI.h"
#include "StageEditorPrefabService.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <imgui.h>
#include <string>
#include <vector>

namespace engine::game {
namespace {
constexpr const char* kRoomDirectory = "Resources/Prefabs"; ///< 部屋のひな形を置くフォルダ
constexpr size_t kRoomLabelCapacity = 96; ///< ボタンの文字の入れ物の大きさ

/** @brief フォルダの部屋のひな形を名前の順に読み直す */
void ReloadRooms(std::vector<stageEditor::RoomShelfEntry>& rooms) {
    rooms.clear();
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(kRoomDirectory, error)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        const std::string name = entry.path().stem().string();
        rooms.push_back({ name, static_cast<int>(StageEditorPrefabService::Load(name).size()) });
    }
    std::sort(rooms.begin(), rooms.end(), [](const stageEditor::RoomShelfEntry& a, const stageEditor::RoomShelfEntry& b) {
        return a.name < b.name;
    });
}
} // namespace

/** @brief 部品の棚に部屋のひな形の保存と置く操作を出す */
void StageEditorGameModePanel::RenderRoomShelf(StageEditor& editor) {
    if (!ImGui::CollapsingHeader("部屋のひな形")) {
        return;
    }
    if (!editor.roomShelfLoaded_) {
        ReloadRooms(editor.roomShelf_);
        editor.roomShelfLoaded_ = true;
    }
    graphics::editorUI::TextDisabledWrapped("敵の部屋や足場の並びを複数選んで保存するとほかのステージでも押すだけで同じ並びを置けます（画面の中央に床の上へ乗せて置きます）");

    // 選んだ物をまとめて保存する
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##roomName", "部屋の名前（半角英数字）", editor.prefabName_, sizeof(editor.prefabName_));
    const bool hasSelection = editor.selKind_ == StageEditor::SelKind::kObject && editor.selIndex_ >= 0;
    ImGui::BeginDisabled(!hasSelection || editor.prefabName_[0] == '\0' || editor.playTestMode_);
    if (ImGui::Button("選んだ物を部屋として保存", ImVec2(-1.0f, 0.0f))) {
        editor.SaveSelectedPrefab();
        ReloadRooms(editor.roomShelf_);
    }
    ImGui::EndDisabled();
    if (!hasSelection) {
        graphics::editorUI::TextDisabledWrapped("Ctrl を押しながら配置物を選ぶとまとめて保存できます");
    }

    // 保存してある部屋を並べ、押すと画面の中央に置く（入りきる分だけ横に並べる）
    ImGui::SeparatorText("置く");
    if (editor.roomShelf_.empty()) {
        ImGui::TextDisabled("まだ保存した部屋がありません");
    }
    ImGui::BeginDisabled(editor.playTestMode_);
    engine::editor::FlowRow row;
    for (size_t index = 0; index < editor.roomShelf_.size(); ++index) {
        const stageEditor::RoomShelfEntry& room = editor.roomShelf_[index];
        char label[kRoomLabelCapacity];
        std::snprintf(label, sizeof(label), "%s（%d 個）", room.name.c_str(), room.partCount);
        ImGui::PushID(static_cast<int>(index));
        if (row.Button(label)) {
            strncpy_s(editor.prefabName_, room.name.c_str(), _TRUNCATE);
            editor.InstantiatePrefab();
        }
        ImGui::PopID();
    }
    ImGui::EndDisabled();
    if (ImGui::SmallButton("一覧を更新")) {
        ReloadRooms(editor.roomShelf_);
    }
}

} // namespace engine::game
#endif
