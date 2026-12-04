/**
 * @file StageEditorEventPanels.cpp
 * @brief 発生条件と配置物のイベント接続を編集するパネル
 */
#include "StageEditor.h"
#include "StageEditorEventPanel.h"
#ifdef USE_IMGUI
#include "Camera.h"
#include "DiagnosticsDraw.h"
#include "EditorUI.h"
#include "EnemyEntity.h"
#include "GameFlags.h"
#include "KnightEnemy.h"
#include "StageEditorPanels.h"
#include "SceneManager.h"
#include "StageEditorPrefabService.h"
#include "StageEditorUiStyle.h"
#include "WinApp.h"
#include <algorithm>
#include <cfloat>
#include <iterator>
#include <imgui.h>
#endif
using namespace engine::graphics;

#ifdef USE_IMGUI

namespace engine::game {
namespace {
namespace editorUi = engine::game::stageEditorUiStyle;

constexpr float kMaxEventDelaySeconds = 30.0f;
} // namespace

/** @brief トリガーと配置対象を選ぶだけでイベント接続を構築する */
void StageEditorEventPanel::Render(StageEditor& editor) {
    // 補助パネル領域のタブとして出す（選ばれていない間は中身を作らない）
    if (!ImGui::BeginTabItem("イベント", &editor.showNoCodeEventPanel_)) {
        return;
    }
    ImGui::TextWrapped("条件が成立したとき敵・扉・カメラなどへ動作を伝える設定です、上から条件、対象、動作の順に選びます");
    ImGui::TextDisabled("例  部屋へ入る  0秒後  敵を出現させる");
    // 上から順に テンプレート生成→発生条件→動作対象→動作→接続→接続一覧 を並べる
    RenderEventTemplateButtons(editor);
    RenderEventSourceSelector(editor);
    RenderEventTargetSelector(editor);
    RenderEventActionSettings(editor);
    RenderEventConnectButton(editor);
    RenderEventConnectionList(editor);
    ImGui::EndTabItem();
}

/** @brief 戦闘部屋・扉・壊せる壁などの部品テンプレートを画面中央に生成するボタン群 */
void StageEditorEventPanel::RenderEventTemplateButtons(StageEditor& editor) {
    // 戦闘部屋は一番よく使うので折りたたみの外に置く
    if (ImGui::Button("戦闘部屋テンプレートを生成", ImVec2(-1.0f, 0.0f))) {
        editor.RecordUndoSnapshotNow();
        editor.AppendGeneratedContent(StageEditorContentFactory::CreateBattleRoom(editor.ViewCenterOnGround(), editor.nextSerial_));
        editor.statusMessage_ = "戦闘部屋テンプレートを生成しました";
        editor.statusTimer_ = StageEditor::kStatusNormalSeconds;
    }
    if (!ImGui::CollapsingHeader("部品テンプレート（画面中央に生成）")) {
        return;
    }
    constexpr float kTemplateStatusSeconds = 3.0f;
    constexpr int kPickupRowCount = 3;
    constexpr float kPickupRowSpacing = 1.5f;

    // スライド扉: 入力した条件フラグが立つと開く
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##doorCondition", "開く条件のフラグ名（condition_xxx）", editor.templateDoorCondition_, sizeof(editor.templateDoorCondition_));
    if (ImGui::Button("スライド扉", ImVec2(-1.0f, 0.0f))) {
        editor.RecordUndoSnapshotNow();
        editor.AppendGeneratedContent(StageEditorContentFactory::CreateSlidingDoor(editor.ViewCenterOnGround(), editor.templateDoorCondition_, editor.nextSerial_));
        editor.statusMessage_ = "スライド扉を生成しました（条件フラグが立つとせり上がって消えます）";
        editor.statusTimer_ = kTemplateStatusSeconds;
    }

    // 壊せる壁: どの武器でも壊せて、壊すと敵を巻き込みながら吹き飛ぶ
    if (ImGui::Button("壊せる壁", ImVec2(-1.0f, 0.0f))) {
        editor.RecordUndoSnapshotNow();
        editor.AppendGeneratedContent(StageEditorContentFactory::CreateBreakableWall(editor.ViewCenterOnGround(), editor.nextSerial_));
        editor.statusMessage_ = "壊せる壁を生成しました（どの武器でも壊せます）";
        editor.statusTimer_ = kTemplateStatusSeconds;
    }

    // 区画トリガー＋案内文: 範囲に入ると入力した案内文を出す
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##guideText", "案内文", editor.templateGuideText_, sizeof(editor.templateGuideText_));
    if (ImGui::Button("区画トリガー＋案内文", ImVec2(-1.0f, 0.0f))) {
        editor.RecordUndoSnapshotNow();
        editor.AppendGeneratedContent(StageEditorContentFactory::CreateZoneGuide(editor.ViewCenterOnGround(), editor.templateGuideText_, editor.nextSerial_));
        editor.statusMessage_ = "区画トリガーと案内文を生成しました（前の案内はグラフのSetObjectEnabledで消せます）";
        editor.statusTimer_ = kTemplateStatusSeconds;
    }

    // 収集物を等間隔に並べる
    if (ImGui::Button("収集物を3つ並べる", ImVec2(-1.0f, 0.0f))) {
        editor.RecordUndoSnapshotNow();
        editor.AppendGeneratedContent(StageEditorContentFactory::CreatePickupRow(editor.ViewCenterOnGround(), kPickupRowCount, kPickupRowSpacing, editor.nextSerial_));
        editor.statusMessage_ = "収集物を生成しました";
        editor.statusTimer_ = kTemplateStatusSeconds;
    }
}

/** @brief イベントの発生条件（トリガー/イベント条件）を選ぶ欄 */
void StageEditorEventPanel::RenderEventSourceSelector(StageEditor& editor) {
    // 発生条件の番号は トリガー → イベント条件の配置物 の順に通し番号で持っている
    const int triggerCount = static_cast<int>(editor.triggers_.size());
    const char* sourcePreview = "イベントトリガーを選択";
    const int sourceIndex = editor.eventConnection_.GetSourceIndex();
    if (sourceIndex >= 0 && sourceIndex < triggerCount) {
        sourcePreview = editor.triggers_[sourceIndex].GetDesc().name.c_str();
    } else if (sourceIndex >= triggerCount) {
        const int objectIndex = sourceIndex - triggerCount;
        if (objectIndex >= 0 && objectIndex < static_cast<int>(editor.objects_.size())
            && editor.objects_[objectIndex].desc.kind == objectKindName::kEventCondition) {
            sourcePreview = editor.objects_[objectIndex].desc.name.c_str();
        }
    }
    if (ImGui::BeginCombo("発生条件", sourcePreview)) {
        // トリガーを先に並べる
        for (int i = 0; i < triggerCount; ++i) {
            const TriggerDesc& trigger = editor.triggers_[i].GetDesc();
            if (ImGui::Selectable(trigger.name.c_str(), editor.eventConnection_.GetSourceIndex() == i)) {
                editor.eventConnection_.SetSourceIndex(i);
            }
        }
        // 続けてイベント条件の配置物を、条件の種類つきで並べる
        for (int i = 0; i < static_cast<int>(editor.objects_.size()); ++i) {
            if (editor.objects_[i].desc.kind != objectKindName::kEventCondition) {
                continue;
            }
            std::string label = editor.objects_[i].desc.name + "  [" + editor.objects_[i].desc.conditionType + "]";
            const int encodedIndex = triggerCount + i;
            if (ImGui::Selectable(label.c_str(), editor.eventConnection_.GetSourceIndex() == encodedIndex)) {
                editor.eventConnection_.SetSourceIndex(encodedIndex);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    // 3Dビューでトリガー/イベント条件を選択中なら、それをそのまま発生条件に使えるようにする
    const int selectedSourceIndex = StageEditor::SelectionKindOf(editor.selKind_).EventSourceIndex(editor, editor.selIndex_);
    ImGui::BeginDisabled(selectedSourceIndex < 0);
    if (ImGui::SmallButton("選択中を使う##sourceUseSelection")) {
        editor.eventConnection_.SetSourceIndex(selectedSourceIndex);
    }
    ImGui::EndDisabled();
    editorUI::HelpMarker("いつ動かすかを選択します、進入トリガーはプレイヤーが範囲へ入った時全滅条件は指定グループの敵が全員倒れた時に成立します、3Dビューでトリガー/条件を選択中なら「選択中を使う」で反映できます");
}

/** @brief イベントの動作対象（出現地点・ギミック・カメラ）を選ぶ欄 */
void StageEditorEventPanel::RenderEventTargetSelector(StageEditor& editor) {
    const char* targetPreview = "動作対象を選択";
    if (editor.eventConnection_.GetTargetIndex() >= 0 && editor.eventConnection_.GetTargetIndex() < static_cast<int>(editor.objects_.size())) {
        targetPreview = editor.objects_[editor.eventConnection_.GetTargetIndex()].desc.name.c_str();
    }
    // 動作対象になれる配置物だけを種類つきで並べる
    if (ImGui::BeginCombo("動作対象", targetPreview)) {
        for (int i = 0; i < static_cast<int>(editor.objects_.size()); ++i) {
            if (!StageEditorEventConnection::SupportsTarget(editor.objects_[i].desc)) {
                continue;
            }
            const ObjectDesc& object = editor.objects_[i].desc;
            std::string label = object.name + "  [" + object.kind + "]";
            if (ImGui::Selectable(label.c_str(), editor.eventConnection_.GetTargetIndex() == i)) {
                editor.eventConnection_.SetTargetIndex(i);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    // 3Dビューで動作対象になれる配置物を選択中なら、それをそのまま動作対象に使えるようにする
    const bool hasValidSelection = editor.selKind_ == StageEditor::SelKind::kObject && editor.selIndex_ >= 0
        && editor.selIndex_ < static_cast<int>(editor.objects_.size())
        && StageEditorEventConnection::SupportsTarget(editor.objects_[editor.selIndex_].desc);
    ImGui::BeginDisabled(!hasValidSelection);
    if (ImGui::SmallButton("選択中を使う##targetUseSelection")) {
        editor.eventConnection_.SetTargetIndex(editor.selIndex_);
    }
    ImGui::EndDisabled();
    editorUI::HelpMarker("何を動かすかを選択します、敵の出現地点、扉などのギミック、演出用カメラを対象にできます、3Dビューで対象を選択中なら「選択中を使う」で反映できます");
}

/** @brief 実行する動作と遅延秒数の欄 */
void StageEditorEventPanel::RenderEventActionSettings(StageEditor& editor) {
    // 動作の並びは StageEditorEventConnection::Action の値の順
    const char* actions[] = { "対象を有効化", "対象を無効化" };
    int actionIndex = static_cast<int>(editor.eventConnection_.GetAction());
    if (ImGui::Combo("実行する動作", &actionIndex, actions, static_cast<int>(std::size(actions)))) {
        editor.eventConnection_.SetAction(static_cast<StageEditorEventConnection::Action>(actionIndex));
    }
    editorUI::HelpMarker("有効化は対象を出現または動作させます、無効化は対象を消す、または停止する用途に使います");
    float delaySeconds = editor.eventConnection_.GetDelaySeconds();
    if (ImGui::DragFloat("実行までの遅延 秒", &delaySeconds, editorUi::kDragStepSeconds, 0.0f, kMaxEventDelaySeconds, "%.1f")) {
        editor.eventConnection_.SetDelaySeconds(delaySeconds);
    }
    editorUI::HelpMarker("条件成立から動作開始まで待つ秒数です、0なら即座に実行します");
}

/** @brief 選んだ発生条件と動作対象を接続するボタン */
void StageEditorEventPanel::RenderEventConnectButton(StageEditor& editor) {
    // 発生条件と動作対象の両方がそろうまでボタンを押せなくする
    ObjectDesc* selectedTarget = editor.eventConnection_.GetTargetIndex() >= 0
            && editor.eventConnection_.GetTargetIndex() < static_cast<int>(editor.objects_.size())
        ? &editor.objects_[editor.eventConnection_.GetTargetIndex()].desc
        : nullptr;
    const bool canConnect = editor.eventConnection_.CanConnect(static_cast<int>(editor.objects_.size()), selectedTarget);
    ImGui::BeginDisabled(!canConnect);
    if (ImGui::Button("接続する", ImVec2(-1.0f, 0.0f))) {
        editor.RecordUndoSnapshotNow();
        std::string sourceName;
        if (editor.eventConnection_.GetSourceIndex() < static_cast<int>(editor.triggers_.size())) {
            // トリガーは設定をコピーして書き換え、トリガー本体へ戻す
            TriggerVolume& volume = editor.triggers_[editor.eventConnection_.GetSourceIndex()];
            TriggerDesc trigger = volume.GetDesc();
            sourceName = editor.eventConnection_.Connect(trigger, *selectedTarget);
            volume.SetDesc(trigger);
        } else {
            // イベント条件は配置物の設定を直接書き換える
            const int conditionIndex = editor.eventConnection_.GetSourceIndex() - static_cast<int>(editor.triggers_.size());
            if (conditionIndex >= 0 && conditionIndex < static_cast<int>(editor.objects_.size())) {
                sourceName = editor.eventConnection_.Connect(editor.objects_[conditionIndex].desc, *selectedTarget);
            }
        }
        editor.statusMessage_ = sourceName + " から " + selectedTarget->name + " へ接続しました";
        editor.statusTimer_ = StageEditor::kStatusShortSeconds;
    }
    ImGui::EndDisabled();
}

/** @brief 指定フラグで動く動作対象の配置物番号を集める */
std::vector<int> StageEditorEventPanel::CollectEventTargets(const StageEditor& editor, const std::string& flag) {
    std::vector<int> targetIndices;
    for (int objectIndex = 0; objectIndex < static_cast<int>(editor.objects_.size()); ++objectIndex) {
        const ObjectDesc& target = editor.objects_[objectIndex].desc;
        if (StageEditorEventConnection::SupportsTarget(target) && target.activationFlag == flag) {
            targetIndices.push_back(objectIndex);
        }
    }
    return targetIndices;
}

/** @brief 現在の接続を発生条件ごとに一覧表示し、解除ボタンを出す */
void StageEditorEventPanel::RenderEventConnectionList(StageEditor& editor) {
    ImGui::SeparatorText("現在の接続");
    // 解除は一覧を描き終えてから行う（描画中に配置物の設定を書き換えないため）
    int disconnectIndex = -1;
    // 接続先1件を、遅延秒・有効化か無効化か・対象名の1行で出す
    auto renderConnectionTarget = [&](int objectIndex) {
        const ObjectDesc& target = editor.objects_[objectIndex].desc;
        // 同じラベルの解除ボタンが並ぶので配置物の番号で区別する
        ImGui::PushID(objectIndex);
        ImGui::Bullet();
        ImGui::SameLine();
        ImGui::TextWrapped("%.1f秒 -> %s -> %s", target.activationDelay,
            target.activeWhenFlag ? "有効化" : "無効化", target.name.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("解除")) {
            disconnectIndex = objectIndex;
        }
        ImGui::PopID();
    };

    // 1つの発生条件から複数へ繋げているケースが一目で分かるよう、対象ごとではなく発生条件ごとにまとめて表示する
    for (const auto& triggerEntry : editor.triggers_) {
        const TriggerDesc& trigger = triggerEntry.GetDesc();
        // このトリガーのフラグで動く配置物を集める（1件も無ければ見出しも出さない）
        const std::vector<int> targetIndices = CollectEventTargets(editor, trigger.flag);
        if (targetIndices.empty()) {
            continue;
        }
        // 見出しにトリガー名と接続数を出し、その下に接続先を並べる
        ImGui::TextColored(editorUi::kHeadingColor, "%s (%d件)", trigger.name.c_str(),
            static_cast<int>(targetIndices.size()));
        for (int objectIndex : targetIndices) {
            renderConnectionTarget(objectIndex);
        }
    }
    // イベント条件の配置物も同じく条件ごとにまとめる（見出しに条件の種類も出す）
    for (const auto& conditionEntry : editor.objects_) {
        if (conditionEntry.desc.kind != objectKindName::kEventCondition) {
            continue;
        }
        const std::vector<int> targetIndices = CollectEventTargets(editor, ConditionFlagName(conditionEntry.desc.name));
        if (targetIndices.empty()) {
            continue;
        }
        ImGui::TextColored(editorUi::kHeadingColor, "%s [%s] (%d件)",
            conditionEntry.desc.name.c_str(), conditionEntry.desc.conditionType.c_str(),
            static_cast<int>(targetIndices.size()));
        for (int objectIndex : targetIndices) {
            renderConnectionTarget(objectIndex);
        }
    }
    // トリガー/条件が削除された等で接続元が見つからないものは最後にまとめて警告表示する
    for (int objectIndex = 0; objectIndex < static_cast<int>(editor.objects_.size()); ++objectIndex) {
        const ObjectDesc& target = editor.objects_[objectIndex].desc;
        // 接続先になれない種類と、どこにも繋がっていない配置物は対象外
        if (!StageEditorEventConnection::SupportsTarget(target) || target.activationFlag.empty()) {
            continue;
        }
        // フラグを立てる元が見つかれば正常な接続なので飛ばす
        Vector3 sourcePosition = { };
        if (editor.FindEventSourcePosition(target.activationFlag, sourcePosition)) {
            continue;
        }
        ImGui::PushID(objectIndex);
        ImGui::TextColored(editorUi::kMissingSourceColor, "接続元なし -> %s", target.name.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("解除")) {
            disconnectIndex = objectIndex;
        }
        ImGui::PopID();
    }
    // 押された解除をまとめて反映する（元に戻せるよう先に履歴を取る）
    if (disconnectIndex >= 0) {
        editor.RecordUndoSnapshotNow();
        editor.eventConnection_.Disconnect(editor.objects_[disconnectIndex].desc);
    }
}

} // namespace engine::game

#endif
