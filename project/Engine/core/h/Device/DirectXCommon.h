/**
 * @file DirectXCommon.h
 * @brief DirectX12のデバイス生成、コマンド管理、スワップチェーンなどの基盤機能を管理するファイル
 */
#pragma once
#include <Windows.h>
#include "DeferredReleaseQueue.h"
#include "FrameLimiter.h"
#include "FrameUploadAllocator.h"
#include "GpuDiagnostics.h"
#include "ParallelBundleRecorder.h"
#include "ResourceStateTracker.h"
#include "ScreenCapture.h"
#include "ShaderCompiler.h"
#include <cassert>
#include <chrono>
#include <d3d12.h>
#include <d3dx12.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <wrl/client.h>
namespace engine {
class WinApp;

/**
 * @brief 描画コマンドの記録先と画面出力を所有しフレームごとの資源の再利用をフェンスで同期する
 * @note アプリケーション全体で共有されるDirectX12の基本オブジェクト（Device, CommandList等）とスワップチェーンを保持し、
 * 描画の開始(PreDraw)と終了(PostDraw)でフレームを進める
 * シェーダーのコンパイル・画面の写し取り・デバッグレイヤーの知らせ・フレームの速さの固定は、それぞれ別のクラスが受け持つ
 */
class DirectXCommon {
public: // メンバ関数
    /**
     * @brief 生成済みのウィンドウを表示先として描画とフレーム同期に使う資源を準備する
     * @param winApp 管理対象となるWinApp（ウィンドウ管理）のポインタ
     */
    void Initialize(WinApp* winApp);

    /**
     * @brief GPU の完了を待って遅延解放中の資源を手放しフェンス待機用のイベントを閉じる
     * @note GPU完了を待ち、スワップチェーンのフルスクリーン解除など安全な順序で解放する
     */
    void Finalize();

    /**
     * @brief 現在のバックバッファに対応する資源が再利用可能になるまで待ちこのフレームの記録を開始する
     * @note コマンドアロケータとリストのリセット、バックバッファの状態遷移、画面クリアなどを行います
     */
    void PreDraw();
    /** @brief 描画ごとの定数データを書き込む、フレーム別のアップロード領域を取得する */
    FrameUploadAllocator& GetFrameUploadAllocator() {
        return frameUploadAllocator_;
    }
    /** @brief 描画パスの宣言からバリアを自動で入れるための、リソースの状態の記録を取得する */
    ResourceStateTracker& GetResourceStateTracker() {
        return resourceStateTracker_;
    }
    /** @brief 描画の命令を複数のスレッドでバンドルへ記録するための部品を取得する */
    ParallelBundleRecorder& GetBundleRecorder() {
        return bundleRecorder_;
    }
    /** @brief 捨てられた GPU 資源を、GPU が使い終わるまで預かる列を取得する */
    DeferredReleaseQueue& GetDeferredReleaseQueue() {
        return deferredReleaseQueue_;
    }
    /** @brief メインのスレッドで記録しているコマンドリストを返す（バンドルの記録中でもこちらを返す） */
    ID3D12GraphicsCommandList* GetMainCommandList() {
        return commandList_.Get();
    }

    /**
     * @brief 記録した描画を提出して画面に提示しフレーム資源を次に再利用できるフェンス値を記録する
     * @note バックバッファをPresentation状態に戻し、コマンドの実行、画面の入れ替え（Flip）、FPS固定の待ちを行います
     */
    void PostDraw();

    /**
     * @brief ウィンドウサイズ変更に合わせてスワップチェーンのバックバッファを作り直す
     * @param width  新しいクライアント領域の幅
     * @param height 新しいクライアント領域の高さ
     * @note ゲーム内部の描画解像度（ビューポート・UI座標等）は WinApp::kClientWidth/Height の
     * 固定値のまま変えない、ウィンドウが大きければ余白は黒のまま、小さければ描画がクリップされる
     * あくまでリサイズしてもクラッシュ・表示崩壊しないことを保証するための対応
     */
    void OnResize(uint32_t width, uint32_t height);

    /**
     * @brief 内部解像度(WinApp::kClientWidth/Height)の絵を実際のバックバッファへ
     * アスペクト比を保ったまま最大表示するためのビューポートを取得する（レターボックス）
     * @note フルスクリーンやウィンドウリサイズでバックバッファが内部解像度と異なるサイズに
     * なった場合でも、ゲーム画面が中央に拡大表示されるようにするためのもの
     * 直接描画で深度を使う場合はGetBackBufferDsvHandle()と組み合わせる
     * 固定解像度のGetDsvHandle()はオフスクリーン描画用
     */
    D3D12_VIEWPORT GetBackBufferViewport() const;

    /** @brief GetBackBufferViewport() に対応するシザー矩形を取得する */
    D3D12_RECT GetBackBufferScissorRect() const;

    /**
     * @brief 縦横比を保って画面内の最大サイズへ拡大し、中央に配置するビューポートを取得する
     * @note GetBackBufferViewport()と同じ領域、直接描画にはGetBackBufferDsvHandle()を使う
     */
    D3D12_VIEWPORT GetCenteredClientViewport() const;

    /** @brief GetCenteredClientViewport() に対応するシザー矩形を取得する */
    D3D12_RECT GetCenteredClientScissorRect() const;

    /** @brief バックバッファの RTV と深度を描画先にし、中央寄せのビューポートとシザーを設定する（影のパスなどの後に戻す時に使う） */
    void SetBackBufferRenderTarget();

    /** @brief 次回の Present で垂直同期を待つかを指定する */
    void SetVSyncEnabled(bool enabled) {
        vsyncEnabled_ = enabled;
    }
    /** @brief Present に適用する垂直同期の設定値を返す */
    bool IsVSyncEnabled() const {
        return vsyncEnabled_;
    }
    /** @brief 次回の Present に適用する垂直同期の設定を反転する */
    void ToggleVSync() {
        vsyncEnabled_ = !vsyncEnabled_;
    }
    /** @brief フレームの速さをそろえる待ち（自動テストを速く回す時に止める） */
    FrameLimiter& GetFrameLimiter() {
        return frameLimiter_;
    }
    /** @brief デバッグレイヤーの知らせの受け口と、GPU のエラーのログへ添える処理名 */
    GpuDiagnostics& GetDiagnostics() {
        return diagnostics_;
    }
    /** @brief 画面へ出す前のバックバッファの写し取り（自動テストの画面の保存と監視に使う） */
    ScreenCapture& GetScreenCapture() {
        return screenCapture_;
    }
    /** @brief シェーダーのコンパイルとキャッシュ */
    ShaderCompiler& GetShaderCompiler() {
        return shaderCompiler_;
    }
    /** @brief このアプリが今使っている GPU のメモリの量（バイト、取れなければ 0） */
    uint64_t GetGpuMemoryUsage() const;
    /** @brief 描画に使っているアダプターの名前を返す */
    std::string GetGpuName() const;

    /** @brief GPU 資源の生成に使うデバイスを借用する */
    ID3D12Device* GetDevice() {
        return device_.Get();
    }

    /** @brief 呼び出しスレッドが記録中のバンドルを返す、それ以外はメインのリストを返す */
    ID3D12GraphicsCommandList* GetCommandList() {
        // 描画を複数のスレッドでバンドルへ記録している間は、そのスレッドのバンドルへ積ませる
        if (ID3D12GraphicsCommandList* bundle = ParallelBundleRecorder::ThreadCommandList()) {
            return bundle;
        }
        return commandList_.Get();
    }

    /** @brief 描画コマンドを GPU に提出するキューを借用する */
    ID3D12CommandQueue* GetCommandQueue() {
        return commandQueue_.Get();
    }

    /** @brief 画面への提示に使うスワップチェーンを借用する */
    IDXGISwapChain4* GetSwapChain() {
        return swapChain_.Get();
    }

    /** @brief 現在のバックバッファに対応するアロケータを借用する */
    ID3D12CommandAllocator* GetCommandAllocator() {
        return commandAllocators_[swapChain_->GetCurrentBackBufferIndex()].Get();
    }

    /** @brief シェーダーからリソースを参照するためのデスクリプタヒープを借用する */
    ID3D12DescriptorHeap* GetSrvDescriptorHeap() {
        return srvDescriptorHeap_.Get();
    }

    /**
     * @brief バッファリソース（定数バッファ等）を生成する
     * @param sizeInBytes 生成するバッファのサイズ
     * @return Microsoft::WRL::ComPtr<ID3D12Resource> 生成されたリソース
     */
    Microsoft::WRL::ComPtr<ID3D12Resource> CreateBufferResource(size_t sizeInBytes);

    /**
     * @brief 単機能クラス専用のデスクリプタヒープ（RTV/DSV等）を生成する
     * @param device         生成に使用するデバイス
     * @param type           ヒープの種類（D3D12_DESCRIPTOR_HEAP_TYPE_RTV等）
     * @param numDescriptors 確保するディスクリプタ数
     * @param shaderVisible  シェーダーから参照する必要があるか（RTV/DSVは通常false）
     * @return Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> 生成されたヒープ
     * @note staticなので、DirectXCommonのインスタンスを持たずID3D12Device*しか無い箇所からも呼べる
     */
    static Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> CreateDescriptorHeap(
        ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, UINT numDescriptors, bool shaderVisible = false);

    /**
     * @brief コマンドキューにフェンス値を積み、GPUがそこまでの処理を完了するまでCPU側で待機する
     * @note このDirectXCommonが持つグラフィックスキュー・フェンスに対して待機する
     */
    void WaitForGpu();

    /**
     * @brief 任意のコマンドキュー・フェンスに対してフェンス値を積み、GPU完了まで待機する
     * @param queue      待機対象のコマンドキュー
     * @param fence      待機対象のフェンス
     * @param fenceValue 直近で使ったフェンス値（呼び出しごとにインクリメントされる）
     * @param fenceEvent 完了通知に使うイベントハンドル
     * @note グラフィックスキュー以外（TextureManagerのコピーキュー等）を待つ場合に使う
     */
    static void WaitForFence(
        ID3D12CommandQueue* queue, ID3D12Fence* fence, UINT64& fenceValue, HANDLE fenceEvent);

    /**
     * @brief リソースの状態遷移バリア（TYPE_TRANSITION）を構築するだけで発行はしない
     * @note 複数バリアをまとめて1回のResourceBarrier()で発行したい場合はこちらを使う
     */
    static D3D12_RESOURCE_BARRIER MakeTransitionBarrier(
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after,
        UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES);

    /**
     * @brief リソースの状態遷移バリアを構築し、その場で1つだけ発行する
     * @param commandList 発行先のコマンドリスト
     * @param resource    遷移させるリソース
     * @param before      遷移前の状態
     * @param after       遷移後の状態
     * @param subresource 対象サブリソース（省略時は全サブリソース）
     */
    static void TransitionBarrier(
        ID3D12GraphicsCommandList* commandList, ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after,
        UINT subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES);

    // RTV関連

    /** @brief シーンを描く色バッファの形式（明るさ 1 を超える値も残せる浮動小数点、描画先にする PSO の形式もこれにそろえる） */
    static constexpr DXGI_FORMAT kSceneColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
    /** @brief スワップチェーンへ描き込む時の形式（フレームの最後に色バッファを写す時だけ使う） */
    static constexpr DXGI_FORMAT kSwapChainRtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

    /**
     * @brief 今の描画先（シーンの色バッファ）の RTV ハンドルを取得
     * @note 画面へ出すスワップチェーンではなく、フレームの最後にスワップチェーンへ写す浮動小数点の色バッファを返す
     */
    D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentBackBufferHandle();

    /** @brief 今の描画先（シーンの色バッファ）のリソースを取得（画面を写し取る演出はここから写す） */
    ID3D12Resource* GetCurrentBackBufferResource();

    /** @brief 描画先（シーンの色バッファ）の形式を取得 */
    DXGI_FORMAT GetBackBufferFormat() const {
        return kSceneColorFormat;
    }

    /** @brief スワップチェーンのバッファ数を取得（ダブルバッファリングなら2） */
    UINT GetBufferCount() const {
        return kFrameCount;
    }

    /** @brief DSV（深度バッファ）のハンドルを取得 */
    D3D12_CPU_DESCRIPTOR_HANDLE GetDsvHandle() {
        return dsvDescriptorHeap_->GetCPUDescriptorHandleForHeapStart();
    }
    /** @brief バックバッファへの直接描画用深度ビューを取得する */
    D3D12_CPU_DESCRIPTOR_HANDLE GetBackBufferDsvHandle() {
        return backBufferDsvHeap_->GetCPUDescriptorHandleForHeapStart();
    }

    /** @brief 深度ステンシルリソースを取得（SRV生成に使用） */
    ID3D12Resource* GetDepthStencilResource() const {
        return depthStencilResource_.Get();
    }

    /** @brief 描画先にした深度バッファの種類 */
    enum class DepthTarget {
        kBackBuffer, ///< バックバッファへ直接描く時の深度（GetBackBufferDsvHandle）
        kScene, ///< 固定解像度のオフスクリーン描画の深度（GetDsvHandle）
    };
    /** @brief どちらの深度バッファを描画先にしたかを覚える（深度を描画先に設定する所で呼ぶ） */
    void SetActiveDepthTarget(DepthTarget target) {
        activeDepthTarget_ = target;
    }
    /** @brief 今描画先にしている深度バッファの種類 */
    DepthTarget GetActiveDepthTarget() const {
        return activeDepthTarget_;
    }
    /** @brief 今描画先にしている深度バッファ（ソフトパーティクルが描き終えた物の深度を写し取るのに使う） */
    ID3D12Resource* GetActiveDepthResource() const {
        return activeDepthTarget_ == DepthTarget::kBackBuffer ? backBufferDepthResource_.Get() : depthStencilResource_.Get();
    }

    // フェンス関連

    /** @brief 描画キューの完了値を照会するためのフェンスを借用する */
    ID3D12Fence* GetFence() {
        return fence_.Get();
    }

    /** @brief CPU 側で管理しているフェンス値を返す、GPU の完了値はフェンスから取得する */
    uint64_t GetFenceValue() const {
        return fenceValue_;
    }

    /** @brief GPU のフェンス完了通知を CPU で待つためのイベントを借用する */
    HANDLE GetFenceEvent() {
        return fenceEvent_;
    }

    /** @brief 次の通知に使う CPU 側の値を進める、キューへの通知は呼び出し側で行う */
    void IncrementFenceValue() {
        fenceValue_++;
    }

private:
    // 内部初期化関数群

    // デバイスとファクトリの生成
    void InitializeDevice();

    // コマンドキュー・アロケータ・リストの生成
    void CreateCommand();

    // スワップチェーンの生成
    void CreateSwapChain();

    // 各種デスクリプタヒープの生成
    void CreateDescriptorHeaps();

    // レンダーターゲットビューの生成
    void CreateRTV();
    /** @brief スワップチェーンと同じ大きさのシーンの色バッファと、その RTV・SRV を作る（大きさが変わった時も呼ぶ） */
    void CreateSceneColorBuffer();
    /** @brief シーンの色バッファをスワップチェーンへ写すパイプラインを作る */
    void CreatePresentPipeline();
    /**
     * @brief シーンの色バッファをスワップチェーンへ写し、スワップチェーンを画面へ出す状態にする
     * @param backBufferIndex 写し先のスワップチェーンの番号
     */
    void CopySceneColorToSwapChain(UINT backBufferIndex);

    // 深度バッファリソースとDSVの生成
    void CreateDepthBuffer();
    /** @brief バックバッファへ直接描く時の深度バッファを作る */
    void CreateBackBufferDepthBuffer();

    // GPU同期用フェンスの生成
    void CreateFence();

private:
    /** @brief フレームインフライト数（スワップチェーンのバッファ数と一致させる） */
    static constexpr UINT kFrameCount = 2;

    /** @brief 描画ごとの定数データを書き込む、フレーム別のアップロード領域 */
    FrameUploadAllocator frameUploadAllocator_;
    /** @brief 描画パスの宣言からバリアを自動で入れるための、リソースの状態の記録 */
    ResourceStateTracker resourceStateTracker_;
    /** @brief 描画の命令を複数のスレッドでバンドルへ記録するための部品 */
    ParallelBundleRecorder bundleRecorder_;
    /** @brief 捨てられた GPU 資源を、GPU が使い終わるまで預かる列 */
    DeferredReleaseQueue deferredReleaseQueue_;

    // DirectX12基盤オブジェクト
    Microsoft::WRL::ComPtr<IDXGIFactory7> dxgiFactory_;
    Microsoft::WRL::ComPtr<IDXGIAdapter4> adapter_; ///< 使っている GPU（メモリの量を聞くのに使う）
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> commandQueue_;
    /** @brief バックバッファごとに1つずつ持つコマンドアロケータ
     * @note 1つを使い回すと毎フレームGPU完了を待つ必要が生じるため、
     * バッファ数ぶん用意してCPUとGPUを並行して動かせるようにしている */
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> commandAllocators_[kFrameCount];
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList_;
    Microsoft::WRL::ComPtr<IDXGISwapChain4> swapChain_;

    // デスクリプタヒープ
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvDescriptorHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvDescriptorHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvDescriptorHeap_;

    // リソース
    Microsoft::WRL::ComPtr<ID3D12Resource> swapChainResources_[kFrameCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> depthStencilResource_;
    Microsoft::WRL::ComPtr<ID3D12Resource> backBufferDepthResource_;
    DepthTarget activeDepthTarget_ = DepthTarget::kBackBuffer; ///< 今描画先にしている深度バッファ
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> backBufferDsvHeap_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;

    // シーンの色バッファ（全部ここへ描き、フレームの最後にスワップチェーンへ写す）
    Microsoft::WRL::ComPtr<ID3D12Resource> sceneColorResource_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> sceneColorRtvHeap_; ///< 色バッファの RTV 1つぶん
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> presentSrvHeap_; ///< 写す時に色バッファを読む SRV 1つぶん（シェーダーから見える）
    Microsoft::WRL::ComPtr<ID3D12RootSignature> presentRootSignature_; ///< 写すパスのルートシグネチャ
    Microsoft::WRL::ComPtr<ID3D12PipelineState> presentPipeline_; ///< 写すパスのパイプライン

    ShaderCompiler shaderCompiler_; ///< シェーダーのコンパイルとキャッシュ
    ScreenCapture screenCapture_; ///< 画面へ出す前のバックバッファの写し取り
    GpuDiagnostics diagnostics_; ///< デバッグレイヤーの知らせの受け口
    FrameLimiter frameLimiter_; ///< フレームの速さをそろえる待ち

    // 同期・管理用メンバ
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandles_[kFrameCount];
    uint64_t fenceValue_;
    HANDLE fenceEvent_;
    /** @brief バックバッファごとにそのアロケータをGPUが使い終わったフェンス値を記録する
     * @note PreDraw() で該当インデックスのアロケータを使い回す直前にだけこの値を待つことで、
     * 毎フレーム無条件にWaitForGpu()するのを避けている */
    uint64_t frameFenceValues_[kFrameCount] = { };

    WinApp* winApp_ = nullptr;

    // VSync（ティアリング許可）
    bool vsyncEnabled_ = true;
    bool tearingSupported_ = false;
};

} // namespace engine
