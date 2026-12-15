/**
 * @file JsonConfigEditor.cpp
 * @brief 設定JSONの一覧・木の編集・保存と、ファイルの場所の候補の自動検出を実装するファイル
 */
#ifdef USE_IMGUI
#include "JsonConfigEditor.h"
#include "JsonConfigEditorShared.h"
#include "EditorUI.h"
#include "EditorFlowRow.h"
#include "JsonHelper.h"
#include "StringUtility.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <imgui.h>
#include <Windows.h>
#include <iterator>

namespace engine::graphics {
namespace {

constexpr const char* kWindowTitle = "調整値エディタ";
constexpr float kFileListWidth = 210.0f;
constexpr double kAssetRescanSeconds = 3.0; // 素材フォルダを調べ直す間隔
constexpr size_t kMaxUndoCount = 50; // 元に戻せる回数
constexpr ImVec2 kInitialWindowSize = { 760.0f, 560.0f }; // 初めて開いた時のウィンドウの大きさ
constexpr size_t kVector3Size = 3;
constexpr size_t kColorSize = 4;
using jsonConfigEditorShared::kLiveColor;
using jsonConfigEditorShared::kNextBootColor;
using jsonConfigEditorShared::SavedChild;
using jsonConfigEditorShared::SavedElement;
/** @brief UTF-8の文字列からパスを作る（C++20で非推奨になったu8pathの代わり） */
std::filesystem::path Utf8Path(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
constexpr const char* kNoFileLabel = "（なし）";
constexpr size_t kTextInputCapacity = 512; ///< 文字列の欄で一度に編集できる文字数（終わりの0を含むバイト数）
constexpr const char* kNumberFormat = "%.4g"; ///< 小数の表示の書式（単位はこの後ろに付ける）
constexpr ImGuiColorEditFlags kColorFlags = ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaBar
    | ImGuiColorEditFlags_AlphaPreviewHalf; ///< 色の編集（0〜1の数値、不透明度の帯と市松模様の見本）

/** @brief 拡張子ごとの素材の種類（プルダウンの候補を同じ種類に絞るのに使う） */
struct AssetCategory {
    const char* name;
    std::array<const char*, 5> extensions;
};
constexpr AssetCategory kAssetCategories[] = {
    { "image", { ".png", ".jpg", ".jpeg", ".dds", ".tga" } },
    { "model", { ".obj", ".gltf", ".glb", ".fbx", nullptr } },
    { "sound", { ".mp3", ".wav", ".ogg", nullptr, nullptr } },
};

/** @brief パスをUTF-8の文字列にする（JSONとImGuiはUTF-8なので、日本語のファイル名でも化けないようにする） */
std::string ToUtf8(const std::filesystem::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

/** @brief 拡張子から素材の種類を返す（素材でなければ空） */
std::string CategoryOf(const std::string& path) {
    const std::string extension = StringUtility::ToLower(ToUtf8(std::filesystem::path(std::u8string(path.begin(), path.end())).extension()));
    for (const AssetCategory& category : kAssetCategories) {
        for (const char* candidate : category.extensions) {
            if (candidate != nullptr && extension == candidate) {
                return category.name;
            }
        }
    }
    return {};
}

/** @brief 文字列がファイルの場所に見えるか（素材の拡張子で終わる、またはResources/ から始まる） */
bool LooksLikeAssetPath(const std::string& text) {
    return !CategoryOf(text).empty() || text.rfind("Resources/", 0) == 0;
}

/** @brief "グループ.キー"の形で子の場所を作る */
std::string JoinPath(const std::string& parent, const std::string& key) {
    return parent.empty() ? key : parent + "." + key;
}

using Json = nlohmann::json;
constexpr const char* kConflictPopup = "ほかで変更された項目";
constexpr float kConflictWidth = 430.0f;
constexpr float kConflictListHeight = 150.0f;

/** @brief 同じフォルダに書き終えてから日本語名の保存先に移す、別名保存では既存ファイルを保護する */
bool WriteConfig(const std::filesystem::path& path, const Json& data, const Json* expected) {
    constexpr int kIndent = 2;
    wchar_t temporary[MAX_PATH] = {};
    if (!GetTempFileNameW(path.parent_path().c_str(), L"cfg", 0, temporary)) {
        return false;
    }
    std::ofstream file(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    // 文字列に壊れたUTF-8が混じっていても例外にせず置き換え文字にして書き出す
    file << data.dump(kIndent, ' ', false, Json::error_handler_t::replace) << '\n';
    file.close();
    // 書き出し中にも別の保存が入ったら次の保存操作であらためて比較する
    bool current = true;
    if (expected) {
        std::ifstream latest(path, std::ios::binary);
        current = latest && Json::parse(latest, nullptr, false) == *expected;
    }
    const DWORD flags = expected ? MOVEFILE_WRITE_THROUGH | MOVEFILE_REPLACE_EXISTING : MOVEFILE_WRITE_THROUGH;
    const bool saved = file && current && MoveFileExW(temporary, path.c_str(), flags);
    if (!saved) {
        DeleteFileW(temporary);
    }
    return saved;
}

/** @brief 欠けている項目も区別して値を比較する */
bool SameValue(const Json* a, const Json* b) {
    return a && b ? *a == *b : a == b;
}

/** @brief 共通の元データを基準に双方の変更を統合して異なる変更が重なった場所を集める */
std::optional<Json> MergeValue(const Json* base, const Json* mine, const Json* disk, const std::string& path,
    bool preferFile, std::vector<std::string>& conflicts) {
    const Json* chosen = mine;
    if (SameValue(base, mine)) {
        chosen = disk;
    } else if (!SameValue(base, disk) && !SameValue(mine, disk)) {
        if (mine && mine->is_object() && disk && disk->is_object() && (!base || base->is_object())) {
            // 双方が消したキーは結果に含めない
            std::set<std::string> keys;
            for (const Json* object : { mine, disk }) {
                for (const auto& item : object->items()) {
                    keys.insert(item.key());
                }
            }
            Json merged = Json::object();
            for (const auto& key : keys) {
                auto child = MergeValue(SavedChild(base, key), SavedChild(mine, key), SavedChild(disk, key),
                    JoinPath(path, key), preferFile, conflicts);
                if (child) {
                    merged[key] = std::move(*child);
                }
            }
            return merged;
        }
        conflicts.push_back(path);
        chosen = preferFile ? disk : mine;
    }
    return chosen ? std::optional<Json>(*chosen) : std::nullopt;
}

/** @brief 3つ・4つの数値だけの配列か */
bool IsNumberArray(const nlohmann::json& value, size_t size) {
    if (!value.is_array() || value.size() != size) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const nlohmann::json& v) { return v.is_number(); });
}

/** @brief 色として編集する配列か（キーにcolorを含む4つの数値、または不透明度の無い3つの数値） */
bool IsColor(const nlohmann::json& value, const std::string& key, size_t size) {
    return IsNumberArray(value, size) && StringUtility::ToLower(key).find("color") != std::string::npos;
}

/** @brief 配列の要素の見出し（name / id / typeのどれかがあればそれを添える） */
std::string ElementCaption(const nlohmann::json& element, size_t index) {
    std::string caption = "[" + std::to_string(index) + "]";
    if (element.is_object()) {
        for (const char* key : { "name", "id", "type" }) {
            const auto found = element.find(key);
            if (found != element.end() && found->is_string()) {
                return caption + " " + found->get<std::string>();
            }
        }
    } else if (element.is_string()) {
        return caption + " " + element.get<std::string>();
    }
    return caption;
}

} // namespace

/** @brief ただ1つのエディタを返す（初回の呼び出しで作る） */
JsonConfigEditor* JsonConfigEditor::GetInstance() {
    static JsonConfigEditor sInstance;
    return &sInstance;
}

/** @brief 対象フォルダと名前の表を設定する */
void JsonConfigEditor::Initialize(const std::string& configDirectory, const std::string& labelsPath, const std::string& assetDirectory) {
    configDirectory_ = configDirectory;
    labelsPath_ = labelsPath;
    assetDirectory_ = assetDirectory;
    labels_ = JsonHelper::Load(labelsPath_);
    ScanConfigFiles();
}

/** @brief 指定ファイルを保存した直後に呼ぶ処理を登録する */
void JsonConfigEditor::SetReloadCallback(const std::string& fileName, std::function<void()> onSaved) {
    reloadCallbacks_[fileName] = std::move(onSaved);
}

/** @brief フォルダを調べてファイルの一覧を作り直す（開いている内容は残す） */
void JsonConfigEditor::ScanConfigFiles() {
    std::error_code error;
    if (!std::filesystem::is_directory(configDirectory_, error)) {
        for (FileEntry& entry : files_) {
            entry.missing = entry.dirty || entry.pendingEdit;
        }
        return;
    }
    const nlohmann::json hidden = labels_.value("_hidden", nlohmann::json::array());
    const nlohmann::json titles = labels_.value("_files", nlohmann::json::object());
    // 並びが変わっても同じファイルを選んだままにする
    const std::string selectedFile = selected_ >= 0 && selected_ < static_cast<int>(files_.size()) ? files_[selected_].fileName : std::string();
    std::vector<FileEntry> scanned;
    for (const auto& item : std::filesystem::directory_iterator(Utf8Path(configDirectory_), error)) {
        if (!item.is_regular_file() || StringUtility::ToLower(ToUtf8(item.path().extension())) != ".json") {
            continue;
        }
        const std::string fileName = ToUtf8(item.path().filename());
        if (std::find(hidden.begin(), hidden.end(), fileName) != hidden.end()) {
            continue;
        }
        // 開いたことのあるファイルは編集中の内容を引き継ぐ
        const auto existing = std::find_if(files_.begin(), files_.end(), [&](const FileEntry& e) { return e.fileName == fileName; });
        if (existing != files_.end()) {
            existing->missing = false;
            existing->title = titles.value(fileName, fileName);
            scanned.push_back(std::move(*existing));
            existing->dirty = false;
            existing->pendingEdit = false;
            continue;
        }
        FileEntry entry;
        entry.fileName = fileName;
        entry.path = ToUtf8(item.path());
        entry.title = titles.value(fileName, fileName);
        scanned.push_back(std::move(entry));
    }
    // 見つからなかったファイルでも編集が残っていれば救出できるようにする
    for (FileEntry& entry : files_) {
        if (entry.dirty || entry.pendingEdit) {
            entry.missing = !std::filesystem::exists(Utf8Path(entry.path), error);
            scanned.push_back(std::move(entry));
        }
    }
    // 日本語の名前があるファイルを先に、その中は名前順に並べる
    std::sort(scanned.begin(), scanned.end(), [&](const FileEntry& a, const FileEntry& b) {
        const bool aNamed = titles.contains(a.fileName);
        const bool bNamed = titles.contains(b.fileName);
        if (aNamed != bNamed) {
            return aNamed;
        }
        return a.fileName < b.fileName;
    });
    files_ = std::move(scanned);
    const auto reselected = std::find_if(files_.begin(), files_.end(), [&](const FileEntry& e) { return e.fileName == selectedFile; });
    if (reselected != files_.end()) {
        selected_ = static_cast<int>(std::distance(files_.begin(), reselected));
    }
    selected_ = std::clamp(selected_, 0, (std::max)(static_cast<int>(files_.size()) - 1, 0));
}

/** @brief 素材フォルダを調べてファイルの場所の候補を作り直す */
void JsonConfigEditor::ScanAssets() {
    assetsByCategory_.clear();
    std::error_code error;
    if (!std::filesystem::is_directory(assetDirectory_, error)) {
        return;
    }
    // ゲームが読むのと同じ"Resources/..."の形にそろえる
    const std::filesystem::path base = std::filesystem::path(assetDirectory_).parent_path();
    for (auto it = std::filesystem::recursive_directory_iterator(assetDirectory_, error);
        it != std::filesystem::recursive_directory_iterator(); it.increment(error)) {
        if (error || !it->is_regular_file()) {
            continue;
        }
        const std::string category = CategoryOf(ToUtf8(it->path()));
        if (category.empty()) {
            continue;
        }
        assetsByCategory_[category].push_back(ToUtf8(std::filesystem::relative(it->path(), base, error)));
    }
    for (auto& [category, paths] : assetsByCategory_) {
        std::sort(paths.begin(), paths.end());
    }
}

/** @brief ファイルを読み込んで編集を始める */
void JsonConfigEditor::LoadEntry(FileEntry& entry) {
    std::ifstream file(Utf8Path(entry.path), std::ios::binary);
    entry.data = file ? Json::parse(file, nullptr, false) : JsonHelper::Load(entry.path);
    if (entry.data.is_discarded()) {
        entry.data = nullptr;
    }
    entry.saved = entry.data;
    entry.loaded = true;
    entry.dirty = false;
    // 読み直した後は前の内容へ戻せないので履歴も作り直す
    entry.undoBase = entry.data;
    entry.undoStack.clear();
    entry.redoStack.clear();
    entry.pendingEdit = false;
}

/** @brief 登録した読み直しを全部呼び、開いているファイルの表示もファイルの中身に合わせ直す */
JsonConfigEditor::ReloadAllResult JsonConfigEditor::ReloadAll() {
    ReloadAllResult result;
    // ゲームへ読み直させる（登録した物だけ）
    for (const auto& [fileName, callback] : reloadCallbacks_) {
        if (callback) {
            callback();
            ++result.gameReloaded;
        }
    }
    // このエディタの表示を合わせ直す（保存していない変更があるファイルはそのまま残す）
    for (FileEntry& entry : files_) {
        if (!entry.loaded) {
            continue;
        }
        if (entry.dirty || entry.pendingEdit) {
            ++result.keptUnsaved;
            continue;
        }
        LoadEntry(entry);
        ++result.editorRefreshed;
    }
    status_ = "設定ファイルを読み直しました";
    return result;
}

/** @brief 編集中の内容を書き出し登録された読み直しを呼ぶ */
void JsonConfigEditor::SaveEntry(FileEntry& entry, bool resolved, bool preferFile) {
    const auto path = Utf8Path(entry.path);
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::error_code error;
        entry.missing = !std::filesystem::exists(path, error) && !error;
        status_ = "ファイルを読み込めませんでした: " + entry.path;
        return;
    }
    const Json disk = Json::parse(file, nullptr, false);
    file.close();
    if (disk.is_discarded()) {
        status_ = "ファイルの内容を読み取れないため保存を中止しました: " + entry.path;
        return;
    }
    std::vector<std::string> conflicts;
    const auto merged = MergeValue(&entry.saved, &entry.data, &disk, {}, preferFile, conflicts);
    if (!conflicts.empty() && (!resolved || disk != entry.conflictDisk)) {
        entry.conflictDisk = disk;
        entry.conflictMessage = "ほかで変更された項目があります";
        for (const auto& pathName : conflicts) {
            std::string caption;
            size_t start = 0;
            while (start < pathName.size()) {
                const size_t end = pathName.find('.', start);
                caption += (caption.empty() ? "" : " / ") + LabelFor(pathName.substr(0, end), pathName.substr(start, end - start));
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            entry.conflictMessage += "\n・" + (caption.empty() ? entry.title : caption);
        }
        ImGui::OpenPopup(kConflictPopup);
        return;
    }
    if (!WriteConfig(path, *merged, &disk)) {
        status_ = "保存できませんでした、外部の変更と書き込み先を確認してもう一度保存してください: " + entry.path;
        return;
    }
    FinishSave(entry, *merged, disk != entry.saved);
}

/** @brief 保存された値を表示に戻して古い外部値を含む履歴を消す */
void JsonConfigEditor::FinishSave(FileEntry& entry, const Json& merged, bool resetHistory) {
    status_ = "保存しました: " + entry.fileName;
    entry.data = merged;
    entry.saved = merged;
    if (resetHistory) {
        entry.undoStack.clear();
        entry.redoStack.clear();
        entry.undoBase = merged;
        entry.pendingEdit = false;
    }
    entry.dirty = false;
    entry.conflictDisk = nullptr;
    entry.conflictMessage.clear();
    const auto callback = reloadCallbacks_.find(entry.fileName);
    if (callback != reloadCallbacks_.end() && callback->second) {
        callback->second();
    }
}

/** @brief 操作中の項目が無くなったら、溜めていた変更を1回分の履歴として確定する */
void JsonConfigEditor::CommitPendingEdit(FileEntry& entry) {
    if (!entry.pendingEdit || ImGui::IsAnyItemActive()) {
        return;
    }
    entry.pendingEdit = false;
    entry.undoStack.push_back(std::move(entry.undoBase));
    if (entry.undoStack.size() > kMaxUndoCount) {
        entry.undoStack.erase(entry.undoStack.begin());
    }
    entry.redoStack.clear();
    entry.undoBase = entry.data;
    entry.dirty = entry.data != entry.saved;
}

/** @brief 片方の履歴の最新の内容へ移り、今の内容をもう片方の履歴へ積む（元に戻す・やり直すの共通処理） */
void JsonConfigEditor::StepHistory(FileEntry& entry, std::vector<nlohmann::json>& source, std::vector<nlohmann::json>& destination) {
    if (entry.pendingEdit || source.empty()) {
        return;
    }
    destination.push_back(std::move(entry.data));
    entry.data = std::move(source.back());
    source.pop_back();
    entry.undoBase = entry.data;
    entry.dirty = entry.data != entry.saved;
}

/** @brief 表示中ならウィンドウを描く */
void JsonConfigEditor::Draw() {
    if (!open_) {
        return;
    }
    // ファイルを足したら出るよう、開いている間は素材を定期的に調べ直す
    const double now = ImGui::GetTime();
    if (lastAssetScanTime_ < 0.0 || now - lastAssetScanTime_ > kAssetRescanSeconds) {
        ScanAssets();
        lastAssetScanTime_ = now;
    }

    ImGui::SetNextWindowSize(kInitialWindowSize, ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(kWindowTitle, &open_)) {
        ImGui::End();
        return;
    }
    DrawFileList();
    ImGui::SameLine();
    ImGui::BeginChild("##contents", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    if (selected_ >= 0 && selected_ < static_cast<int>(files_.size())) {
        DrawFileContents(files_[selected_]);
    } else {
        ImGui::TextDisabled("設定ファイルがありません（%s）", configDirectory_.c_str());
    }
    ImGui::EndChild();
    ImGui::End();
}

/** @brief 左側のファイル一覧を描く */
void JsonConfigEditor::DrawFileList() {
    constexpr float kMaxListRatio = 0.4f;
    const float listWidth = (std::min)(kFileListWidth, ImGui::GetContentRegionAvail().x * kMaxListRatio);
    ImGui::BeginChild("##files", ImVec2(listWidth, 0.0f), ImGuiChildFlags_Borders);
    if (ImGui::Button("一覧を更新")) {
        labels_ = JsonHelper::Load(labelsPath_);
        ScanConfigFiles();
    }
    editorUI::HelpMarker("フォルダに足したJSONや、名前の表（tuning_labels.json）の変更を読み込み直します");
    ImGui::Separator();
    for (int i = 0; i < static_cast<int>(files_.size()); ++i) {
        DrawFileListRow(i);
    }
    ImGui::EndChild();
}

/** @brief 元のファイルがなくなった編集を別名保存するか、確認して破棄する */
void JsonConfigEditor::DrawMissingFile(FileEntry& entry) {
    editorUI::TextDisabledWrapped("元のファイルが見つかりません、変更を残すには新しいファイル名を入力してください");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##newFileName", "新しいファイル名", entry.newName, sizeof(entry.newName));
    const std::string name = entry.newName;
    engine::editor::FlowRow actions;
    if (actions.Button("別の名前で保存")) {
        // フォルダの指定や機器名を受け付けず、新規ファイルだけに書く
        const auto stem = StringUtility::ToLower(name.substr(0, name.find('.')));
        constexpr size_t kDeviceNameLength = 4;
        const bool numberedDevice = stem.size() == kDeviceNameLength && (stem.starts_with("com") || stem.starts_with("lpt"))
            && std::isdigit(static_cast<unsigned char>(stem.back()));
        const bool device = stem == "con" || stem == "nul" || stem == "prn" || stem == "aux"
            || stem == "conin$" || stem == "conout$" || numberedDevice;
        if (name.empty() || name.front() == '.' || name.back() == ' ' || name.back() == '.'
            || name.find_first_of("/\\\\:\"<>|?*") != std::string::npos || device) {
            status_ = "フォルダを含まない、有効なファイル名を入力してください";
        } else {
            const std::string fileName = StringUtility::ToLower(name).ends_with(".json") ? name : name + ".json";
            const auto destination = Utf8Path(configDirectory_) / Utf8Path(fileName);
            // 別の未保存の編集が元の名前を保持している場合も、その名前を使わない
            const auto used = std::ranges::any_of(files_, [&](const FileEntry& other) {
                const auto otherName = Utf8Path(other.fileName);
                return CompareStringOrdinal(destination.filename().c_str(), -1, otherName.c_str(), -1, TRUE) == CSTR_EQUAL;
            });
            if (!used && WriteConfig(destination, entry.data, nullptr)) {
                entry.fileName = fileName;
                entry.path = ToUtf8(destination);
                entry.title = fileName;
                entry.missing = false;
                FinishSave(entry, entry.data, true);
                return;
            }
            status_ = "保存に失敗しました: " + ToUtf8(destination) + "（使われていない名前を指定してください）";
        }
    }
    constexpr const char* kDiscardPopup = "未保存の編集を捨てる確認";
    if (actions.Button("変更を捨てる")) {
        ImGui::OpenPopup(kDiscardPopup);
    }
    if (editorUI::ConfirmModal(kDiscardPopup, "このファイルの未保存の変更を捨てますか？", "捨てる") == editorUI::ConfirmResult::kOk) {
        files_.erase(files_.begin() + selected_);
        selected_ = (std::min)(selected_, static_cast<int>(files_.size()) - 1);
        status_.clear();
        return;
    }
    editorUI::TextDisabledWrapped("%s", status_.c_str());
}

/** @brief 保存・履歴・読み直しのボタンと、そのショートカットを処理する */
void JsonConfigEditor::DrawFileToolbar(FileEntry& entry) {
    // 保存（変更が無い間は押せない）
    engine::editor::FlowRow actions;
    ImGui::BeginDisabled(!entry.dirty);
    if (actions.Button("保存 (Ctrl+S)")) {
        SaveEntry(entry);
    }
    ImGui::EndDisabled();
    if (entry.dirty && editorUI::CtrlShortcut(ImGuiKey_S, true)) {
        SaveEntry(entry);
    }
    // 共通の確認小窓にファイル側の値を選ぶボタンと、スクロールできる項目一覧を添える
    bool useFile = false;
    if (ImGui::BeginPopupModal(kConflictPopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::BeginChild("##conflictNames", ImVec2((std::min)(kConflictWidth, ImGui::GetMainViewport()->WorkSize.x), kConflictListHeight));
        ImGui::TextWrapped("%s", entry.conflictMessage.c_str());
        ImGui::EndChild();
        if (ImGui::Button("ファイルの値を使う")) {
            useFile = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    const auto choice = editorUI::ConfirmModal(kConflictPopup, "競合した項目に使う値を選んでください", "自分の値で上書き", "やめる");
    if (useFile || choice == editorUI::ConfirmResult::kOk) {
        SaveEntry(entry, true, useFile);
    }
    // 元に戻す・やり直す（どちらもボタンとキーを受ける）
    const auto historyButton = [&](const char* label, ImGuiKey key, std::vector<nlohmann::json>& source, std::vector<nlohmann::json>& destination) {
        ImGui::BeginDisabled(source.empty());
        const bool pressed = actions.Button(label);
        ImGui::EndDisabled();
        if (pressed || editorUI::CtrlShortcut(key)) {
            StepHistory(entry, source, destination);
        }
    };
    historyButton("元に戻す (Ctrl+Z)", ImGuiKey_Z, entry.undoStack, entry.redoStack);
    historyButton("やり直す (Ctrl+Y)", ImGuiKey_Y, entry.redoStack, entry.undoStack);
    // 保存した時の内容へ戻す（これも1回の変更なので元に戻せる）
    ImGui::BeginDisabled(!entry.dirty);
    if (actions.Button("保存時の内容に戻す")) {
        entry.data = entry.saved;
        entry.pendingEdit = true;
    }
    ImGui::EndDisabled();
    // ファイルから読み直すと履歴も消えるので、未保存の変更がある時は確認する
    const char* const reloadLabel = "ファイルから読み直す";
    actions.Next(engine::editor::FlowRow::ButtonWidth(reloadLabel));
    if (entry.dirty ? editorUI::ConfirmButton(reloadLabel, "未保存の変更と履歴を捨てて読み直しますか？", "読み直す") : ImGui::Button(reloadLabel)) {
        LoadEntry(entry);
    }
    const bool live = reloadCallbacks_.count(entry.fileName) > 0;
    ImGui::TextColored(live ? kLiveColor : kNextBootColor, live ? "保存するとすぐ反映" : "保存すると次回起動時に反映");
    if (entry.dirty) {
        editorUI::DrawUnsavedMark();
    }
    if (!status_.empty()) {
        editorUI::TextDisabledWrapped("%s", status_.c_str());
    }
}

/** @brief 右側に選んだファイルの中身を描く */
void JsonConfigEditor::DrawFileContents(FileEntry& entry) {
    if (entry.missing) {
        DrawMissingFile(entry);
        return;
    }
    if (!entry.loaded) {
        LoadEntry(entry);
    }
    currentFile_ = entry.fileName;

    DrawFileToolbar(entry);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", "項目を探す（日本語の名前かキー）", filter_, sizeof(filter_));
    // 保存時から変えた数を添え、変えた項目だけに絞り込めるようにする
    const std::string changedOnlyLabel = "変えた項目だけ出す（" + std::to_string(CountChanges(entry.data, &entry.saved)) + " 件）###changedOnly";
    ImGui::Checkbox(changedOnlyLabel.c_str(), &showChangedOnly_);
    ImGui::SameLine();
    ImGui::TextDisabled("数値は左右にドラッグ（Shiftで速く Altで細かく）、ダブルクリックで直接入力");

    if (!entry.data.is_object()) {
        ImGui::TextDisabled("中身を読めませんでした（%s）", entry.path.c_str());
        return;
    }
    // ファイル先頭の説明は畳んで見せる
    const auto comment = entry.data.find("_comment");
    if (comment != entry.data.end() && comment->is_string() && ImGui::CollapsingHeader("このファイルの説明")) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", comment->get<std::string>().c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Separator();
    ImGui::BeginChild("##tree");
    rowIndex_ = 0;
    if (DrawValue(entry.data, "", "", entry.title, 0, &entry.saved)) {
        entry.dirty = true;
        entry.pendingEdit = true;
    }
    ImGui::EndChild();
    // ドラッグや文字入力は、離して操作が終わった時に1回分の履歴にする
    CommitPendingEdit(entry);
}

/** @brief JSONの1つの値を編集部品として描く */
bool JsonConfigEditor::DrawValue(nlohmann::json& value, const std::string& path, const std::string& key, const std::string& label, int depth,
    const nlohmann::json* saved) {
    if (!MatchesFilter(value, path, key)) {
        return false;
    }
    // 変えた項目だけ出す時は、保存時と同じ値（入れ子なら中身が全部同じ）を飛ばす
    if (showChangedOnly_ && depth > 0 && saved != nullptr && *saved == value) {
        return false;
    }
    bool changed = false;
    if (value.is_object()) {
        // 検索中と変えた項目だけ出す時は、畳まれていても中身が見えるように開く
        if (depth > 0 && (filter_[0] != '\0' || showChangedOnly_)) {
            ImGui::SetNextItemOpen(true);
        }
        // 直下はそのまま並べ、入れ子は色分けした畳める見出しにする
        const bool opened = depth == 0 || DrawSectionHeader(label, path, value, saved, depth);
        if (!opened) {
            return false;
        }
        // 見出し自身が検索語に当たったら中身はすべて出す
        const bool ownMatch = depth > 0 && filter_[0] != '\0' && OwnNameMatches(path, key);
        filterMatchedAncestors_ += ownMatch ? 1 : 0;
        for (auto it = value.begin(); it != value.end(); ++it) {
            // _commentなどの"_"で始まるキーは説明用なので編集対象にしない
            if (it.key().empty() || it.key()[0] == '_') {
                continue;
            }
            const std::string childPath = JoinPath(path, it.key());
            ImGui::PushID(it.key().c_str());
            changed |= DrawValue(it.value(), childPath, it.key(), LabelFor(childPath, it.key()), depth + 1, SavedChild(saved, it.key()));
            ImGui::PopID();
        }
        filterMatchedAncestors_ -= ownMatch ? 1 : 0;
        if (depth >= 2) {
            ImGui::TreePop();
        }
        return changed;
    }
    if (value.is_array()) {
        return DrawArray(value, path, key, label, depth, saved);
    }

    // 戻すボタンが押されたら保存時の値へ戻して続けて戻した値で部品を描く
    if (BeginRow(label, path, value, saved)) {
        value = *saved;
        changed = true;
    }
    if (value.is_boolean()) {
        // オン・オフが色で分かるよう、チェックの横に状態を書く
        bool flag = value.get<bool>();
        if (ImGui::Checkbox("##value", &flag)) {
            value = flag;
            changed = true;
        }
        ImGui::SameLine();
        ImGui::TextColored(flag ? kLiveColor : kNextBootColor, flag ? "オン" : "オフ");
    } else if (value.is_number()) {
        changed |= DrawNumber(value, path, key);
    } else if (value.is_string()) {
        changed |= DrawString(value, path, key);
    } else {
        ImGui::TextDisabled("(空)");
    }
    return changed;
}

/** @brief 数値を整数か小数のドラッグで編集する */
bool JsonConfigEditor::DrawNumber(nlohmann::json& value, const std::string& path, const std::string& key) {
    // 名前の表の型を優先して無ければJSONに書かれた形（小数点の有無）で決める
    const std::string type = TypeFor(path, key);
    const bool isInt = type == "int" || (type.empty() && value.is_number_integer());
    if (isInt) {
        int number = value.get<int>();
        if (editorUI::AutoDragInt("##value", &number)) {
            value = number;
            return true;
        }
        return false;
    }
    // 単位は数値の後ろに書く（%%は書式の中で %をそのまま出すための書き方）
    float number = value.get<float>();
    std::string unit = UnitFor(path, key);
    for (size_t at = unit.find('%'); at != std::string::npos; at = unit.find('%', at + 2)) {
        unit.insert(at, "%");
    }
    const std::string format = unit.empty() ? kNumberFormat : std::string(kNumberFormat) + " " + unit;
    // 範囲が決まっている値は、どのくらいの位置かが見えるスライダーにする
    float minValue = 0.0f;
    float maxValue = 0.0f;
    const bool changed = RangeFor(path, key, number, minValue, maxValue)
        ? ImGui::SliderFloat("##value", &number, minValue, maxValue, format.c_str())
        : editorUI::AutoDragFloat("##value", &number, 1, format.c_str());
    if (changed) {
        value = number;
    }
    return changed;
}

/** @brief 文字列を編集する（名前の表にchoicesがあればその候補、ファイルの場所なら素材フォルダから自動で集めた候補のプルダウンにする） */
bool JsonConfigEditor::DrawString(nlohmann::json& value, const std::string& path, const std::string& key) {
    std::string text = value.get<std::string>();
    // 決まった名前から選ぶ値（手応えの段など）は、書き間違えないよう候補から選ばせる
    const std::vector<std::string> choices = ChoicesFor(path, key);
    if (!choices.empty()) {
        bool changed = false;
        if (ImGui::BeginCombo("##value", text.c_str())) {
            for (const std::string& choice : choices) {
                if (ImGui::Selectable(choice.c_str(), choice == text)) {
                    value = choice;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }
    const std::string category = CategoryOf(text);
    if (LooksLikeAssetPath(text) && !category.empty()) {
        bool changed = false;
        if (ImGui::BeginCombo("##value", text.empty() ? kNoFileLabel : text.c_str(), ImGuiComboFlags_HeightLarge)) {
            editorUI::ComboFilterInput(assetFilter_, sizeof(assetFilter_));
            if (ImGui::Selectable(kNoFileLabel, text.empty())) {
                value = std::string();
                changed = true;
            }
            for (const std::string& candidate : assetsByCategory_[category]) {
                if (!editorUI::ContainsIgnoreCase(candidate, assetFilter_)) {
                    continue;
                }
                if (ImGui::Selectable(candidate.c_str(), candidate == text)) {
                    value = candidate;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }
    std::array<char, kTextInputCapacity> buffer {};
    text.copy(buffer.data(), buffer.size() - 1);
    if (ImGui::InputText("##value", buffer.data(), buffer.size())) {
        value = std::string(buffer.data());
        return true;
    }
    return false;
}

/** @brief 色・ベクトルの配列を1行で編集する（変えたか、どちらでもない配列なら何も返さない） */
std::optional<bool> JsonConfigEditor::DrawArrayAsRow(nlohmann::json& value, const std::string& path, const std::string& key, const std::string& label,
    const nlohmann::json* saved) {
    // 色・ベクトルは1行で編集する（戻すボタンが押されたら保存時の値に戻してから描く）
    const bool rowValue = IsColor(value, key, kColorSize) || IsNumberArray(value, kVector3Size);
    bool reverted = false;
    if (rowValue && BeginRow(label, path, value, saved)) {
        value = *saved;
        reverted = true;
    }
    if (IsColor(value, key, kColorSize)) {
        float color[kColorSize];
        for (size_t i = 0; i < kColorSize; ++i) {
            color[i] = value[i].get<float>();
        }
        if (ImGui::ColorEdit4("##value", color, kColorFlags)) {
            value = nlohmann::json::array({ color[0], color[1], color[2], color[3] });
            return true;
        }
        return reverted;
    }
    if (IsColor(value, key, kVector3Size)) {
        // 不透明度の無い色（光の色など）も色の見本で選べるようにする
        float color[kVector3Size];
        for (size_t i = 0; i < kVector3Size; ++i) {
            color[i] = value[i].get<float>();
        }
        if (ImGui::ColorEdit3("##value", color, kColorFlags)) {
            value = nlohmann::json::array({ color[0], color[1], color[2] });
            return true;
        }
        return reverted;
    }
    if (IsNumberArray(value, kVector3Size)) {
        float vector[kVector3Size];
        for (size_t i = 0; i < kVector3Size; ++i) {
            vector[i] = value[i].get<float>();
        }
        if (editorUI::AutoDragFloat("##value", vector, static_cast<int>(kVector3Size))) {
            value = nlohmann::json::array({ vector[0], vector[1], vector[2] });
            return true;
        }
        return reverted;
    }
    return std::nullopt;
}

/** @brief 配列のi番目の要素を編集する（変えたらtrue、消すボタンが押されたらremoveIndexに番号を入れる） */
bool JsonConfigEditor::DrawArrayElement(nlohmann::json& element, size_t i, const std::string& path, const std::string& key, int depth,
    const nlohmann::json* saved, bool filtering, int& removeIndex) {
    bool changed = false;
    if (element.is_object() || element.is_array()) {
        if (filtering) {
            ImGui::SetNextItemOpen(true);
        }
        // 要素の中身は配列の場所と同じ名前の表で引く（例: 各武器のdamageは"damage"）
        if (ImGui::TreeNode("##element", "%s", ElementCaption(element, i).c_str())) {
            for (auto it = element.begin(); element.is_object() && it != element.end(); ++it) {
                if (it.key().empty() || it.key()[0] == '_') {
                    continue;
                }
                ImGui::PushID(it.key().c_str());
                changed |= DrawValue(it.value(), JoinPath(path, it.key()), it.key(), LabelFor(JoinPath(path, it.key()), it.key()), depth + 2,
                    SavedChild(SavedElement(saved, i), it.key()));
                ImGui::PopID();
            }
            if (element.is_array()) {
                changed |= DrawArray(element, path, key, ElementCaption(element, i), depth + 2, SavedElement(saved, i));
            }
            if (ImGui::SmallButton("この要素を消す")) {
                removeIndex = static_cast<int>(i);
            }
            ImGui::TreePop();
        }
    } else {
        // 入力欄は右端まで伸びるので消すボタンは左に置く
        if (ImGui::SmallButton("x")) {
            removeIndex = static_cast<int>(i);
        }
        ImGui::SameLine();
        changed |= DrawValue(element, path, key, ElementCaption(element, i), depth + 1, SavedElement(saved, i));
    }
    return changed;
}

/** @brief 配列を編集する（3つの数値=ベクトル、色=カラーピッカー、それ以外は要素の一覧と追加・削除） */
bool JsonConfigEditor::DrawArray(nlohmann::json& value, const std::string& path, const std::string& key, const std::string& label, int depth,
    const nlohmann::json* saved) {
    if (const std::optional<bool> rowChanged = DrawArrayAsRow(value, path, key, label, saved)) {
        return *rowChanged;
    }

    const std::string caption = label + " (" + std::to_string(value.size()) + ")##" + path;
    // 検索中は畳まれていても中身が見えるように開く
    const bool filtering = filter_[0] != '\0';
    if (filtering) {
        ImGui::SetNextItemOpen(true);
    }
    const bool opened = depth <= 1 ? ImGui::CollapsingHeader(caption.c_str()) : ImGui::TreeNode(caption.c_str());
    if (!opened) {
        return false;
    }
    bool changed = false;
    int removeIndex = -1;
    int moveFrom = -1;
    int moveTo = -1;
    for (size_t i = 0; i < value.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        nlohmann::json& element = value[i];
        const int moveStep = editorUI::ListMoveButtons(static_cast<int>(i), static_cast<int>(value.size()));
        if (moveStep != 0) {
            moveFrom = static_cast<int>(i);
            moveTo = moveFrom + moveStep;
        }
        changed |= DrawArrayElement(element, i, path, key, depth, saved, filtering, removeIndex);
        ImGui::PopID();
    }
    if (removeIndex >= 0) {
        value.erase(static_cast<size_t>(removeIndex));
        changed = true;
    }
    if (moveFrom >= 0 && removeIndex < 0) {
        value[static_cast<size_t>(moveFrom)].swap(value[static_cast<size_t>(moveTo)]);
        changed = true;
    }
    // 追加は最後の要素を複製する（形をそろえたまま増やせる）
    if (!value.empty() && ImGui::SmallButton("最後の要素を複製して追加")) {
        value.push_back(value.back());
        changed = true;
    }
    if (depth > 1) {
        ImGui::TreePop();
    }
    return changed;
}

/** @brief 項目自身の名前かキーが検索語に当てはまるか */
bool JsonConfigEditor::OwnNameMatches(const std::string& path, const std::string& key) const {
    return editorUI::ContainsIgnoreCase(path, filter_) || editorUI::ContainsIgnoreCase(LabelFor(path, key), filter_);
}

/** @brief 検索語に当てはまる項目を含むか（入れ子の中も調べる） */
bool JsonConfigEditor::MatchesFilter(const nlohmann::json& value, const std::string& path, const std::string& key) const {
    if (filter_[0] == '\0' || filterMatchedAncestors_ > 0 || OwnNameMatches(path, key)) {
        return true;
    }
    if (value.is_object()) {
        for (auto it = value.begin(); it != value.end(); ++it) {
            if (MatchesFilter(it.value(), JoinPath(path, it.key()), it.key())) {
                return true;
            }
        }
    }
    if (value.is_array()) {
        for (const nlohmann::json& element : value) {
            if (element.is_object() && MatchesFilter(element, path, key)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace engine::graphics

#endif // USE_IMGUI
