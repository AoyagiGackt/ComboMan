/**
 * @file PrivateFont.h
 * @brief フォントファイル（.ttf / .otf）を、Windowsへ入れずにこのアプリの中だけで使えるようにする
 */
#pragma once
#include <string>

namespace engine::graphics::privateFont {

/**
 * @brief フォントファイルをこのアプリだけで使えるように登録してGDIで呼ぶ時のファミリー名を返す
 * @param path フォントファイルのパス（配布版ではpakにそのまま入れたものを読む）
 * @return ファミリー名（読めない・登録できない時は空）
 * @note 同じファイルは一度だけ登録する、登録したフォントはアプリを終えるまで使える
 */
std::wstring Register(const std::string& path);

} // namespace engine::graphics::privateFont
