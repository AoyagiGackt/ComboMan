/**
 * @file Framework.h
 * @brief アプリケーション全体の流れ（実行、初期化、更新、描画、終了）を統括する基底クラスを定義するファイル
 */
#pragma once

// 標準ライブラリ
#include <memory>
#include <string>

// 基盤系
#include "Audio.h"
#include "DirectXCommon.h"
#include "ImGuiManager.h"
#include "Input.h"
#include "WinApp.h"

// 描画共通
#include "MaterialManager.h"
#include "MeshManager.h"
#include "ModelCommon.h"
#include "Object3dCommon.h"
#include "SpriteCommon.h"

// シーンオブジェクト
#include "Camera.h"
#include "Object3d.h"
#include "Sprite.h"
#include <VideoPlayer.h>

// ライブラリのリンク
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "dxcompiler.lib")
namespace engine {
using engine::graphics::Camera;
using engine::graphics::ImGuiManager;
using engine::graphics::MaterialManager;
using engine::graphics::MeshManager;
using engine::graphics::ModelCommon;
using engine::graphics::Object3d;
using engine::graphics::Object3dCommon;
using engine::graphics::Sprite;
using engine::graphics::SpriteCommon;
using engine::graphics::VideoPlayer;

/**
 * @brief ウィンドウと基盤サービスの寿命を管理しゲーム固有の更新と描画を派生クラスに委ねる
 * @note ゲームのメインループと各基盤システムのサイクルを管理します具体的なゲーム内容は、このクラスを継承した派生クラス（例: MyGame）で実装
 */
class Framework {
public:
    /**
     * @brief 基底型を通じて破棄するときも派生型のデストラクタを呼ぶ
     */
    virtual ~Framework() = default;

    /**
     * @brief 初期化後に更新と終了判定を行い、継続するフレームだけ描画する
     * @note 初期化からメインループ、終了処理までを一括で制御する、エンジンのエントリポイントです
     */
    void Run();

    /**
     * @brief システムの初期化
     * @note ウィンドウ、DirectX、入力、オーディオ等の基盤システムをセットアップします
     * 派生クラスでオーバーライドして、ゲーム固有のリソース読み込みなどを追加してください
     */
    virtual void Initialize();

    /**
     * @brief システムの終了処理
     * @note メインループを抜けた後に呼ばれ、各種基盤システムの解放を行います
     */
    virtual void Finalize();

    /**
     * @brief ゲームの更新に使う入力と振動の状態を進める
     * @note Runの終了判定と描画に先立って呼ばれる
     */
    virtual void Update();

    /**
     * @brief 終了要求がなかったフレームの描画を派生クラスに委ねる
     * @note 各ゲーム固有の描画コマンドを積み込むために、必ず派生クラスで実装してください
     */
    virtual void Draw() = 0;

    /**
     * @brief 更新後に終了要求、ウィンドウの終了通知、Escapeの押下（派生側が認めた時だけ）を判定する
     * @return bool終了すべきならtrue
     * @note ウィンドウの閉じるボタンが押されたか、ゲーム内から終了要求があったかを判定します
     */
    virtual bool IsEndRequest() {
        return endRequest_ || winApp_->ProcessMessage() || (input_->TriggerKey(DIK_ESCAPE) && ShouldEndOnEscape());
    }

protected:
    /** @brief Frameworkが所有するウィンドウ、描画と入力の初期化で共有する */
    WinApp* GetWinApp() const {
        return winApp_.get();
    }
    /** @brief Frameworkが所有し各描画システムが共有するDirectX基盤 */
    DirectXCommon* GetDirectXCommon() const {
        return dxCommon_.get();
    }
    /** @brief Frameworkがフレーム更新で状態を読み取る入力サービス */
    Input* GetInput() const {
        return input_.get();
    }
    /** @brief Frameworkが所有する音声再生サービス */
    Audio* GetAudio() const {
        return audio_.get();
    }
    /** @brief デバッグUIのフレーム開始を担うFramework所有のImGui基盤 */
    ImGuiManager* GetImGuiManager() const {
        return imguiManager_.get();
    }
    /** @brief アプリの終了を頼む（次のIsEndRequestでtrueになる） */
    void RequestEnd() {
        endRequest_ = true;
    }
    /** @brief アプリの終了を頼まれているか */
    bool IsEndRequested() const {
        return endRequest_;
    }

private:
    /** @brief 派生側で終了確認を扱わない場合は押した時点で終了する */
    virtual bool ShouldEndOnEscape() {
        return true;
    }
    /** @brief 重かったフレームの記録に添える今の場面の名前 */
    virtual std::string PlaceName() const {
        return std::string();
    }

    /** @brief 素材のpak化だけ行って終わる起動か（ウィンドウを画面に出さない） */
    bool isAssetBuildOnly_ = false;

    // 主要な基盤システム（スマートポインタによる自動管理）

    /** @brief Frameworkが所有するウィンドウ、描画と入力の初期化で共有する */
    std::unique_ptr<WinApp> winApp_;

    /** @brief Frameworkが所有し各描画システムが共有するDirectX基盤 */
    std::unique_ptr<DirectXCommon> dxCommon_;

    /** @brief Frameworkがフレーム更新で状態を読み取る入力サービス */
    std::unique_ptr<Input> input_;

    /** @brief Frameworkが所有する音声再生サービス */
    std::unique_ptr<Audio> audio_;

    /** @brief デバッグUIのフレーム開始を担うFramework所有のImGui基盤 */
    std::unique_ptr<ImGuiManager> imguiManager_;

    /** @brief ビデオプレイヤー管理（必要に応じて初期化/終了） */
    std::unique_ptr<VideoPlayer> videoPlayer_;

    /** @brief 終了リクエストフラグ */
    bool endRequest_ = false;
};

} // namespace engine
