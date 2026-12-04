/**
 * @file GpuDiagnostics.h
 * @brief D3D12 のデバッグレイヤーの知らせ（警告とエラー）をログと受け取る関数へ流し、GPU のエラーの時に直前の処理名を添えるクラスを定義するファイル
 * @note デバッグレイヤーは Debug ビルドの時だけ使う、ほかのビルドでは処理名を覚えるだけ
 */
#pragma once
#include <Windows.h>
#include <d3d12.h>
#include <functional>
#include <string>
#include <wrl/client.h>

namespace engine {

/** @brief デバッグレイヤーの知らせの受け口と、GPU のエラーを調べる時の手がかり（直前の処理名） */
class GpuDiagnostics {
public:
    /** @brief デバッグレイヤーの知らせ1件を受け取る関数（isError は ERROR か CORRUPTION の時 true） */
    using DebugMessageHandler = std::function<void(bool isError, int id, const std::string& description)>;

    /**
     * @brief デバイスのデバッグレイヤーへつなぐ（エラーで止める設定にし、知らせをログへ流し始める、Debug ビルドの時だけ）
     * @param device 作ったデバイス
     */
    void Attach(ID3D12Device* device);
    /** @brief デバッグレイヤーから外す（デバイスを手放す前に呼ぶ） */
    void Detach();

    /**
     * @brief GPU のエラーのログへ添える今の処理名を設定する
     * @param context シーン名や描画パス名などの短い識別名
     */
    void SetContext(const std::string& context) {
        context_ = context;
    }
    /** @brief 今の処理名 */
    const std::string& GetContext() const {
        return context_;
    }
    /**
     * @brief デバッグレイヤーの警告とエラーを受け取る関数を登録する（Debug ビルドの時だけ届く、空の関数で外す）
     * @param handler 受け取る関数
     */
    void SetDebugMessageHandler(DebugMessageHandler handler) {
        debugMessageHandler_ = std::move(handler);
    }
    /**
     * @brief デバッグレイヤーのエラーで止めるか（ふだんは止める、自動テストでは止めずに記録して先へ進む）
     * @param enabled 止めるなら true
     */
    void SetBreakOnErrors(bool enabled);

private:
#ifdef _DEBUG
    /** @brief デバッグレイヤーの知らせをログと受け取る関数へ流す */
    static void CALLBACK OnMessage(D3D12_MESSAGE_CATEGORY category, D3D12_MESSAGE_SEVERITY severity,
        D3D12_MESSAGE_ID id, LPCSTR description, void* context);

    Microsoft::WRL::ComPtr<ID3D12InfoQueue1> infoQueue_; ///< デバッグレイヤーの知らせの列
    DWORD callbackCookie_ = 0; ///< 知らせを受け取る関数を外す時に使う番号
#endif
    std::string context_ = "Engine initialization"; ///< GPU のエラーが起きた時に直前の処理を特定するための識別名
    DebugMessageHandler debugMessageHandler_; ///< デバッグレイヤーの知らせを受け取る関数（空なら呼ばない）
};

} // namespace engine
