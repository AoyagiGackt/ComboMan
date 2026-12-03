/**
 * @file StageEditorUiStyle.h
 * @brief ステージエディタの各パネルで共通に使う操作量・色・既定配置をまとめたファイル
 */
#pragma once
#include "GameConstants.h"
#include "Vector3.h"
#include "EditorUiStyle.h"

namespace engine::game::stageEditorUiStyle {

// 階層循環への保護上限と奥行き方向のギズモ識別値
inline constexpr int kMaxHierarchyDepth = 8;
inline constexpr int kGizmoAxisFree = 0;
inline constexpr int kGizmoAxisX = 1;
inline constexpr int kGizmoAxisY = 2;
inline constexpr int kGizmoAxisZ = 3;
/** @brief ギズモの持ち手の数（X/Y/Z の3軸） */
inline constexpr int kGizmoAxisCount = 3;

/** @brief アセットパレットで使うモデルとテクスチャの組み合わせ */
struct AssetPreset {
    const char* label;
    const char* model;
    const char* texture;
};

inline constexpr AssetPreset kAssetPresets[] = {
    { "ブロック", "Resources/block/block.obj", "Resources/block/block.png" },
    { "扉", "Resources/block/gimmick/gimmick_door.obj", "Resources/block/gimmick/gimmick_palette.png" },
    { "動く足場", "Resources/block/gimmick/gimmick_platform_move.obj", "Resources/block/gimmick/gimmick_palette.png" },
    { "落ちる足場", "Resources/block/gimmick/gimmick_platform_fall.obj", "Resources/block/gimmick/gimmick_palette.png" },
    { "爆発する樽", "Resources/block/gimmick/gimmick_barrel.obj", "Resources/block/gimmick/gimmick_palette.png" },
    { "武器で壊す壁", "Resources/block/gimmick/gimmick_wall.obj", "Resources/block/gimmick/gimmick_palette.png" },
    { "エネルギーコア", "Resources/block/gimmick/gimmick_core.obj", "Resources/block/gimmick/gimmick_palette.png" },
    { "剣", "Resources/Knight/OBJ/Sword.obj", "Resources/Knight/OBJ/SwordPalette.png" },
    { "刀", "Resources/Knight/OBJ/Katana.obj", "Resources/Knight/OBJ/KatanaPalette.png" },
    { "ナイト像", "Resources/Knight/OBJ/KnightCharacter.obj", "Resources/Knight/OBJ/KnightCharacterPalette.png" },
    { "短剣", "Resources/MedievalWeaponsPack/OBJ/Dagger.obj", "Resources/MedievalWeaponsPack/OBJ/DaggerPalette.png" },
    { "大槌", "Resources/MedievalWeaponsPack/OBJ/Hammer_Small.obj", "Resources/MedievalWeaponsPack/OBJ/Hammer_SmallPalette.png" },
    { "槍", "Resources/MedievalWeaponsPack/OBJ/Spear.obj", "Resources/MedievalWeaponsPack/OBJ/SpearPalette.png" },
    { "大剣", "Resources/MedievalWeaponsPack/OBJ/Claymore.obj", "Resources/MedievalWeaponsPack/OBJ/ClaymorePalette.png" },
    { "大鎌", "Resources/MedievalWeaponsPack/OBJ/Scythe.obj", "Resources/MedievalWeaponsPack/OBJ/ScythePalette.png" },
    { "両手斧", "Resources/MedievalWeaponsPack/OBJ/Axe_Double.obj", "Resources/MedievalWeaponsPack/OBJ/Axe_DoublePalette.png" },
};

// ImGuiのドラッグ操作1pxあたりの変化量
inline constexpr float kDragStepPosition = 0.1f;
inline constexpr float kDragStepRotation = 0.01f;
inline constexpr float kDragStepScale = 0.05f;
inline constexpr float kDragStepFine = 0.05f; // 半径・速度などの細かい値
inline constexpr float kDragStepRatio = 0.01f; // 0〜1の割合
inline constexpr float kDragStepSeconds = 0.1f;

// 編集値の共通の下限・上限
inline constexpr float kMinRadius = 0.1f;
inline constexpr float kMaxSpeed = 20.0f;
inline constexpr float kMaxRadius = 20.0f;
inline constexpr float kMinSnapStep = 0.1f;
inline constexpr float kMaxSnapStep = 10.0f;

// 画面中央（文章UIの初期配置）
inline constexpr Vector3 kScreenCenterPosition = { gameConstants::kScreenCenterX, gameConstants::kScreenCenterY, 0.0f };

// ヒエラルキーとアセットパレットの高さ配分（左列の高さに対するヒエラルキーの割合）
inline constexpr float kHierarchyHeightRatio = 0.62f;
// 補助パネルを開いている時に、中央の列のうち下の補助パネル領域が占める高さの割合
inline constexpr float kAuxPanelHeightRatio = 0.4f;

// 同じ位置に重なった配置物とみなす距離
inline constexpr float kOverlapEpsilon = 0.01f;

// ビューポートでの選択・ドラッグ
inline constexpr float kZDragPerPixel = 0.0015f; // Shift+ドラッグのZ移動、マウス垂直1pxあたりの移動量（カメラ距離1.0・720p基準）
inline constexpr float kPickRadiusPx = 24.0f; // クリックで選ぶ最大の距離（画面px）、これより遠いものは選ばない
inline constexpr float kPickMarkerPriorityPx = 12.0f; // 印までこの距離以内なら、モデル外形で当たった物より優先して選ぶ
inline constexpr float kDragStartThresholdPx = 4.0f; // 押してからこの距離を超えるまでは動かさない（クリックだけで物がずれるのを防ぐ）

// パネルの幅を変えるつまみ
inline constexpr float kPanelSplitterWidth = 6.0f;
inline constexpr float kPanelMinWidth = 180.0f;
inline constexpr float kPanelMaxWidthRatio = 0.35f; // 画面の幅に対する列の幅の上限

// 配置物の印（ワールド単位）
inline constexpr float kSpawnMarkerHalf = 0.4f; // spawn_pointを示す赤い枠の半径
inline constexpr float kMotionEndMarkerRadius = 0.2f; // ギミック可動域の端に出す十字の大きさ

#ifdef USE_IMGUI
inline constexpr ImU32 kSelectionColor = IM_COL32(255, 220, 76, 255);
inline constexpr ImU32 kSelectionBackdrop = IM_COL32(36, 31, 12, 230);
inline constexpr ImU32 kSelectedRowFill = IM_COL32(104, 77, 17, 255);

/** @brief 選択中の行をビューの枠と同じ色で示す */
inline bool SelectionRow(const char* label, bool selected, ImVec2 size = {}) {
    if (!selected) {
        return ImGui::Selectable(label, false, ImGuiSelectableFlags_None, size);
    }
    ImGui::PushStyleColor(ImGuiCol_Header, kSelectedRowFill);
    ImGui::PushStyleColor(ImGuiCol_Text, kSelectionColor);
    const bool clicked = ImGui::Selectable(label, true, ImGuiSelectableFlags_None, size);
    constexpr int kRowColors = 2;
    ImGui::PopStyleColor(kRowColors);
    return clicked;
}

using editor::uiStyle::kOkColor;
using editor::uiStyle::kWarningColor;
using editor::uiStyle::kNoticeColor;
using editor::uiStyle::kChangedColor;
using editor::uiStyle::kErrorColor;
using editor::uiStyle::kCautionColor;
using editor::uiStyle::kHeadingColor;
using editor::uiStyle::kMissingSourceColor;
using editor::uiStyle::kFlagOnColor;
using editor::uiStyle::kFlagOffColor;
using editor::uiStyle::kFixedPanelFlags;
using editor::uiStyle::kWideButtonWidth;
using editor::uiStyle::kButtonWidth;
#endif

} // namespace engine::game::StageEditorUiStyle
