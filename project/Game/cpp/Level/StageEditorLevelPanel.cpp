/**
 * @file StageEditorLevelPanel.cpp
 * @brief ステージエディタの このレベル タブ（説明書き・空・常駐グラフ・プレイヤーの出る位置・中身の数）と、グラフの選び方の共通部品
 */
#include "StageEditor.h"
#include "StageEditorGameModePanel.h"
#include "StageEditorLevelPanel.h"
#ifdef USE_IMGUI
#include "GraphEditor.h"
#include "EditorFlowRow.h"
#include "EditorUI.h"
#include "EditorUiStyle.h"
#include <cctype>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <imgui.h>
#endif

#ifdef USE_IMGUI

namespace engine::game {
namespace {
constexpr const char* kLevelTemplateDirectory = "Resources/Levels/Templates"; ///< お手本のステージを置くフォルダ
constexpr const char* kLevelsDirectory = "Resources/Levels"; ///< レベルを置くフォルダ
constexpr const char* kGraphsDirectory = "Resources/Graphs"; ///< グラフを置くフォルダ
constexpr const char* kSkyFolder = "Resources/SkyDome/"; // 空の画像を置く場所
constexpr const char* kSkyImageExtension = ".png"; // 空の画像の拡張子
constexpr const char* kDefaultSkyFile = "skySphere.png"; // 既定の空（skyが空の時に使う画像、一覧には出さない）
constexpr const char* kGraphFolder = "Resources/Graphs/"; // グラフを置く場所
constexpr const char* kGraphExtension = ".json"; // グラフの拡張子
constexpr const char* kResidentGraphSuffix = "main"; // 常駐グラフを新しく作る時の名前の後ろ
constexpr const char* kNewLevelStem = "level"; // レベルがまだ保存されていない時の名前の頭
constexpr int kFirstDuplicateNumber = 2; // 同じ名前のグラフがある時に後ろへ付け始める番号
constexpr float kCommentBoxLines = 4.0f; // 説明書きの欄の高さ（行の数）
constexpr float kGraphStatusSeconds = 3.0f; // グラフの操作結果を画面に出しておく秒数
constexpr float kSpawnDragStep = 0.1f; // 出る位置をドラッグで動かす細かさ

/** @brief フォルダのお手本のステージを読み直す（ファイル名の順） */
void ReloadLevelTemplates(std::vector<stageEditor::LevelTemplateEntry>& templates) {
    templates.clear();
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(kLevelTemplateDirectory, error)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }
        const std::string path = entry.path().generic_string();
        const LevelData data = levelLoader::Load(path);
        const std::string mode = GameModeLibrary::GetInstance()->Find(data.gameMode).name;
        templates.push_back({ path, mode, data.comment });
    }
    std::sort(templates.begin(), templates.end(), [](const stageEditor::LevelTemplateEntry& a, const stageEditor::LevelTemplateEntry& b) {
        return a.path < b.path;
    });
}

/** @brief レベルの名前に使える文字だけか（半角英数字と_、空は不可） */
bool IsValidLevelName(const std::string& name) {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
    });
}

/** @brief フォルダの中から指定の拡張子のファイルの場所を名前順に集める（skipFileと同じ名前は除く） */
std::vector<std::string> CollectFiles(const char* folder, const char* extension, const char* skipFile) {
    std::vector<std::string> files;
    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(folder, error)) {
        const std::filesystem::path& path = file.path();
        if (!file.is_regular_file(error) || path.extension() != extension) {
            continue;
        }
        if (skipFile != nullptr && path.filename() == skipFile) {
            continue;
        }
        files.push_back(std::string(folder) + path.filename().string());
    }
    std::sort(files.begin(), files.end());
    return files;
}

/** @brief ファイルの場所から名前だけを取り出す */
std::string FileNameOf(const std::string& path) {
    return std::filesystem::path(path).filename().string();
}
} // namespace

/** @brief レベル全体の設定（説明書き・空・常駐グラフ・プレイヤーの出る位置・中身の数）をまとめて編集する */
void StageEditorLevelPanel::Render(StageEditor& editor) {
    if (!ImGui::BeginTabItem("このレベル", &editor.showLevelPanel_)) {
        return;
    }
    ImGui::TextWrapped("%s", editor.levelPath_.empty() ? "まだ保存していないレベル" : editor.levelPath_.c_str());

    // 説明書き: レベルのJSONの_commentに保存される（ゲームでは使わない）
    ImGui::SeparatorText("説明書き");
    const bool commentChanged = ImGui::InputTextMultiline("##levelComment", editor.commentBuffer_, sizeof(editor.commentBuffer_),
        ImVec2(-1.0f, ImGui::GetTextLineHeight() * kCommentBoxLines));
    if (editor.CaptureItemUndo(commentChanged)) {
        editor.comment_ = editor.commentBuffer_;
    }

    RenderSkyPicker(editor);
    StageEditorGameModePanel::Render(editor);

    // 常駐グラフはここでも選べる（フラグ起動グラフはグラフのタブで編集）
    ImGui::SeparatorText("常駐グラフ");
    RenderResidentGraphPicker(editor);
    ImGui::TextDisabled("フラグ起動グラフ %d 件", static_cast<int>(editor.flagGraphs_.size()));
    ImGui::SameLine();
    if (ImGui::SmallButton("グラフのタブを開く")) {
        editor.showGraphPanel_ = true;
    }

    // プレイヤーの出る位置: 数値で直すか、今見ている所へ置く
    ImGui::SeparatorText("プレイヤーの出る位置");
    ImGui::SetNextItemWidth(-1.0f);
    editor.CaptureItemUndo(ImGui::DragFloat3("##playerSpawn", &editor.playerSpawn_.x, kSpawnDragStep));
    if (ImGui::Button("ここへカメラ")) {
        editor.FocusCameraOn(editor.playerSpawn_);
    }
    ImGui::SameLine();
    if (ImGui::Button("画面の中央にする")) {
        editor.RecordUndoSnapshotNow();
        const Vector3 center = editor.ViewCenterOnGround();
        editor.playerSpawn_.x = editor.SnapValue(center.x);
        editor.playerSpawn_.y = editor.SnapValue(center.y);
        editor.statusMessage_ = "プレイヤーの出る位置を画面の中央にしました";
        editor.statusTimer_ = StageEditor::kStatusShortSeconds;
    }

    // 中身の数（敵の数え漏れや置きすぎに気づけるように）
    ImGui::SeparatorText("中身");
    const int enemyCount = static_cast<int>(std::count_if(editor.objects_.begin(), editor.objects_.end(), [](const StageEditor::ObjectEntry& entry) {
        return entry.EnemyBody() != nullptr;
    }));
    ImGui::Text("配置物 %d / 敵 %d / トリガー %d / チェックポイント %d", static_cast<int>(editor.objects_.size()), enemyCount,
        static_cast<int>(editor.triggers_.size()), static_cast<int>(editor.checkpoints_.size()));
    ImGui::EndTabItem();
}

/** @brief 空の画像を一覧から選ぶ欄（選ぶとすぐ画面の空に映る） */
void StageEditorLevelPanel::RenderSkyPicker(StageEditor& editor) {
    ImGui::SeparatorText("空");
    // 選んだ画像へ変える（元に戻せるよう、変える前に履歴を取る）
    auto choose = [&editor](const std::string& sky) {
        if (sky == editor.sky_) {
            return;
        }
        editor.RecordUndoSnapshotNow();
        editor.SetSky(sky);
        editor.statusMessage_ = sky.empty() ? "空を既定に戻しました" : "空を " + sky + " にしました";
        editor.statusTimer_ = StageEditor::kStatusShortSeconds;
    };
    const std::string current = editor.sky_.empty() ? std::string("既定の空") : FileNameOf(editor.sky_);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##sky", current.c_str())) {
        if (ImGui::Selectable("既定の空", editor.sky_.empty())) {
            choose(std::string());
        }
        for (const std::string& image : CollectFiles(kSkyFolder, kSkyImageExtension, kDefaultSkyFile)) {
            if (ImGui::Selectable(FileNameOf(image).c_str(), image == editor.sky_)) {
                choose(image);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::TextDisabled("空の画像は repos/tools/gen_sky.js で作る");
}

/** @brief グラフを一覧から選ぶ欄（allowNoneなら なし も選べる）、選び直したらtrue */
bool StageEditorLevelPanel::RenderGraphPathPicker(const char* id, std::string& path, bool allowNone) {
    bool changed = false;
    const std::string current = path.empty() ? std::string("なし") : FileNameOf(path);
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo(id, current.c_str())) {
        if (allowNone && ImGui::Selectable("なし", path.empty())) {
            changed = !path.empty();
            path.clear();
        }
        for (const std::string& graph : CollectFiles(kGraphFolder, kGraphExtension, nullptr)) {
            if (ImGui::Selectable(FileNameOf(graph).c_str(), graph == path) && graph != path) {
                path = graph;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

/** @brief 常駐グラフを選ぶ欄と、開く・新しく作るのボタン（このレベルとグラフのタブで共通） */
void StageEditorLevelPanel::RenderResidentGraphPicker(StageEditor& editor) {
    std::string picked = editor.graphPath_;
    if (RenderGraphPathPicker("##residentGraph", picked, true)) {
        editor.RecordUndoSnapshotNow();
        editor.graphPath_ = picked;
        strncpy_s(editor.graphPathBuffer_, editor.graphPath_.c_str(), _TRUNCATE);
    }
    // 選んだグラフをノードエディタで開く（無ければ押せない）
    ImGui::BeginDisabled(editor.graphPath_.empty());
    if (ImGui::Button("ノードエディタで開く##resident")) {
        GraphEditor::GetInstance()->OpenAndShow(editor.graphPath_);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    // レベルの名前から空いている名前を決めて、空のグラフをノードエディタで開く（保存はノードエディタで行う）
    if (ImGui::Button("新しく作る##resident")) {
        editor.RecordUndoSnapshotNow();
        editor.graphPath_ = MakeNewGraphPath(editor, kResidentGraphSuffix);
        strncpy_s(editor.graphPathBuffer_, editor.graphPath_.c_str(), _TRUNCATE);
        GraphEditor::GetInstance()->OpenAndShow(editor.graphPath_);
        editor.statusMessage_ = "新しいグラフ " + editor.graphPath_ + " を開きました、ノードエディタで保存してください";
        editor.statusTimer_ = StageEditor::kStatusLongSeconds;
    }
}

/** @brief レベルの名前とsuffixから、まだ使われていないグラフの場所を作る（level01_main.jsonのように） */
std::string StageEditorLevelPanel::MakeNewGraphPath(const StageEditor& editor, const std::string& suffix) {
    const std::string stem = editor.levelPath_.empty() ? std::string(kNewLevelStem) : std::filesystem::path(editor.levelPath_).stem().string();
    const std::string base = std::string(kGraphFolder) + stem + "_" + suffix;
    std::string path = base + kGraphExtension;
    std::error_code error;
    for (int number = kFirstDuplicateNumber; std::filesystem::exists(path, error); ++number) {
        path = base + "_" + std::to_string(number) + kGraphExtension;
    }
    return path;
}

/** @brief フラグ起動グラフの紐付けを1行ずつ並べ、削除とノードエディタで開くボタンを付ける */
void StageEditorLevelPanel::RenderFlagGraphList(StageEditor& editor) {
    constexpr float kRemoveButtonWidth = 24.0f;
    for (int i = 0; i < static_cast<int>(editor.flagGraphs_.size()); ++i) {
        // 削除した時点で並びが変わるのでこの回で一覧の表示を打ち切る
        ImGui::PushID(i);
        if (ImGui::Button("x", ImVec2(kRemoveButtonWidth, 0.0f))) {
            editor.RecordUndoSnapshotNow();
            editor.flagGraphs_.erase(editor.flagGraphs_.begin() + i);
            ImGui::PopID();
            break;
        }
        ImGui::SameLine();
        // この紐付けのグラフをノードエディタで開く
        if (ImGui::SmallButton("開く")) {
            GraphEditor::GetInstance()->OpenAndShow(editor.flagGraphs_[i].graphPath);
        }
        ImGui::SameLine();
        // どのフラグでどのグラフが走るかを1行で出す
        ImGui::TextWrapped("%s  →  %s", editor.flagGraphs_[i].flag.c_str(), editor.flagGraphs_[i].graphPath.c_str());
        ImGui::PopID();
    }
}

/** @brief フラグ名とグラフを入力して紐付けを1つ足す欄を出す */
void StageEditorLevelPanel::RenderNewFlagGraph(StageEditor& editor) {
    // フラグ名とグラフのパスが両方入力されたら紐付けを追加できる
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##newFlag", "フラグ名（トリガー/条件のフラグ、pickup_<名前> 等）", editor.newFlagGraphFlag_, sizeof(editor.newFlagGraphFlag_));
    // 紐付けるグラフは一覧から選ぶか、フラグ名から新しく作る（下の欄で直接書き換えもできる）
    std::string pickedFlagGraph = editor.newFlagGraphPath_;
    if (RenderGraphPathPicker("##newFlagPathPicker", pickedFlagGraph, false)) {
        strncpy_s(editor.newFlagGraphPath_, pickedFlagGraph.c_str(), _TRUNCATE);
    }
    ImGui::BeginDisabled(editor.newFlagGraphFlag_[0] == '\0');
    if (ImGui::Button("フラグ名で新しく作る")) {
        const std::string created = MakeNewGraphPath(editor, editor.newFlagGraphFlag_);
        strncpy_s(editor.newFlagGraphPath_, created.c_str(), _TRUNCATE);
        GraphEditor::GetInstance()->OpenAndShow(created);
        editor.statusMessage_ = "新しいグラフ " + created + " を開きました、ノードエディタで保存してから紐付けを追加してください";
        editor.statusTimer_ = kGraphStatusSeconds;
    }
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##newFlagPath", "グラフJSONのパス", editor.newFlagGraphPath_, sizeof(editor.newFlagGraphPath_));
    const bool canAdd = editor.newFlagGraphFlag_[0] != '\0' && editor.newFlagGraphPath_[0] != '\0';
    ImGui::BeginDisabled(!canAdd);
    if (ImGui::Button("紐付けを追加", ImVec2(-1.0f, 0.0f))) {
        // 元に戻せるよう追加する前に履歴を取る
        editor.RecordUndoSnapshotNow();
        FlagGraphBinding binding;
        binding.flag = editor.newFlagGraphFlag_;
        binding.graphPath = editor.newFlagGraphPath_;
        editor.flagGraphs_.push_back(std::move(binding));
        // 同じグラフを別のフラグで続けて紐付けやすいよう、フラグ名だけ空に戻す
        editor.newFlagGraphFlag_[0] = '\0';
    }
    ImGui::EndDisabled();
}

/** @brief レベルに紐付ける常駐グラフとフラグ起動グラフの一覧を編集する */
void StageEditorLevelPanel::RenderGraphPanel(StageEditor& editor) {
    // 補助パネル領域のタブとして出し常駐とフラグ起動の違いを先頭に説明する
    if (!ImGui::BeginTabItem("グラフ", &editor.showGraphPanel_)) {
        return;
    }
    ImGui::TextWrapped("このレベルで動かすノードグラフ（F1で編集）を紐付けます、常駐グラフは読込直後から走りフラグ起動グラフは指定フラグが立った瞬間に走ります");

    // 常駐グラフ: 一覧から選ぶ（このレベルのタブと同じ欄）
    ImGui::SeparatorText("常駐グラフ");
    RenderResidentGraphPicker(editor);

    // フラグ起動グラフの一覧（xで削除、開くでノードエディタへ）
    ImGui::SeparatorText("フラグ起動グラフ");
    ImGui::TextDisabled("例  トリガーのフラグ room_start_0 → 敵出現の演出グラフ");
    RenderFlagGraphList(editor);
    RenderNewFlagGraph(editor);

    // 編集した内容でレベルのグラフを最初から走らせ直す
    ImGui::SeparatorText("実行状態");
    ImGui::Text("実行中のグラフ: %d", editor.levelGraphs_.GetRunningCount());
    if (ImGui::Button("グラフを再起動（保存内容で読み直す）", ImVec2(-1.0f, 0.0f))) {
        // 今の編集内容からグラフの設定だけを詰めて渡す
        LevelData data;
        data.graphPath = editor.graphPath_;
        data.flagGraphs = editor.flagGraphs_;
        editor.levelGraphs_.Start(data);
        editor.statusMessage_ = "レベルのグラフを再起動しました";
        editor.statusTimer_ = kGraphStatusSeconds;
    }
    graphics::editorUI::HelpMarker("グラフの編集はF1のノードエディタで行い、保存後にここで再起動すると反映されます");
    ImGui::EndTabItem();
}

/** @brief お手本のステージを名前を付けて写して新しいレベルとして開く欄 */
void StageEditorLevelPanel::RenderLevelTemplates(StageEditor& editor) {
    // 開いた時にフォルダを読み直す（閉じている間は何もしない）
    const bool open = ImGui::CollapsingHeader("お手本のステージから新しいレベルを作る");
    if (ImGui::IsItemToggledOpen() || (open && editor.levelTemplates_.empty())) {
        ReloadLevelTemplates(editor.levelTemplates_);
    }
    if (!open) {
        return;
    }
    graphics::editorUI::TextDisabledWrapped("型ごとのお手本を写して新しいレベルとして開きます、クリアのグラフも一緒に写すのですぐに遊んで確かめられます");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##templateLevelName", "新しいレベルの名前（半角英数字と _）", editor.templateLevelName_, sizeof(editor.templateLevelName_));
    const std::string name = editor.templateLevelName_;
    const bool validName = IsValidLevelName(name);
    if (!validName) {
        ImGui::TextColored(engine::editor::uiStyle::kWarningColor, "名前は半角英数字と _ だけにしてください");
    }
    if (editor.levelTemplates_.empty()) {
        ImGui::TextDisabled("%s にお手本がありません", kLevelTemplateDirectory);
        return;
    }
    // お手本ごとのボタン（入りきる分だけ横に並べる）
    ImGui::BeginDisabled(!validName || editor.playTestMode_);
    engine::editor::FlowRow row;
    for (size_t index = 0; index < editor.levelTemplates_.size(); ++index) {
        const stageEditor::LevelTemplateEntry& entry = editor.levelTemplates_[index];
        ImGui::PushID(static_cast<int>(index));
        if (row.Button(entry.label.c_str())) {
            CreateLevelFromTemplate(editor, entry.path, name);
        }
        if (!entry.comment.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            graphics::editorUI::TooltipWrapped("%s", entry.comment.c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndDisabled();
}

/** @brief お手本のステージから新しいレベルを作って開く（クリアのグラフも名前を変えて写す） */
bool StageEditorLevelPanel::CreateLevelFromTemplate(StageEditor& editor, const std::string& templatePath, const std::string& name) {
    // 失敗した理由をステータスに出してfalseを返す
    const auto fail = [&editor](const std::string& message) {
        editor.statusMessage_ = message;
        editor.statusTimer_ = StageEditor::kStatusLongSeconds;
        return false;
    };
    if (editor.dirty_) {
        return fail("保存していない変更があります、先に保存してから作ってください");
    }
    if (!IsValidLevelName(name)) {
        return fail("名前は半角英数字と _ だけにしてください");
    }
    // 同じ名前のレベルやグラフがあれば上書きしない
    const std::string levelPath = std::string(kLevelsDirectory) + "/" + name + ".json";
    const std::string graphPath = std::string(kGraphsDirectory) + "/" + name + "_main.json";
    std::error_code error;
    if (std::filesystem::exists(levelPath, error)) {
        return fail("同じ名前のレベルがあります: " + levelPath);
    }
    LevelData data = levelLoader::Load(templatePath);
    if (data.objects.empty()) {
        return fail("お手本を読み込めませんでした: " + templatePath);
    }
    // クリアのグラフは新しいレベル用に写してお手本のグラフを書き換えないようにする
    if (!data.graphPath.empty()) {
        if (std::filesystem::exists(graphPath, error)) {
            return fail("同じ名前のグラフがあります: " + graphPath);
        }
        std::filesystem::copy_file(data.graphPath, graphPath, error);
        if (error) {
            return fail("グラフを写せませんでした: " + data.graphPath);
        }
        data.graphPath = graphPath;
    }
    if (!levelLoader::Save(levelPath, data)) {
        return fail("レベルを保存できませんでした: " + levelPath);
    }
    editor.Open(levelPath, editor.modelCommon_, editor.camera_);
    editor.statusMessage_ = "お手本から新しいレベルを作りました: " + levelPath;
    editor.statusTimer_ = StageEditor::kStatusLongSeconds;
    return true;
}

} // namespace engine::game

#endif
