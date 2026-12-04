/**
 * @file ScreenCapture.h
 * @brief 画面へ出す前のバックバッファを写し取り、PNG で保存したり画素を関数へ渡したりするクラスを定義するファイル
 * @note 写し取る時に GPU を待つので、自動テストで不具合を見つけた時など、たまにだけ使う
 */
#pragma once
#include <Windows.h>
#include <cstdint>
#include <d3d12.h>
#include <functional>
#include <string>

namespace engine {

/** @brief 頼まれた時だけ、描き終えたバックバッファを写し取る */
class ScreenCapture {
public:
    /** @brief 写し取った画面の画素（上の行から並び、1画素は赤・緑・青・不透明度の4バイト） */
    struct FrameSample {
        uint32_t width = 0; ///< バックバッファの幅
        uint32_t height = 0; ///< バックバッファの高さ
        size_t rowPitch = 0; ///< 1行のバイト数
        const uint8_t* pixels = nullptr; ///< 画素（受け取った関数の中でだけ使える）
        D3D12_VIEWPORT gameViewport {}; ///< ゲームの絵が映っている範囲（ウィンドウの大きさが内部解像度と違うと拡大され、まわりは黒）
    };
    /** @brief 写し取った画面の画素を受け取る関数 */
    using FrameSampleHandler = std::function<void(const FrameSample&)>;

    /**
     * @brief 次に画面へ出す絵を PNG で保存するよう頼む
     * @param path 保存する場所
     */
    void RequestScreenshot(const std::wstring& path) {
        screenshotPath_ = path;
    }
    /**
     * @brief 次に画面へ出す絵を写し取って、画素を関数へ渡すよう頼む（自動テストが白飛びや文字の見づらさを調べるのに使う）
     * @param handler 画素を受け取る関数（写し取った時に一度だけ呼ぶ、空なら頼みを取り消す）
     */
    void RequestFrameSample(FrameSampleHandler handler) {
        frameSampleHandler_ = std::move(handler);
    }
    /**
     * @brief 頼まれていれば、描き終えたバックバッファを写し取って保存する・画素を渡す（画面へ出す前に呼ぶ）
     * @param queue バックバッファを描いたコマンドキュー
     * @param backBuffer 描き終えたバックバッファ（画面へ出す状態のまま写し取って戻す）
     * @param gameViewport 画素と一緒に渡す、ゲームの絵が映っている範囲
     */
    void CaptureIfRequested(ID3D12CommandQueue* queue, ID3D12Resource* backBuffer, const D3D12_VIEWPORT& gameViewport);

private:
    std::wstring screenshotPath_; ///< 次に保存する画面の場所（空なら保存しない）
    FrameSampleHandler frameSampleHandler_; ///< 次に写し取った画素を渡す関数（空なら渡さない）
};

} // namespace engine
