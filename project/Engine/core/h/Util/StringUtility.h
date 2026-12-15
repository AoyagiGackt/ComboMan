/**
 * @file StringUtility.h
 * @brief 文字列の変換ユーティリティ（std::string ⇔ std::wstring）
 *
 * WindowsのAPIやファイルパスはwstring（ワイド文字列）を要求することが多い
 * 一方、C++ の標準的な文字列はstring（UTF-8マルチバイト）
 * この2つを相互変換する関数を提供する
 *
 * 例: "Resources/audio.wav"（string）→ L"Resources/audio.wav"（wstring）
 *     → Windows APIに渡せる形式になる
 */
#pragma once
#include <string>

namespace engine {
/**
 * @brief エンジン内のUTF-8文字列とWindows APIが受け渡すワイド文字列の変換を担う
 */
class StringUtility {
public:
    // UTF-8のstring（日本語も扱える文字列）をwstring（ワイド文字列）に変換する
    // 用途  ファイルパスをWindows API（MFCreateSourceReaderFromURLなど）に渡すとき
    /**
     * @brief Windows APIに渡すワイド文字列を返す、空入力または必要文字数を取得できない場合は空文字列を返す
     * @param str 変換元のUTF-8文字列
     * @return 変換後のワイド文字列
     */
    static std::wstring ConvertString(const std::string& str);

    // wstring（ワイド文字列）をUTF-8のstringに変換する
    // 用途Windows APIから返ってきたwstringをログ出力やデバッグ表示に使うとき
    /**
     * @brief ワイド文字列をログなどで使うUTF-8に変換し必要バイト数が0の場合は空文字列を返す
     * @param str 変換元のワイド文字列
     * @return 変換後のUTF-8文字列
     */
    static std::string ConvertString(const std::wstring& str);

    /** @brief 拡張子や検索語を大小の区別なく比べるため英字だけ小文字にする（日本語はそのまま） */
    static std::string ToLower(std::string text);
};
} // namespace engine
