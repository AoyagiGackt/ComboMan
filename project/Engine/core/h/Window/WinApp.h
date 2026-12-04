/**
 * @file WinApp.h
 * @brief Windowsアプリケーションのウィンドウ生成・メッセージ管理を行うファイル
 */
#pragma once
#include <Windows.h>
#include <cstdint>
#include <functional>
namespace engine {
/**
 * @brief 描画対象のウィンドウを所有しサイズ変更と終了要求をメインループへ伝える
 * @note ウィンドウクラスの登録、ウィンドウの生成、およびOSからのメッセージ（入力や閉じる操作）
 * の処理を担いDirectXの描画対象となる土台を作成します
 */
class WinApp {
public:
    /**
     * @brief サイズ変更をウィンドウごとの登録先へ通知し破棄時には終了メッセージを発行する
     * @param hwnd ウィンドウハンドル
     * @param uMsg メッセージ番号
     * @param wParam パラメータ1
     * @param lParam パラメータ2
     * @return LRESULT 処理結果
     * @note Windows OSからのイベント通知（リサイズ、破棄など）を処理するためのコールバック関数です
     */
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

public: // メンバ関数
    /**
     * @brief 描画対象を既定のクライアントサイズで生成し表示の有無を起動用途に合わせる
     * @note ウィンドウクラスの登録を行い、指定された解像度でウィンドウを表示します
     * @param visible false ならウィンドウを作るだけで画面には出さない（素材のpak化を裏で行う時）
     */
    void Initialize(bool visible = true);

    /**
     * @brief フレーム更新用の空のフック、メッセージの取得は ProcessMessage が担う
     * @note 本エンジンではメッセージ処理を ProcessMessage() で行っているため、
     * 拡張用の空関数として用意されています
     */
    void Update();

    /**
     * @brief 起動時に要求したタイマー分解能を戻し COM の利用を終了する
     * @note Initialize を呼んだスレッドで COM の初期化と対にする
     */
    void Finalize();

    /** @brief 描画対象の HWND を借用する、生成前は nullptr */
    HWND GetHwnd() const {
        return hwnd_;
    }

    /** @brief ウィンドウクラスの登録に使ったモジュールのハンドルを返す */
    HINSTANCE GetHInstance() const {
        return wndClass_.hInstance;
    }

    /**
     * @brief メインループを止めずにキューから最大1件を処理する
     * @return bool 終了メッセージ(WM_QUIT)を受け取った場合は true を返す
     * @note メインループの継続判定に使用します内部で PeekMessage を呼び出します
     */
    bool ProcessMessage();

    /**
     * @brief 枠なし全画面と通常表示を切り替え通常表示に戻す時は起動時のサイズで中央に配置する
     */
    void ToggleFullscreen();

    /** @brief ウィンドウのクライアント領域サイズが変化したときに呼ばれるコールバックの型 */
    using ResizeCallback = std::function<void(int32_t width, int32_t height)>;

    /**
     * @brief リサイズ時に呼び出すコールバックを登録する
     * @note WM_SIZE受信時（最小化時を除く）にクライアント領域の新しい幅・高さを渡して呼ぶ
     */
    void SetResizeCallback(ResizeCallback callback) {
        resizeCallback_ = std::move(callback);
    }

public: // 定数
    /** @brief ウィンドウ領域の幅（1280px） */
    static const int32_t kClientWidth = 1280;

    /** @brief ウィンドウ領域の高さ（720px） */
    static const int32_t kClientHeight = 720;

private:
    /** @brief OSから発行されるウィンドウ識別用のハンドル */
    HWND hwnd_ = nullptr;

    /** @brief ウィンドウクラスの設定情報 */
    WNDCLASSW wndClass_ = { };

    /** @brief 現在フルスクリーンかどうか */
    bool isFullscreen_ = false;

    /** @brief リサイズ時に呼び出すコールバック（未設定ならリサイズ処理は行わない） */
    ResizeCallback resizeCallback_;
};

} // namespace engine
