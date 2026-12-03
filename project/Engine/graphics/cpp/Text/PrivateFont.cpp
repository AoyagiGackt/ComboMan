/**
 * @file PrivateFont.cpp
 * @brief フォントファイルをアプリの中だけで使えるように登録し、中に書かれたファミリー名を読む
 */
#include "PrivateFont.h"
#include "AssetPack.h"
#include "Logger.h"
#include <cstdint>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <vector>
#include <windows.h>

namespace engine::graphics::privateFont {
namespace {
constexpr uint32_t kNameTableTag = 0x6E616D65; // 'name'（名前の表）
constexpr size_t kTableCountOffset = 4; // フォントの先頭から表の数までの位置
constexpr size_t kTableDirectoryOffset = 12; // フォントの先頭から表の目次までの位置
constexpr size_t kTableRecordSize = 16; // 表の目次1件の大きさ
constexpr size_t kTableOffsetField = 8; // 目次1件の中の、表の位置の欄
constexpr size_t kNameCountOffset = 2; // 名前の表の中の、名前の数の欄
constexpr size_t kNameStringsOffset = 4; // 名前の表の中の、文字の置き場の位置の欄
constexpr size_t kNameRecordsOffset = 6; // 名前の表の中の、名前1件目の位置
constexpr size_t kNameRecordSize = 12; // 名前1件の大きさ
constexpr size_t kNamePlatformField = 0; // 名前1件の中の、作った環境の欄
constexpr size_t kNameLanguageField = 4; // 名前1件の中の、言語の欄
constexpr size_t kNameIdField = 6; // 名前1件の中の、名前の種類の欄
constexpr size_t kNameLengthField = 8; // 名前1件の中の、文字の長さの欄
constexpr size_t kNameOffsetField = 10; // 名前1件の中の、文字の位置の欄
constexpr uint16_t kPlatformWindows = 3; // Windows 向けの名前（UTF-16 の大きい順）
constexpr uint16_t kNameIdFamily = 1; // ファミリー名
constexpr uint16_t kLanguageEnglishUs = 0x0409; // 英語の名前（あれば優先する、GDI はどの言語の名前でも呼べる）
constexpr int kByteBits = 8; // 1 バイトのビット数
constexpr size_t kUtf16Bytes = 2; // UTF-16 の 1 文字のバイト数

/** @brief 大きい順に並んだ 2 バイトの値を読む（はみ出す時は 0） */
uint16_t ReadU16(const std::vector<uint8_t>& bytes, size_t at) {
    if (at + sizeof(uint16_t) > bytes.size()) {
        return 0;
    }
    return static_cast<uint16_t>((bytes[at] << kByteBits) | bytes[at + 1]);
}

/** @brief 大きい順に並んだ 4 バイトの値を読む（はみ出す時は 0） */
uint32_t ReadU32(const std::vector<uint8_t>& bytes, size_t at) {
    return (static_cast<uint32_t>(ReadU16(bytes, at)) << (kByteBits * sizeof(uint16_t))) | ReadU16(bytes, at + sizeof(uint16_t));
}

/** @brief フォントの名前の表から、Windows 向けのファミリー名を読む（英語の名前を優先、無ければ最初に見つけた名前） */
std::wstring ReadFamilyName(const std::vector<uint8_t>& bytes) {
    const uint16_t tableCount = ReadU16(bytes, kTableCountOffset);
    size_t nameTable = 0;
    for (uint16_t i = 0; i < tableCount; ++i) {
        const size_t record = kTableDirectoryOffset + i * kTableRecordSize;
        if (ReadU32(bytes, record) == kNameTableTag) {
            nameTable = ReadU32(bytes, record + kTableOffsetField);
            break;
        }
    }
    if (nameTable == 0) {
        return { };
    }
    const uint16_t nameCount = ReadU16(bytes, nameTable + kNameCountOffset);
    const size_t strings = nameTable + ReadU16(bytes, nameTable + kNameStringsOffset);
    std::wstring found;
    for (uint16_t i = 0; i < nameCount; ++i) {
        const size_t record = nameTable + kNameRecordsOffset + i * kNameRecordSize;
        if (ReadU16(bytes, record + kNamePlatformField) != kPlatformWindows || ReadU16(bytes, record + kNameIdField) != kNameIdFamily) {
            continue;
        }
        const size_t length = ReadU16(bytes, record + kNameLengthField);
        const size_t start = strings + ReadU16(bytes, record + kNameOffsetField);
        std::wstring name;
        for (size_t at = start; at + 1 < start + length && at + 1 < bytes.size(); at += kUtf16Bytes) {
            name.push_back(static_cast<wchar_t>(ReadU16(bytes, at)));
        }
        if (ReadU16(bytes, record + kNameLanguageField) == kLanguageEnglishUs) {
            return name;
        }
        if (found.empty()) {
            found = name;
        }
    }
    return found;
}

/** @brief フォントファイルの中身を読む（配布版は pak にそのまま入れたものから） */
std::vector<uint8_t> ReadFontBytes(const std::string& path) {
    std::vector<uint8_t> bytes;
    if (AssetPack::GetInstance()->ReadRawIfMissing(path, bytes)) {
        return bytes;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return { };
    }
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}
} // namespace

/** @brief フォントファイルをこのアプリだけで使えるように登録し、GDI で呼ぶ時のファミリー名を返す */
std::wstring Register(const std::string& path) {
    static std::unordered_map<std::string, std::wstring> sRegistered;
    const auto known = sRegistered.find(path);
    if (known != sRegistered.end()) {
        return known->second;
    }
    std::wstring family;
    const std::vector<uint8_t> bytes = ReadFontBytes(path);
    if (bytes.empty()) {
        Logger::LogWarning("フォント " + path + " が読めません、Windows のフォントを使います");
    } else {
        // 登録した手がかりは閉じずに持ち続ける（アプリを終える時に Windows が片付ける）
        DWORD installed = 0;
        const HANDLE handle = AddFontMemResourceEx(const_cast<uint8_t*>(bytes.data()), static_cast<DWORD>(bytes.size()), nullptr, &installed);
        family = handle != nullptr && installed > 0 ? ReadFamilyName(bytes) : std::wstring();
        if (family.empty()) {
            Logger::LogWarning("フォント " + path + " を登録できません、Windows のフォントを使います");
        }
    }
    sRegistered.emplace(path, family);
    return family;
}

} // namespace engine::graphics::privateFont
