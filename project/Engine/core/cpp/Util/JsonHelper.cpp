/**
 * @file JsonHelper.cpp
 * @brief JSONファイルの読み込み・保存ユーティリティ（JsonHelper）の実装
 */
#include "JsonHelper.h"
#include "AssetPack.h"
#include "Logger.h"
#include <Windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
namespace engine {
namespace {

/** @brief 壊れたJSONの何行目が原因かをログに書く */
void ReportParseError(const std::string& path, const std::string& text) {
    try {
        // 場所は例外でしか教えてもらえないので失敗した時だけ例外を使って解析し直す
        const nlohmann::json ignored = nlohmann::json::parse(text);
    } catch (const nlohmann::json::parse_error& error) {
        const size_t offset = (std::min)(static_cast<size_t>(error.byte), text.size());
        const auto line = 1 + std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(offset), '\n');
        Logger::LogError("JSONが壊れています: " + path + " の " + std::to_string(line) + " 行目の近く / " + error.what());
    }
}

/** @brief 例外を使わずに解析し壊れたJSONは呼び出し側が既定値を使えるよう空として返す */
nlohmann::json ParseOrReport(const std::string& path, const std::string& text) {
    nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
    if (parsed.is_discarded()) {
        ReportParseError(path, text);
        return nlohmann::json();
    }
    return parsed;
}

} // namespace

/** @brief JSONファイルを読み込んでパースする */
nlohmann::json JsonHelper::Load(const std::string& path) {
    // 配布時はResourcesが無いので、pakへそのまま入れた元ファイルから読む
    std::vector<uint8_t> packed;
    if (AssetPack::GetInstance()->ReadRawIfMissing(path, packed)) {
        return ParseOrReport(path, std::string(packed.begin(), packed.end()));
    }

    std::ifstream f(path, std::ios::binary);
    if (!f) {
        return { };
    }
    return ParseOrReport(path, std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()));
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
        // 文字列に壊れたUTF-8が混じっていても例外にせず置き換え文字にして書き出す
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
