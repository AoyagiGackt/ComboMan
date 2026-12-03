/**
 * @file SmokeTestExperimentLog.h
 * @brief 起動役とゲームで共有する比較記録の引数と保存先
 */
#pragma once
#include <Windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <filesystem>
#include <optional>
#include <string>

#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "Uuid.lib")

namespace engine::experimentLog {

/** @brief 空白や引用符を含む値を一つの起動引数にする */
inline std::wstring QuoteArgument(const std::wstring& value) {
    if (!value.empty() && value.find_first_of(L" \t\"") == std::wstring::npos) {
        return value;
    }
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : value) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        result.append(slashes, L'\\');
        if (c == L'"') {
            result.append(slashes + 1, L'\\');
        }
        result += c;
        slashes = 0;
    }
    result.append(slashes, L'\\');
    result.append(slashes, L'\\');
    return result + L'"';
}

/** @brief 比較に使う指定と従来の手順が読む引数 */
struct Options {
    std::optional<std::wstring> method; ///< 指定された手法名
    std::optional<std::wstring> directory; ///< 指定された保存先
    std::optional<std::wstring> agent; ///< 自由に遊ぶ区間を任せる AI の学び方（qtable・network・random）
    std::wstring remaining; ///< 比較用の指定を除いた引数
};

/** @brief 起動時の引数から比較用の値を取り出す */
inline const Options& Arguments() {
    static const Options sOptions = [] {
        Options options;
        int count = 0;
        auto args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (args) {
            for (int i = 0; i < count; ++i) {
                const std::wstring arg = args[i];
                if (i > 0 && i + 1 < count && (arg == L"--method" || arg == L"--experiment-dir" || arg == L"--agent")) {
                    (arg == L"--method" ? options.method : arg == L"--agent" ? options.agent : options.directory) = args[++i];
                } else {
                    if (i > 0) {
                        options.remaining += L' ';
                    }
                    options.remaining += QuoteArgument(arg);
                }
            }
            LocalFree(args);
        }
        if (!options.method && !options.directory && !options.agent) {
            options.remaining = GetCommandLineW();
        }
        return options;
    }();
    return sOptions;
}

/** @brief ゲームの作業フォルダを基準に比較用の保存先を決める */
inline std::filesystem::path Directory(const std::filesystem::path& base) {
    if (Arguments().directory && !Arguments().directory->empty()) {
        return (base / *Arguments().directory).lexically_normal();
    }
    PWSTR downloads = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &downloads);
    std::filesystem::path directory;
    if (SUCCEEDED(result) && downloads) {
        directory = std::filesystem::path(downloads) / L"AiPlaytest";
    }
    CoTaskMemFree(downloads);
    return directory;
}

} // namespace engine::experimentLog
