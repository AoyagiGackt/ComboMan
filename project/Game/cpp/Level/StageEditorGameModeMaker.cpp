/**
 * @file StageEditorGameModeMaker.cpp
 * @brief ステージエディタで、今のゲームの型を写して新しい型を作る・直す欄
 * @note JSONを手で書かずにカメラ・道・奥行きの値をスライダーで決めて保存する
 */
#include "StageEditor.h"
#include "StageEditorGameModePanel.h"
#ifdef USE_IMGUI
#include "EditorFlowRow.h"
#include "EditorUI.h"
#include "EditorUiStyle.h"
#include "GameModeLibrary.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <imgui.h>
#include <string>

namespace engine::game {
namespace {
// スライダーの範囲（ワールド単位、速さはワールド単位/秒）
constexpr float kMinCameraDistance = 2.0f;
constexpr float kMaxCameraDistance = 40.0f;
constexpr float kMinCameraHeight = -5.0f;
constexpr float kMaxCameraHeight = 15.0f;
constexpr float kMaxLookAhead = 20.0f;
constexpr float kMinPathHalfSize = 1.0f;
constexpr float kMaxPathHalfWidth = 20.0f;
constexpr float kMaxPathHalfHeight = 15.0f;
constexpr float kMinDepthSpeed = 1.0f;
constexpr float kMaxDepthSpeed = 20.0f;
constexpr float kMaxDepthRange = 20.0f;
constexpr float kMaxEnemyDepthSpeed = 10.0f;
constexpr float kMinHitHalfDepth = 0.2f;
constexpr float kMaxHitHalfDepth = 5.0f;
constexpr float kDescriptionLines = 3.0f; ///< 説明の入力欄の高さ（行数）
constexpr const char* kCopySuffix = "_copy"; ///< 写した型のidに付ける名前
constexpr const char* kCopyNameSuffix = "（写し）"; ///< 写した型の名前に付ける文字

/** @brief カメラの部品の選び方の1行 */
struct CameraChoice {
    const char* type; ///< JSONに書く名前
    const char* label; ///< エディタに出す名前
};
constexpr CameraChoice kCameraChoices[] = {
    { "side", "横から映す" },
    { "behind", "後ろから映す" },
};

/** @brief 型のidに使える文字だけか（半角英数字と_、空は不可） */
bool IsValidModeId(const std::string& id) {
    return !id.empty() && std::all_of(id.begin(), id.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
    });
}

/** @brief 直前の部品にマウスが乗っていれば説明を出す */
void ShowHelp(const char* help) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        graphics::editorUI::TooltipWrapped("%s", help);
    }
}

/** @brief 幅いっぱいのスライダーを、上に名前を出して描く（狭いパネルでも名前が切れないように） */
bool WideSlider(const char* label, float* value, float minValue, float maxValue, const char* help) {
    ImGui::TextUnformatted(label);
    ImGui::SetNextItemWidth(-1.0f);
    const std::string id = std::string("##") + label;
    const bool changed = ImGui::SliderFloat(id.c_str(), value, minValue, maxValue, "%.1f");
    ShowHelp(help);
    return changed;
}

/** @brief 下書き中の型のカメラ種別と追従パラメータの入力欄を描画して値を更新する */
void RenderModeCameraSettings(GameModeDesc& draft) {
    // カメラ
    ImGui::SeparatorText("カメラ");
    for (const CameraChoice& choice : kCameraChoices) {
        if (ImGui::RadioButton(choice.label, draft.cameraType == choice.type)) {
            draft.cameraType = choice.type;
        }
        ImGui::SameLine();
    }
    ImGui::NewLine();
    if (draft.cameraType == "side") {
        ImGui::Checkbox("ステージの端でカメラを止める", &draft.useStageBoundsCamera);
        ShowHelp("今までの横スクロールと同じ映し方です、切ると下の距離や高さで映します");
    }
    const bool customCamera = !(draft.cameraType == "side" && draft.useStageBoundsCamera);
    ImGui::BeginDisabled(!customCamera);
    WideSlider("見る物からの距離", &draft.camera.distance, kMinCameraDistance, kMaxCameraDistance, "大きいほど引いて広く映します");
    WideSlider("カメラの高さ", &draft.camera.height, kMinCameraHeight, kMaxCameraHeight, "見る物よりどれだけ上から映すかです");
    WideSlider("見る点の高さ", &draft.camera.targetHeight, kMinCameraHeight, kMaxCameraHeight, "画面の真ん中に来る高さです");
    WideSlider("先を見る量", &draft.camera.lookAhead, 0.0f, kMaxLookAhead, "進む向きの少し先を真ん中にします、大きいほど前が広く見えます");
    ImGui::EndDisabled();
}

/** @brief 下書き中の型の自動進行と奥行き移動に関する入力欄を描画して値を更新する */
void RenderModePathAndDepthSettings(GameModeDesc& draft) {
    // 道に沿って自動で進むか
    ImGui::SeparatorText("自動で進む");
    ImGui::Checkbox("レベルの道に沿って自動で進む", &draft.path.follow);
    ShowHelp("このレベルのタブで引いた道の上を点の速さで画面が進みます");
    if (draft.path.follow) {
        WideSlider("横に離れてよい幅", &draft.path.playerHalfWidth, kMinPathHalfSize, kMaxPathHalfWidth, "道の上の今の位置からプレイヤーが前後に離れてよい幅です");
        WideSlider("上に離れてよい幅", &draft.path.playerHalfHeight, kMinPathHalfSize, kMaxPathHalfHeight, "道の上の今の位置からプレイヤーが上へ離れてよい幅です");
    }

    // 奥行きにも動くか
    ImGui::SeparatorText("奥行き");
    ImGui::Checkbox("奥行き方向にも動ける", &draft.player.depthMovement);
    ShowHelp("前後のキーで先へ進み左右のキーで奥行き方向へ動くようになります、後ろから映す時に向いています");
    if (draft.player.depthMovement) {
        WideSlider("奥行きへ動く速さ", &draft.player.depthSpeed, kMinDepthSpeed, kMaxDepthSpeed, "左右のキーで奥行き方向へ動く速さです");
        WideSlider("手前の端", &draft.player.depthMin, -kMaxDepthRange, 0.0f, "奥行きの動ける範囲の手前の端です、床の奥行きもここまで広げます");
        WideSlider("奥の端", &draft.player.depthMax, 0.0f, kMaxDepthRange, "奥行きの動ける範囲の奥の端です、床の奥行きもここまで広げます");
        WideSlider("当たる奥行きの幅", &draft.player.hitHalfDepth, kMinHitHalfDepth, kMaxHitHalfDepth, "これより奥行きが離れていると攻撃が当たりません");
        ImGui::Checkbox("敵も同じ奥行きへ寄ってくる", &draft.player.enemiesFollowDepth);
        if (draft.player.enemiesFollowDepth) {
            WideSlider("敵が寄ってくる速さ", &draft.player.enemyDepthSpeed, 0.0f, kMaxEnemyDepthSpeed, "大きいほど敵がすぐに同じ奥行きへ来ます");
        }
    }
}
} // namespace

/** @brief 今の型を写して新しい型を作る・直す欄 */
void StageEditorGameModePanel::RenderGameModeMaker(StageEditor& editor) {
    if (!ImGui::CollapsingHeader("新しい型を作る（今の型を写して直す）")) {
        return;
    }
    // まだ作り始めていなければ、今の型を写して始めるボタンだけを出す
    if (!editor.modeDraftOpen_) {
        RenderGameModeDraftStarter(editor);
        return;
    }

    const bool validId = RenderGameModeDraftMetadata(editor);
    RenderModeCameraSettings(editor.modeDraft_);
    RenderModePathAndDepthSettings(editor.modeDraft_);
    RenderGameModeDraftActions(editor, validId);
}

/** @brief 新しい型の下書きが未開始の時に案内文と開始ボタンを描画して押されたら現在の型を複製する */
void StageEditorGameModePanel::RenderGameModeDraftStarter(StageEditor& editor) {
    GameModeLibrary* library = GameModeLibrary::GetInstance();
    graphics::editorUI::TextDisabledWrapped("今のレベルの型を写してカメラ・道・奥行きの値をスライダーで直し新しい型として保存します、JSON を書く必要はありません");
    if (ImGui::Button("今の型を写して作り始める", ImVec2(-1.0f, 0.0f))) {
        editor.modeDraft_ = library->Find(editor.gameMode_);
        editor.modeDraft_.id += kCopySuffix;
        editor.modeDraft_.name += kCopyNameSuffix;
        strncpy_s(editor.modeDraftId_, editor.modeDraft_.id.c_str(), _TRUNCATE);
        strncpy_s(editor.modeDraftName_, editor.modeDraft_.name.c_str(), _TRUNCATE);
        strncpy_s(editor.modeDraftDescription_, editor.modeDraft_.description.c_str(), _TRUNCATE);
        editor.modeDraftOpen_ = true;
    }
}

/** @brief 新しい型の表示名と識別名と説明の入力欄を描画する、識別名が有効ならtrueを返す */
bool StageEditorGameModePanel::RenderGameModeDraftMetadata(StageEditor& editor) {
    GameModeLibrary* library = GameModeLibrary::GetInstance();
    // 名前と説明
    ImGui::TextUnformatted("型の名前（エディタに出る）");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##modeName", editor.modeDraftName_, sizeof(editor.modeDraftName_));
    ImGui::TextUnformatted("ファイルの名前（半角英数字と _）");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##modeId", editor.modeDraftId_, sizeof(editor.modeDraftId_));
    const std::string id = editor.modeDraftId_;
    const bool validId = IsValidModeId(id);
    if (!validId) {
        ImGui::TextColored(engine::editor::uiStyle::kWarningColor, "ファイルの名前は半角英数字と _ だけにしてください");
    } else if (library->Contains(id)) {
        ImGui::TextColored(engine::editor::uiStyle::kCautionColor, "同じ名前の型があります、保存すると上書きします");
    }
    ImGui::TextUnformatted("説明");
    ImGui::InputTextMultiline("##modeDescription", editor.modeDraftDescription_, sizeof(editor.modeDraftDescription_),
        ImVec2(-1.0f, ImGui::GetTextLineHeight() * kDescriptionLines), ImGuiInputTextFlags_WordWrap);
    return validId;
}

/** @brief 下書きの型を保存して適用するボタンと中止ボタンを描画して結果をステータスへ反映する */
void StageEditorGameModePanel::RenderGameModeDraftActions(StageEditor& editor, bool validId) {
    GameModeLibrary* library = GameModeLibrary::GetInstance();
    // 保存してこのレベルに使う・やめる（入りきる分だけ横に並べる）
    ImGui::Separator();
    engine::editor::FlowRow row;
    ImGui::BeginDisabled(!validId || editor.modeDraftName_[0] == '\0');
    if (row.Button("保存してこのレベルに使う")) {
        const std::string id = editor.modeDraftId_;
        editor.modeDraft_.id = id;
        editor.modeDraft_.name = editor.modeDraftName_;
        editor.modeDraft_.description = editor.modeDraftDescription_;
        if (library->Save(editor.modeDraft_)) {
            editor.RecordUndoSnapshotNow();
            editor.gameMode_ = id == GameModeLibrary::kDefaultId ? std::string() : id;
            editor.statusMessage_ = "型を保存してこのレベルに使いました: " + editor.modeDraft_.name;
            editor.modeDraftOpen_ = false;
        } else {
            editor.statusMessage_ = "型を保存できませんでした";
        }
        editor.statusTimer_ = StageEditor::kStatusLongSeconds;
    }
    ImGui::EndDisabled();
    if (row.Button("やめる")) {
        editor.modeDraftOpen_ = false;
    }
}

} // namespace engine::game
#endif
