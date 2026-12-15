/**
 * @file UIButton.h
 * @brief UIMenuが並べる1項目分のデータを定義するファイル
 */
#pragma once
#include <string>
namespace engine::graphics {

/** @brief UIMenuの選択項目1つ分のデータ */
struct UIButton {
    std::string label; ///< 表示するラベル文字列
    bool enabled = true; ///< falseの場合は選択不可（グレーアウト表示）
};

} // namespace engine::graphics
