/**
 * @file ComboMotionEditor.cpp
 * @brief ComboMotionEditorの段の選択、時間軸、ボーン一覧、キー編集、保存操作のパネルを実装するファイル
 */
#include "ComboMotionEditor.h"
#include "ComboMotion.h"
#include "GameConstants.h"
#include "Input.h"
#include "MeleeCombo.h"
#include "Player.h"
#include "Skeleton.h"
#include "Weapon.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>
#ifdef USE_IMGUI
#include "EditorHub.h"
#include "StringUtility.h"
#include "EditorUI.h"
#include "EditorFlowRow.h"
#include <imgui.h>
#endif

namespace engine::game {
namespace {
#ifdef USE_IMGUI
namespace editorUI = engine::graphics::editorUI;

/** @brief 直前の部品にマウスが乗っていれば、説明を折り返して出す */
void ShowItemHelp(const char* help) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        editorUI::TooltipWrapped("%s", help);
    }
}
constexpr ImVec2 kInitialWindowSize = { 460.0f, 680.0f }; // 初めて開いた時のウィンドウの大きさ
#endif
// リグの軸に合わない場合は各成分の符号をここで調整する
constexpr float kMirrorKeep = 1.0f; // 成分の符号を保つ
constexpr float kMirrorInvert = -1.0f; // 成分の符号を反転する
constexpr std::array<float, 3> kMirrorSigns = { kMirrorKeep, kMirrorInvert, kMirrorInvert }; // X、Y、Zの符号

/** @brief 左右の接尾辞を入れ替えたボーン名を返す */
std::string MirrorBoneName(const std::string& bone) {
    std::string result = bone;
    if (result.ends_with(".R")) {
        result.back() = 'L';
    } else if (result.ends_with(".L")) {
        result.back() = 'R';
    }
    return result;
}

/** @brief 回転角度の各成分を左右反転する */
Vector3 MirrorAngle(const Vector3& angle) {
    return { angle.x * kMirrorSigns[0], angle.y * kMirrorSigns[1], angle.z * kMirrorSigns[2] };
}

constexpr float kTimeKeyStep = 0.01f; // 左右キーで時刻を送る量
constexpr float kKeyGrabPixels = 7.0f; // 時間軸のキーを掴める距離（ピクセル）
constexpr float kKeyScrubSnapPixels = 6.0f; // スクラブ中にキーへ吸着する距離（ピクセル）

constexpr float kKeySnap = 0.01f; // この時刻差以内のキーは同じキーとして扱う
constexpr float kAngleDragSpeed = 0.5f; // 角度ドラッグの感度（度/ピクセル）
constexpr float kMaxAngle = 180.0f; // 角度入力の上限（度）
constexpr float kMinPlaySpeed = 0.05f;
constexpr float kMaxPlaySpeed = 2.0f;
constexpr float kPlaySpeedWidthRatio = 0.5f; // 再生の速さスライダーを行の何割の幅にするか
constexpr size_t kKeyLabelSize = 96; // キー一覧の1行の文字数上限
constexpr Vector4 kStatsOkColor = { 0.5f, 1.0f, 0.5f, 1.0f }; // 全トラックが掛かっている
constexpr Vector4 kStatsWarnColor = { 1.0f, 0.6f, 0.2f, 1.0f }; // 掛かっていないトラックがある

/** @brief 段の一覧の1行（表示名と段の定義） */
struct StepEntry {
    std::string label;
    const MeleeAttackDef* attack;
};

/** @brief 今の武器で編集できる段（地上・空中・打ち上げ・固有技の連撃）を並べる */
std::vector<StepEntry> CollectSteps(WeaponType weaponType) {
    std::vector<StepEntry> steps;
    const MeleeComboSet& set = GetMeleeComboSet(weaponType);
    for (int i = 0; i < set.ground.count; ++i) {
        steps.push_back({ "地上 " + std::to_string(i + 1), &set.ground[i] });
    }
    for (int i = 0; i < set.air.count; ++i) {
        steps.push_back({ "空中 " + std::to_string(i + 1), &set.air[i] });
    }
    if (set.launcher != nullptr) {
        steps.push_back({ "打ち上げ", set.launcher });
    }
    const ComboArray<MeleeAttackDef>& skill = GetSkillSequence(weaponType);
    for (int i = 0; i < skill.count; ++i) {
        steps.push_back({ "固有技 " + std::to_string(i + 1), &skill[i] });
    }
    return steps;
}

/** @brief 武器の種類と技のIDから技の定義を探す（無ければnullptr） */
const MeleeAttackDef* FindAttack(WeaponType weaponType, const std::string& id) {
    for (const StepEntry& step : CollectSteps(weaponType)) {
        if (id == step.attack->id) {
            return step.attack;
        }
    }
    return nullptr;
}

/** @brief 段の全ボーンのキーが同じかを調べる */
bool SameClip(const MotionClip& a, const MotionClip& b) {
    const auto samePosKey = [](const MotionPosKey& x, const MotionPosKey& y) {
        return x.time == y.time && x.offset.x == y.offset.x && x.offset.y == y.offset.y && x.offset.z == y.offset.z;
    };
    const auto sameKey = [](const MotionKey& x, const MotionKey& y) {
        return x.time == y.time && x.eulerDeg.x == y.eulerDeg.x && x.eulerDeg.y == y.eulerDeg.y && x.eulerDeg.z == y.eulerDeg.z;
    };
    return std::ranges::equal(a.tracks, b.tracks, [&](const MotionTrack& x, const MotionTrack& y) {
        return x.bone == y.bone && std::ranges::equal(x.keys, y.keys, sameKey)
            && std::ranges::equal(x.posKeys, y.posKeys, samePosKey);
    });
}

/** @brief 指の骨か（一覧が長くなりすぎるので既定では隠す） */
bool IsFingerBone(const std::string& name) {
    return name.find("Finger") != std::string::npos || name.find("Thumb") != std::string::npos
        || name.find("finger") != std::string::npos || name.find("thumb") != std::string::npos;
}

} // namespace

#ifdef USE_IMGUI
/** @brief パネルの中身を描いて編集する（選ばれている段を返す） */
const MeleeAttackDef* ComboMotionEditor::DrawPanelContents(Player& player, WeaponType weaponType) {
    ComboMotionLibrary* library = ComboMotionLibrary::GetInstance();
    HandlePlaybackKeys();
    ImGui::Checkbox("プレビュー（ゲームを止める）", &previewing_);
    ShowItemHelp("ゲームを止めて選んだ段の動きだけを繰り返し見せます");
    ImGui::SameLine();
    bool enabled = library->IsEnabled();
    if (ImGui::Checkbox("加算モーションを掛ける", &enabled)) {
        library->SetEnabled(enabled);
    }
    ShowItemHelp("作った動きを元の技の動きに足します、切ると元の動きだけになり見比べられます");
    editorUI::TextDisabledWrapped("武器はQ/Eで切り替え、角度を動かすと今の時刻にキーが打たれます");
    editorUI::TextDisabledWrapped("Space: 再生/停止  左右キー: 時刻送り  時間軸の黄色いキーはドラッグで移動");
    // 長い一覧に隠れないよう保存は上に置く
    editorUI::TextDisabledWrapped("Ctrl+C/V: 姿勢コピー/貼り付け  Ctrl+Z/Y: 元に戻す/やり直す  ,/.: 前後のキー");
    DrawFileControls();

    // 掛かり具合の確認（データが読めていない・ボーン名が合わない時はここが0になる）
    int trackCount = 0;
    int appliedCount = 0;
    player.GetMotionLayerStats(trackCount, appliedCount);
    const MeleeAttackDef* playing = player.GetActiveMeleeAttack();
    const Vector4 statsColor = (trackCount > 0 && appliedCount == trackCount) ? kStatsOkColor : kStatsWarnColor;
    ImGui::TextColored({ statsColor.x, statsColor.y, statsColor.z, statsColor.w },
        "リグ %s / 段 %s / トラック %d / 掛かったボーン %d",
        player.GetMotionRigId(), playing != nullptr ? playing->id : "(攻撃していない)", trackCount, appliedCount);

    // 段を選び、その段のクリップを時間軸・ボーン一覧・キー編集で編集する（最後に保存・読み直し）
    const MeleeAttackDef* attack = DrawStepList(weaponType);
    if (attack != nullptr) {
        library->EditClip(player.GetMotionRigId(), attack->id, [&](MotionClip& clip) {
            const MotionClip* before = library->Find(player.GetMotionRigId(), attack->id);
            DrawClipHistoryControls(clip);
            DrawMotionControls(clip);
            DrawTimeline(*attack, clip);
            DrawBoneList(player, clip);
            DrawKeyEditor(clip);
            // 履歴で保存時の動きに戻った段は未保存の件数から外す
            if (before && !SameClip(*before, clip)) {
                const auto key = std::make_pair(std::string(player.GetMotionRigId()), selectedAttackId_);
                const auto base = unsavedBases_.try_emplace(key, *before).first;
                if (SameClip(base->second, clip)) {
                    unsavedBases_.erase(base);
                }
            }
        });
    }
    return attack;
}
#endif

/** @brief F7で開閉して開いていればパネルを描いてプレビューを進める（Updateフェーズから呼ぶこと） */
bool ComboMotionEditor::Update(Input* input, Player& player, WeaponType weaponType) {
#ifdef USE_IMGUI
    // F7か、F8のエディタ一覧のボタンでエディタの表示を切り替える
    const bool hubToggle = editor::EditorHub::GetInstance()->Offer("motion", "モーションエディタ", "F7",
        "武器の技ごとに体の動きを時間の流れに沿って直します", open_);
    if ((input != nullptr && input->TriggerKey(DIK_F7)) || hubToggle) {
        open_ = !open_;
    }

    const MeleeAttackDef* attack = open_ ? FindAttack(weaponType, selectedAttackId_) : nullptr;
    // 武器を持ち替えて選んでいた段が無くなったら、その武器の最初の段を選び直す
    // （段が無いままだとプレビューが切れて、止めていたゲームが勝手に動き出すため）
    if (open_ && attack == nullptr) {
        const std::vector<StepEntry> steps = CollectSteps(weaponType);
        if (!steps.empty()) {
            attack = steps.front().attack;
            selectedAttackId_ = attack->id;
            time_ = 0.0f;
        }
    }
    // プレビュー・加算モーションの切り替えと、掛かり具合の表示
    if (open_) {
        ImGui::SetNextWindowSize(kInitialWindowSize, ImGuiCond_FirstUseEver);
        if (ImGui::Begin("モーションエディタ (F7)", &open_)) {
            attack = DrawPanelContents(player, weaponType);
        }
        ImGui::End();
    }

    // 自動再生は段の実際の長さに合わせて進める
    if (playing_ && attack != nullptr && attack->duration > 0.0f) {
        time_ += gameConstants::kFrameDeltaTime * playSpeed_ / attack->duration;
        if (time_ > 1.0f) {
            time_ = 0.0f;
        }
    }

    // プレビュー中は選んだ段の姿勢をその時刻で止めて見せ、ゲームを止めるよう呼び出し側へ伝える
    const bool previewNow = open_ && previewing_ && attack != nullptr;
    if (previewNow) {
        player.PreviewMeleePose(attack, time_);
        wasPreviewing_ = true;
        return true;
    }
    // プレビューをやめた最初のフレームだけ、止めていた姿勢を元に戻す
    if (wasPreviewing_) {
        player.EndMeleePreview();
        wasPreviewing_ = false;
    }
    return false;
#else
    (void)input;
    (void)player;
    (void)weaponType;
    return false;
#endif
}

/** @brief 開いていれば閉じてプレビューを終える（シーン終了時に呼ぶ） */
void ComboMotionEditor::Close(Player& player) {
    open_ = false;
    playing_ = false;
    if (wasPreviewing_) {
        player.EndMeleePreview();
        wasPreviewing_ = false;
    }
}

/** @brief 段の一覧を描き、選ばれている段を返す（無ければnullptr） */
const MeleeAttackDef* ComboMotionEditor::DrawStepList(WeaponType weaponType) {
    const MeleeAttackDef* selected = nullptr;
#ifdef USE_IMGUI
    constexpr float kStepListHeight = 120.0f;
    ImGui::SeparatorText("段");
    if (ImGui::BeginListBox("##steps", { -FLT_MIN, kStepListHeight })) {
        for (const StepEntry& step : CollectSteps(weaponType)) {
            const bool isSelected = (selectedAttackId_ == step.attack->id);
            const std::string caption = step.label + " : " + step.attack->id;
            if (ImGui::Selectable(caption.c_str(), isSelected)) {
                selectedAttackId_ = step.attack->id;
                time_ = 0.0f;
            }
            if (selectedAttackId_ == step.attack->id) {
                selected = step.attack;
                selectedStepLabel_ = StringUtility::ConvertString(WeaponTypeLabel(weaponType)) + "の" + step.label;
            }
        }
        ImGui::EndListBox();
    }
#else
    (void)weaponType;
#endif
    return selected;
}

/** @brief 今の段の編集履歴を返す */
EditorHistory<MotionClip>& ComboMotionEditor::CurrentHistory() {
    return histories_[selectedAttackId_];
}

/** @brief 元に戻す・やり直すのボタンとショートカットを処理する */
void ComboMotionEditor::DrawClipHistoryControls(MotionClip& clip) {
#ifdef USE_IMGUI
    EditorHistory<MotionClip>& history = CurrentHistory();
    // 履歴の前後へ移す処理（ドラッグの途中は順番が崩れるので受け付けない）
    const auto apply = [&](std::optional<MotionClip> snapshot) {
        if (snapshot) {
            clip = std::move(*snapshot);
            draggedKey_ = kNoDraggedKey;
        }
    };
    const bool canStep = !history.IsCapturing();
    engine::editor::FlowRow controls;
    ImGui::BeginDisabled(!history.CanUndo() || !canStep);
    const bool undoPressed = controls.Button("元に戻す (Ctrl+Z)");
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!history.CanRedo() || !canStep);
    const bool redoPressed = controls.Button("やり直す (Ctrl+Y)");
    ImGui::EndDisabled();
    if (canStep && (undoPressed || editorUI::CtrlShortcut(ImGuiKey_Z))) {
        apply(history.Undo(clip));
    } else if (canStep && (redoPressed || editorUI::CtrlShortcut(ImGuiKey_Y))) {
        apply(history.Redo(clip));
    }
#else
    (void)clip;
#endif
}

/** @brief ウィンドウにフォーカスがある時の再生と時刻送りのキーを処理する */
void ComboMotionEditor::HandlePlaybackKeys() {
#ifdef USE_IMGUI
    if (ImGui::GetIO().WantTextInput || !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        playing_ = !playing_;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
        time_ = std::clamp(time_ - kTimeKeyStep, 0.0f, 1.0f);
        playing_ = false;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
        time_ = std::clamp(time_ + kTimeKeyStep, 0.0f, 1.0f);
        playing_ = false;
    }
#endif
}

/** @brief 時間軸の帯の操作（時刻のスクラブと、選んだボーンのキーのドラッグ移動）を処理する */
void ComboMotionEditor::UpdateTimelineDrag(MotionClip& clip, float mouseX, float originX, float width) {
#ifdef USE_IMGUI
    MotionTrack* track = clip.FindTrack(selectedBone_);
    const float ratio = std::clamp((mouseX - originX) / width, 0.0f, 1.0f);

    // 帯の上で一番近いキーを探す（選んでいるボーンのキーだけが動かせる）
    int nearestKey = kNoDraggedKey;
    float nearestPixels = FLT_MAX;
    if (track != nullptr) {
        for (int i = 0; i < static_cast<int>(track->keys.size()); ++i) {
            const float pixels = std::abs(originX + width * track->keys[i].time - mouseX);
            if (pixels < nearestPixels) {
                nearestPixels = pixels;
                nearestKey = i;
            }
        }
    }
    if (ImGui::IsItemHovered() && nearestPixels <= kKeyGrabPixels) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    // キーの上で押したらキーを掴み、それ以外は時刻を動かす
    if (ImGui::IsItemActivated()) {
        playing_ = false;
        if (nearestPixels <= kKeyGrabPixels) {
            draggedKey_ = nearestKey;
            CurrentHistory().Begin(clip);
        }
    }
    if (ImGui::IsItemDeactivated()) {
        if (draggedKey_ != kNoDraggedKey) {
            CurrentHistory().Commit();
        }
        draggedKey_ = kNoDraggedKey;
    }
    if (!ImGui::IsItemActive()) {
        return;
    }
    if (draggedKey_ != kNoDraggedKey && track != nullptr && draggedKey_ < static_cast<int>(track->keys.size())) {
        // 押しただけでは動かさず隣のキーは追い越さない
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            const float lower = draggedKey_ > 0 ? track->keys[draggedKey_ - 1].time + kKeySnap : 0.0f;
            const float upper = draggedKey_ + 1 < static_cast<int>(track->keys.size()) ? track->keys[draggedKey_ + 1].time - kKeySnap : 1.0f;
            track->keys[draggedKey_].time = std::clamp(ratio, lower, (std::max)(lower, upper));
            CurrentHistory().MarkChanged();
        }
        time_ = track->keys[draggedKey_].time;
        return;
    }
    // スクラブは選んだボーンのキーに吸着する（キーの上に止めやすくする、Altで吸着を切る）
    const bool snapToKey = nearestKey != kNoDraggedKey && nearestPixels <= kKeyScrubSnapPixels && !ImGui::GetIO().KeyAlt;
    time_ = snapToKey ? track->keys[nearestKey].time : ratio;
    playing_ = false;
#else
    (void)clip;
    (void)mouseX;
    (void)originX;
    (void)width;
#endif
}

/** @brief 全トラックの現在の姿勢を保存する */
void ComboMotionEditor::CopyPose(const MotionClip& clip) {
    copiedPose_.clear();
    for (const MotionTrack& track : clip.tracks) {
        if (track.keys.empty()) {
            continue;
        }
        copiedPose_.emplace_back(track.bone, track.EvaluateEuler(time_));
    }
}

/** @brief 保存した姿勢を現在の時刻に貼り付ける */
void ComboMotionEditor::PastePose(MotionClip& clip) {
    if (copiedPose_.empty()) {
        return;
    }
    CurrentHistory().Record(clip);
    for (const auto& [bone, angle] : copiedPose_) {
        clip.SetBoneKey(bone, time_, angle, kKeySnap);
    }

    playing_ = false;
}

/** @brief 現在の姿勢を左右反転する */
void ComboMotionEditor::MirrorPose(MotionClip& clip) {
    if (clip.tracks.empty()) {
        return;
    }
    const MotionClip source = clip;
    CurrentHistory().Record(clip);
    for (const MotionTrack& track : source.tracks) {
        if (track.keys.empty()) {
            continue;
        }
        clip.SetBoneKey(MirrorBoneName(track.bone), time_, MirrorAngle(track.EvaluateEuler(time_)), kKeySnap);
    }
    // 片側だけにあるトラックの元の側は無回転にする
    for (const MotionTrack& track : source.tracks) {
        const MotionTrack* opposite = source.FindTrack(MirrorBoneName(track.bone));
        if (!track.keys.empty() && (opposite == nullptr || opposite->keys.empty())) {
            clip.SetBoneKey(track.bone, time_, Vector3 { }, kKeySnap);
        }
    }

    playing_ = false;
}

/** @brief 段全体を左右反転する（回転と位置のキーを反対側の骨へ移して位置は左右の向きを逆にする） */
void ComboMotionEditor::MirrorClip(MotionClip& clip) {
    if (clip.tracks.empty()) {
        return;
    }
    CurrentHistory().Record(clip);
    for (MotionTrack& track : clip.tracks) {
        track.bone = MirrorBoneName(track.bone);
        for (MotionKey& key : track.keys) {
            key.eulerDeg = MirrorAngle(key.eulerDeg);
        }
        // 腰と足の位置は親の空間で持つので、左右の成分だけを逆にする
        for (MotionPosKey& key : track.posKeys) {
            key.offset.x = -key.offset.x;
        }
    }

    playing_ = false;
}

/** @brief 前後のキーへ時刻を移動する */
void ComboMotionEditor::MoveToKey(const MotionClip& clip, bool forward) {
    std::optional<float> target;
    for (const MotionTrack& track : clip.tracks) {
        if (!selectedBone_.empty() && track.bone != selectedBone_) {
            continue;
        }
        for (const MotionKey& key : track.keys) {
            if ((forward && key.time > time_ && (!target || key.time < *target)) ||
                (!forward && key.time < time_ && (!target || key.time > *target))) {
                target = key.time;
            }
        }
    }
    if (target) {
        time_ = *target;
        playing_ = false;
    }
}

/** @brief 姿勢の複製操作を描く */
void ComboMotionEditor::DrawPoseControls(MotionClip& clip, bool canEdit) {
#ifdef USE_IMGUI
    engine::editor::FlowRow pose;
    if (pose.Button("この時刻の姿勢をコピー") || (canEdit && editorUI::CtrlShortcut(ImGuiKey_C))) {
        CopyPose(clip);
    }
    const bool pasteShortcut = canEdit && editorUI::CtrlShortcut(ImGuiKey_V);
    ImGui::BeginDisabled(copiedPose_.empty());
    if (pose.Button("姿勢を貼り付け") || (pasteShortcut && !copiedPose_.empty())) {
        PastePose(clip);
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(selectedBone_.empty());
    engine::editor::FlowRow bone;
    if (bone.Button("選択ボーンの姿勢をコピー")) {
        const MotionTrack* track = clip.FindTrack(selectedBone_);
        copiedBone_ = track != nullptr ? track->EvaluateEuler(time_) : Vector3 { };
    }
    ImGui::BeginDisabled(!copiedBone_);
    if (bone.Button("選択ボーンに貼り付け")) {
        CurrentHistory().Record(clip);
        clip.SetBoneKey(selectedBone_, time_, *copiedBone_, kKeySnap);
        playing_ = false;
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
#else
    (void)clip;
    (void)canEdit;
#endif
}

/** @brief 姿勢と段の操作を描く */
void ComboMotionEditor::DrawMotionControls(MotionClip& clip) {
#ifdef USE_IMGUI
    const bool canEdit = !CurrentHistory().IsCapturing();
    ImGui::SeparatorText("姿勢と段の操作");
    ImGui::BeginDisabled(!canEdit);
    DrawPoseControls(clip, canEdit);
    if (copiedClip_ && copiedAttackId_ != selectedAttackId_) {
        editorUI::TextDisabledWrapped("%s の動きを %s に貼り付けます（上書き）", copiedStepLabel_.c_str(), selectedStepLabel_.c_str());
    }
    engine::editor::FlowRow steps;
    if (steps.Button("この段の動きをコピー")) {
        copiedClip_ = clip;
        copiedAttackId_ = selectedAttackId_;
        copiedStepLabel_ = selectedStepLabel_;
    }
    constexpr const char* kPasteLabel = "この段に貼り付け（上書き）";
    steps.Next(engine::editor::FlowRow::ButtonWidth(kPasteLabel));
    ImGui::BeginDisabled(!copiedClip_ || copiedAttackId_ == selectedAttackId_);
    if (editorUI::ConfirmButton(kPasteLabel, "この段の動きを上書きしますか？\nCtrl+Z で元に戻せます", "上書きする")) {
        CurrentHistory().Record(clip);
        clip = *copiedClip_;
        playing_ = false;
        draggedKey_ = kNoDraggedKey;
    }
    ImGui::EndDisabled();
    if (copiedClip_ && copiedAttackId_ == selectedAttackId_) {
        editorUI::TextDisabledWrapped("貼り付け先の段を選んでください");
    }
    engine::editor::FlowRow mirror;
    if (mirror.Button("この時刻の回転を左右反転")) {
        MirrorPose(clip);
    }
    if (mirror.Button("この段全体を左右反転")) {
        MirrorClip(clip);
    }
    ImGui::EndDisabled();
    engine::editor::FlowRow keys;
    if (keys.Button("前のキーへ")) {
        MoveToKey(clip, false);
    }
    if (keys.Button("次のキーへ")) {
        MoveToKey(clip, true);
    }
    if (!ImGui::GetIO().WantTextInput && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
        if (ImGui::IsKeyPressed(ImGuiKey_Comma, false)) {
            MoveToKey(clip, false);
        } else if (ImGui::IsKeyPressed(ImGuiKey_Period, false)) {
            MoveToKey(clip, true);
        }
    }
#else
    (void)clip;
#endif
}

/** @brief 時間軸（スクラブ・再生・ヒット/キャンセル位置・キーの印）を描く */
void ComboMotionEditor::DrawTimeline(const MeleeAttackDef& attack, MotionClip& clip) {
#ifdef USE_IMGUI
    // 時間軸の帯の大きさと色
    constexpr float kTimelineHeight = 34.0f;
    constexpr float kKeyMarkHalfWidth = 3.0f;
    constexpr float kOtherKeyInset = 10.0f; // 選んでいないボーンのキーは短い印にする
    constexpr float kMarkerThickness = 2.0f;
    constexpr ImU32 kBackgroundColor = IM_COL32(30, 32, 40, 255);
    constexpr ImU32 kHitColor = IM_COL32(255, 90, 70, 255);
    constexpr ImU32 kCancelColor = IM_COL32(90, 200, 255, 255);
    constexpr ImU32 kSelectedKeyColor = IM_COL32(255, 220, 80, 255);
    constexpr ImU32 kOtherKeyColor = IM_COL32(150, 150, 150, 255);
    constexpr ImU32 kCursorColor = IM_COL32(255, 255, 255, 255);

    // 再生・速さ・時刻のスライダー
    ImGui::SeparatorText("時間軸");
    ImGui::Checkbox("再生", &playing_);
    ShowItemHelp("時刻を自動で進めて動きを再生します、止めると時刻のスライダーで1コマずつ見られます");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * kPlaySpeedWidthRatio);
    ImGui::SliderFloat("速さ", &playSpeed_, kMinPlaySpeed, kMaxPlaySpeed);
    ShowItemHelp("再生の速さです、1で本番と同じ速さ、小さいほどゆっくり見られます");
    ImGui::SliderFloat("時刻", &time_, 0.0f, 1.0f);
    ShowItemHelp("段の始まりを0、終わりを1とした今の位置です、角度を動かすとこの時刻にキーが打たれます");

    // ヒットとキャンセルの時刻を、段の長さに対する割合にする
    const float duration = (attack.duration > 0.0f) ? attack.duration : 1.0f;
    const float hitRatio = std::clamp(attack.hitTime / duration, 0.0f, 1.0f);
    const float cancelRatio = std::clamp(attack.cancelTime / duration, 0.0f, 1.0f);

    // クリックとドラッグで時刻を動かせる帯
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size = { ImGui::GetContentRegionAvail().x, kTimelineHeight };
    ImGui::InvisibleButton("##timeline", size);
    if (size.x > 0.0f) {
        UpdateTimelineDrag(clip, ImGui::GetIO().MousePos.x, origin.x, size.x);
    }
    // 背景 → ヒットとキャンセルの線 → キーの印 → 今の時刻の線 の順に描く
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end = { origin.x + size.x, origin.y + size.y };
    draw->AddRectFilled(origin, end, kBackgroundColor);
    auto xAt = [&](float ratio) {
        return origin.x + size.x * ratio;
    };
    draw->AddLine({ xAt(hitRatio), origin.y }, { xAt(hitRatio), end.y }, kHitColor, kMarkerThickness);
    draw->AddLine({ xAt(cancelRatio), origin.y }, { xAt(cancelRatio), end.y }, kCancelColor, kMarkerThickness);
    for (const MotionTrack& track : clip.tracks) {
        const bool selectedTrack = (track.bone == selectedBone_);
        const float inset = selectedTrack ? 0.0f : kOtherKeyInset;
        for (const MotionKey& key : track.keys) {
            const float x = xAt(key.time);
            draw->AddRectFilled({ x - kKeyMarkHalfWidth, origin.y + inset }, { x + kKeyMarkHalfWidth, end.y - inset },
                selectedTrack ? kSelectedKeyColor : kOtherKeyColor);
        }
    }
    draw->AddLine({ xAt(time_), origin.y }, { xAt(time_), end.y }, kCursorColor, kMarkerThickness);
    // 線の色と同じ色で各時刻の値を下に出す
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kHitColor), "ヒット %.2f", hitRatio);
    ImGui::SameLine();
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kCancelColor), "キャンセル %.2f", cancelRatio);
    ImGui::SameLine();
    ImGui::Text("段の長さ %.2f 秒", attack.duration);
#else
    (void)attack;
    (void)clip;
#endif
}

/** @brief ボーンの一覧を描く */
void ComboMotionEditor::DrawBoneList(const Player& player, const MotionClip& clip) {
#ifdef USE_IMGUI
    constexpr float kBoneListHeight = 160.0f;
    ImGui::SeparatorText("ボーン");
    ImGui::Checkbox("指の骨も出す", &showFingers_);
    ShowItemHelp("一覧に指の細かい骨も並べます");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##boneFilter", "ボーンを探す", boneFilter_, sizeof(boneFilter_));
    if (ImGui::BeginListBox("##bones", { -FLT_MIN, kBoneListHeight })) {
        const auto& skeleton = player.GetRigSkeleton();
        for (size_t jointIndex = 0; jointIndex < skeleton.GetJointCount(); ++jointIndex) {
            const auto& joint = skeleton.GetJoint(jointIndex);
            if (!showFingers_ && IsFingerBone(joint.name)) {
                continue;
            }
            if (!editorUI::ContainsIgnoreCase(joint.name, boneFilter_)) {
                continue;
            }
            const MotionTrack* track = clip.FindTrack(joint.name);
            std::string label = (track != nullptr ? "* " : "  ") + joint.name;
            if (track != nullptr && !track->posKeys.empty()) {
                label += "  位置のキー " + std::to_string(track->posKeys.size()) + " 個";
            }
            if (ImGui::Selectable(label.c_str(), selectedBone_ == joint.name)) {
                selectedBone_ = joint.name;
            }
        }
        ImGui::EndListBox();
    }
#else
    (void)player;
    (void)clip;
#endif
}

#ifdef USE_IMGUI
/** @brief キーの一覧を枠の中に出す（押すとその時刻へ移る） */
void ComboMotionEditor::DrawKeyList(const MotionTrack& track) {
    // キーの一覧（押すとその時刻へ移動する）、下へ伸びすぎないよう枠の中でスクロールする
    constexpr float kKeyListHeight = 130.0f;
    ImGui::BeginChild("##keyList", { 0.0f, kKeyListHeight }, ImGuiChildFlags_Borders);
    for (size_t i = 0; i < track.keys.size(); ++i) {
        const MotionKey& key = track.keys[i];
        char label[kKeyLabelSize];
        snprintf(label, sizeof(label), "%.2f  (%.0f, %.0f, %.0f)##key%zu",
            key.time, key.eulerDeg.x, key.eulerDeg.y, key.eulerDeg.z, i);
        if (ImGui::Selectable(label, std::abs(key.time - time_) <= kKeySnap)) {
            time_ = key.time;
            playing_ = false;
        }
    }
    ImGui::EndChild();
}
#endif

/** @brief 選んだボーンのキーを編集する */
void ComboMotionEditor::DrawKeyEditor(MotionClip& clip) {
#ifdef USE_IMGUI
    // ボーンを選ぶまではキーを編集できない
    ImGui::SeparatorText("キー");
    if (selectedBone_.empty()) {
        ImGui::TextDisabled("ボーンを選んでください");
        return;
    }
    // 今の時刻にキーがあればその角度、無ければ補間した角度を編集欄に出す
    MotionTrack* track = clip.FindTrack(selectedBone_);
    MotionKey* keyHere = (track != nullptr) ? track->FindKey(time_, kKeySnap) : nullptr;
    Vector3 angle = (keyHere != nullptr) ? keyHere->eulerDeg
        : (track != nullptr ? track->EvaluateEuler(time_) : Vector3 { });

    ImGui::Text("%s  /  時刻 %.2f", selectedBone_.c_str(), time_);
    const bool angleChanged = ImGui::DragFloat3("角度 (度)", &angle.x, kAngleDragSpeed, -kMaxAngle, kMaxAngle);
    ShowItemHelp("選んだ骨を元の動きにどれだけ足して曲げるかです（度）、Ctrl+Z で元に戻せます");
    // 掴んでから離すまでを1回分の履歴にする
    EditorHistory<MotionClip>& history = CurrentHistory();
    if (ImGui::IsItemActivated()) {
        history.Begin(clip);
    }
    if (angleChanged) {
        // 動かした時点でこの時刻にキーを打つ（トラックが無ければ始端・終端が無回転のトラックを作る）
        clip.SetBoneKey(selectedBone_, time_, angle, kKeySnap);
        history.MarkChanged();
        playing_ = false;
    }
    if (ImGui::IsItemDeactivated()) {
        history.Commit();
    }
    // SetBoneKeyでトラックが作られた時に古いポインタを使わないよう引き直す
    track = clip.FindTrack(selectedBone_);
    keyHere = (track != nullptr) ? track->FindKey(time_, kKeySnap) : nullptr;
    ImGui::TextDisabled(keyHere != nullptr ? "この時刻のキーを編集中" : "動かすとこの時刻に新しいキーが打たれます");

    // キーの削除（今の時刻のキーだけ・このボーン全部）
    if (track == nullptr) {
        return;
    }
    if (!track->posKeys.empty()) {
        ImGui::TextDisabled("位置のキー %zu 個", track->posKeys.size());
    }
    if (track->keys.empty() && !track->posKeys.empty()) {
        return;
    }
    engine::editor::FlowRow remove;
    if (keyHere != nullptr) {
        if (remove.Button("この時刻のキーを消す")) {
            history.Record(clip);
            track->RemoveKey(time_, kKeySnap);
        }
    }
    constexpr const char* kRemoveLabel = "このボーンの回転キーを全部消す";
    remove.Next(engine::editor::FlowRow::ButtonWidth(kRemoveLabel));
    if (editorUI::ConfirmButton(kRemoveLabel, "このボーンの回転キーをすべて消しますか？\nCtrl+Z で元に戻せます")) {
        history.Record(clip);
        if (track->posKeys.empty()) {
            clip.RemoveTrack(selectedBone_);
        } else {
            track->keys.clear();
        }
        return;
    }

    DrawKeyList(*track);
#else
    (void)clip;
#endif
}

/** @brief 全クリップをファイルへ保存し結果を表示する */
void ComboMotionEditor::SaveClips() {
    if (ComboMotionLibrary::GetInstance()->Save()) {
        unsavedBases_.clear();
        status_ = "Resources/Config/combo_motion.json に保存しました";
    } else {
        status_ = "保存に失敗しました（ファイルが書き込めるか確認してください）";
    }
}

/** @brief 保存・読み直しなどのファイル操作を描く */
void ComboMotionEditor::DrawFileControls() {
#ifdef USE_IMGUI
    ImGui::Separator();
    engine::editor::FlowRow files;
    if (files.Button("変更した全段を保存 (Ctrl+S)") || editorUI::CtrlShortcut(ImGuiKey_S, true)) {
        SaveClips();
    }
    // 未保存の変更がある時は確認を挟む
    const char* const reloadLabel = "読み直し";
    files.Next(engine::editor::FlowRow::ButtonWidth(reloadLabel));
    if (!unsavedBases_.empty() ? editorUI::ConfirmButton(reloadLabel, "保存していない変更と履歴を捨てて読み直しますか？", "読み直す") : ImGui::Button(reloadLabel)) {
        if (ComboMotionLibrary::GetInstance()->Load()) {
            // 読み直した後は前の内容へ戻せないので履歴も消す
            histories_.clear();
            unsavedBases_.clear();
            status_ = "読み直しました（保存していない変更は消えました）";
        } else {
            status_ = "読み直せませんでした（ファイルが無いか形が違うため今のデータを残しています）";
        }
    }
    ImGui::Text("未保存の段　%zu 段", unsavedBases_.size());
    if (!unsavedBases_.empty()) {
        editorUI::TextDisabledWrapped("%s", ComboMotionLibrary::GetInstance()->IsEnabled()
            ? "保存していない変更があります、変更した動きはゲームに反映されています"
            : "保存していない変更があります、加算モーションを掛けるとゲームに反映されます");
    }
    if (!status_.empty()) {
        editorUI::TextDisabledWrapped("%s", status_.c_str());
    }
#endif
}

} // namespace engine::game
