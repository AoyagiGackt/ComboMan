/**
 * @file SoundAssignEditor.h
 * @brief 効果音・BGM・演出の音を割り当てるエディター
 */
#pragma once
#include "json.hpp"
#include <map>
#include <string>
#include <vector>

namespace engine::game {
/** @brief JSONの音声割り当てを編集する */
class SoundAssignEditor {
public:
    /** @brief 開いている間だけ音の割り当て画面を描く */
    void Draw(bool* open);

private:
    /** @brief 音の設定ファイルと素材の一覧と武器の打撃の種類を読む */
    void LoadConfigs();
    /** @brief 変更のあった設定ファイルを順に保存して、結果をファイルごとに残す（失敗したらそこで止める） */
    void SaveConfigs();
    /** @brief 効果音の場面ごとのファイルと音量の表を出す（削除が押されたらremoveKeyに項目名を入れる） */
    void DrawSoundTable(nlohmann::json& root, std::string& removeKey);
    /** @brief 打撃の種類を選んで、武器ごとの音の項目を足す欄を出す */
    void DrawWeaponSoundAdd(nlohmann::json& root);
    /** @brief 効果音のタブの中身を出す */
    void DrawSoundTab();
    /** @brief BGMのタブの中身を出す */
    void DrawBgmTab();
    /** @brief 演出ごとの音のタブの中身を出す */
    void DrawEffectTab();
    bool initialized_ = false;
    std::vector<nlohmann::json> original_;
    std::vector<nlohmann::json> edited_;
    std::vector<std::vector<std::string>> effectPaths_;
    std::vector<std::string> seFiles_;
    std::vector<std::string> bgmFiles_;
    std::map<std::string, std::string> styles_; ///< 打撃の種類ごとに使う武器の表示名
    std::vector<std::string> saveResults_; ///< 直近の保存操作でのファイルごとの結果
    std::vector<char> styleInput_;
    std::string status_;
};
} // namespace engine::game
