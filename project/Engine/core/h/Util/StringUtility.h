/**
 * @file StringUtility.h
 * @brief 文字列の変換ユーティリティ（std::string ⇔ std::wstring）
 *
 * Windows の API やファイルパスは wstring（ワイド文字列）を要求することが多い
 * 一方、C++ の標準的な文字列は string（UTF-8 マルチバイト）
 * この2つを相互変換する関数を提供する
 *
 * 例: "Resources/audio.wav"（string）→ L"Resources/audio.wav"（wstring）
 *     → Windows API に渡せる形式になる
 */
#pragma once
#include <string>

namespace engine {
/**
 * @brief エンジン内の UTF-8 文字列と Windows API が受け渡すワイド文字列の変換を担う
 */
class StringUtility {
public:
    // UTF-8 の string（日本語も扱える文字列）を wstring（ワイド文字列）に変換する
    // 用途  ファイルパスを Windows API（MFCreateSourceReaderFromURL など）に渡すとき
    /**
     * @brief Windows API に渡すワイド文字列を返す、空入力または必要文字数を取得できない場合は空文字列を返す
     * @param str 変換元のUTF-8文字列
     * @return 変換後のワイド文字列
     */
    static std::wstring ConvertString(const std::string& str);

    // wstring（ワイド文字列）を UTF-8 の string に変換する
    // 用途  Windows API から返ってきた wstring をログ出力やデバッグ表示に使うとき
    /**
     * @brief ワイド文字列をログなどで使う UTF-8 に変換し必要バイト数が 0 の場合は空文字列を返す
     * @param str 変換元のワイド文字列
     * @return 変換後のUTF-8文字列
     */
    static std::string ConvertString(const std::wstring& str);
};
} // namespace engine
