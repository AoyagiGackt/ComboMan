/**
 * @file ShaderCompiler.h
 * @brief シェーダーのコンパイル（DXC）と、コンパイル結果のキャッシュ・pak のバイトコードの再利用・元のファイルの逆引きを受け持つクラスを定義するファイル
 */
#pragma once
#include <Windows.h>
#include <dxcapi.h>
#include <mutex>
#include <string>
#include <unordered_map>
#include <wrl/client.h>

namespace engine {

/** @brief DXC でシェーダーをコンパイルし、同じファイルとプロファイルの結果を使い回す */
class ShaderCompiler {
public:
    /** @brief DXC のコンパイラと読み込みの部品を作る（描画の基盤を作る時に1回） */
    void Initialize();

    /**
     * @brief シェーダーファイルをコンパイルする（同じファイルとプロファイルの結果はキャッシュから、pak にあればそのバイトコードを返す）
     * @param filePath シェーダーファイルのパス
     * @param profile コンパイルプロファイル（例: L"vs_6_0", L"ps_6_0"）
     * @return コンパイルされたシェーダーデータ
     */
    Microsoft::WRL::ComPtr<IDxcBlob> CompileShader(const std::wstring& filePath, const wchar_t* profile);

    /**
     * @brief pak とキャッシュを通さずにファイルからコンパイルし直す（シェーダーのホットリロード用）
     * @return 成功したらコンパイル結果（キャッシュも置き換える）、エラーや警告が出たらログに出して nullptr
     */
    Microsoft::WRL::ComPtr<IDxcBlob> CompileShaderFromSource(const std::wstring& filePath, const wchar_t* profile);

    /**
     * @brief バイトコードの先頭のアドレスから、それをコンパイルしたファイルとプロファイルを引く
     * @return CompileShader か CompileShaderFromSource で作ったバイトコードなら true
     */
    bool FindShaderSource(const void* bytecode, std::wstring& outPath, std::wstring& outProfile) const;

private:
    /** @brief ファイルを読んでコンパイルする（読めない・エラーや警告が出た時はログに出して nullptr を返す） */
    Microsoft::WRL::ComPtr<IDxcBlob> CompileShaderSource(const std::wstring& filePath, const wchar_t* profile);
    /** @brief コンパイルの結果をキャッシュへ入れ、バイトコードから元のファイルを引けるようにする */
    void RememberShader(const std::wstring& cacheKey, const std::wstring& filePath, const wchar_t* profile,
        const Microsoft::WRL::ComPtr<IDxcBlob>& shaderBlob);

    /** @brief コンパイル結果のファイルとプロファイル（バイトコードのアドレスから引く、シェーダーのホットリロードに使う） */
    struct ShaderSource {
        std::wstring path; ///< シェーダーファイルのパス
        std::wstring profile; ///< コンパイルプロファイル
    };

    Microsoft::WRL::ComPtr<IDxcUtils> dxcUtils_; ///< ファイルの読み込みと blob の作成
    Microsoft::WRL::ComPtr<IDxcCompiler3> dxcCompiler_; ///< コンパイラ本体
    Microsoft::WRL::ComPtr<IDxcIncludeHandler> includeHandler_; ///< #include の読み込み
    std::unordered_map<std::wstring, Microsoft::WRL::ComPtr<IDxcBlob>> shaderCache_; ///< 同一プロセス内で再利用するコンパイル済みシェーダー
    std::unordered_map<const void*, ShaderSource> shaderSources_; ///< バイトコードのアドレスから元のファイルを引く表
    mutable std::mutex shaderCacheMutex_; ///< シーンの初期化が並行した場合のキャッシュを守る
};

} // namespace engine
