/**
 * @file JsonHelper.cpp
 * @brief JSONファイルの読み込み・保存ユーティリティ（JsonHelper）の実装
 */
#include "JsonHelper.h"
#include "AssetPack.h"
#include "Logger.h"
#include <Windows.h>
#include <filesystem>
#include <fstream>
namespace engine {

/** @brief JSONファイルを読み込んでパースする */
nlohmann::json JsonHelper::Load(const std::string& path) {
    // 配布時はResourcesが無いので、pakへそのまま入れた元ファイルから読む
    std::vector<uint8_t> packed;
    if (AssetPack::GetInstance()->ReadRawIfMissing(path, packed)) {
        // 例外を使わずに解析し壊れた JSON は呼び出し側が既定値を使えるよう空として返す
        nlohmann::json parsed = nlohmann::json::parse(packed.begin(), packed.end(), nullptr, false);
        return parsed.is_discarded() ? nlohmann::json() : parsed;
    }

    std::ifstream f(path);
    if (!f) {
        return { };
    }
    nlohmann::json parsed = nlohmann::json::parse(f, nullptr, false);
    return parsed.is_discarded() ? nlohmann::json() : parsed;
}

/** @brief JSONをファイルへ書き出す（親ディレクトリが無ければ作成する） */
bool JsonHelper::Save(const std::string& path, const nlohmann::json& j, int indent) {
    const std::filesystem::path destination(path);
    auto temporary = destination;
    temporary += ".tmp";
    // 途中で失敗したら書きかけの一時ファイルを消し保存済みのファイルはそのまま残す
    const auto fail = [&](const char* reason) {
        std::error_code cleanupError;
        std::filesystem::remove(temporary, cleanupError);
        Logger::LogError("JSONの保存に失敗しました: " + path + " / " + reason);
        return false;
    };

    // 既存データには触れず同じフォルダーへ全内容を書き出す
    const auto parent = destination.parent_path();
    if (!parent.empty()) {
        std::error_code directoryError;
        std::filesystem::create_directories(parent, directoryError);
        if (directoryError) {
            return fail("フォルダーを作れません");
        }
    }
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        // 文字列に壊れた UTF-8 が混じっていても例外にせず置き換え文字にして書き出す
        file << j.dump(indent, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
        file.flush();
        if (!file) {
            return fail("JSONの書き込みに失敗しました");
        }
        file.close();
        if (!file) {
            return fail("JSONファイルを閉じられません");
        }
    }
    // Windowsでは既存ファイルの置換を明示して保存済みデータを保護する
    if (!MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return fail("JSONファイルを置換できません");
    }
    return true;
}

} // namespace engine
