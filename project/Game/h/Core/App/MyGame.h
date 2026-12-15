/**
 * @file MyGame.h
 * @brief Frameworkを継承してゲーム固有の進行（初期化・更新・描画）を記述するファイル
 */
#pragma once
#include "Object3dRenderQueue.h"
#include "BaseScene.h"
#include "EngineConstants.h"
#include "FixedStepClock.h"
#include "Framework.h"
#include "SceneFactory.h"
#include "SmokeTestRunner.h"
#include "GameSmokeTest.h"
#include "SoundAssignEditor.h"
#include "PostProcessOrderEditor.h"
#include <string>
#include <cstdint>
#include <memory>
#include <thread>
namespace engine::game {
class QuitConfirmDialog;
}

namespace engine {
using engine::game::AbstractSceneFactory;
using engine::game::BaseScene;
using engine::game::SceneFactory;

/**
 * @brief ゲーム全体の具体的な進行を管理するクラス
 * @note Frameworkクラスを継承してゲーム固有のライフサイクルを実装します
 * シーンファクトリを用いてシーンを生成してシーン遷移の制御を行います
 */
class MyGame : public Framework {
public:
    /** @brief 確認画面の実体をゲーム側の実装だけで扱う */
    MyGame();
    /** @brief 所有する確認画面の型が確定した場所で破棄する */
    ~MyGame() override;

    /**
     * @brief ゲーム固有の初期化処理
     * @note 基盤システムの初期化後、シーンファクトリの生成や
     * 最初のシーン（タイトルシーン等）のセットアップを行います
     */
    void Initialize() override;

    /**
     * @brief ゲーム固有の終了処理
     * @note 実行中のシーンの解放や、ゲーム全体で使用したリソースの破棄を行います
     */
    void Finalize() override;

    /**
     * @brief ゲーム固有の更新処理
     * @note 現在のシーンの更新処理を呼び出します
     * また、シーンの終了フラグを監視してシーンの切り替え（遷移）を制御します
     */
    void Update() override;

    /**
     * @brief ゲーム固有の描画処理
     * @note 現在のシーンの描画関数を呼び出してモデルやスプライトなどの描画コマンドを積み込みます
     */
    void Draw() override;

private:
    /** @brief 通常プレイの最初の押下だけ終了を保留する */
    bool ShouldEndOnEscape() override;
    /** @brief 今のシーンの名前を返す */
    std::string PlaceName() const override;
    std::jthread motionLoader_; ///< 技の動きを起動の裏で読むスレッド
    std::unique_ptr<game::QuitConfirmDialog> quitConfirmDialog_; ///< シーンをまたいで使う終了確認画面
#ifdef USE_IMGUI
    /** @brief エンジンの状態と描画の切り替えと音量を並べる */
    void DrawEngineStatus();
#endif
#ifdef USE_IMGUI
    /** @brief F8で開くエディタとツールの窓を描く */
    void DrawEditorHubWindow();
#endif
#ifdef USE_IMGUI
    /** @brief どの場面でも使えるエディタの開閉を受け付けて描く */
    void UpdateEditors();
#endif
    /** @brief ゲームを1回分進める（Updateが速回しの時に何回か呼ぶ） */
    void UpdateOnce();
    /** @brief シーン生成を担う抽象ファクトリのスマートポインタ */
    std::unique_ptr<AbstractSceneFactory> sceneFactory_;
    /** @brief F8で開閉するエンジン共通の実行時診断パネルを表示しているか */
    bool showEngineDiagnostics_ = false;
    uint32_t lastDrawnObjects_ = 0; ///< 前のフレームに描いた3Dの物の数（診断パネルに出す）
    uint32_t lastCulledObjects_ = 0; ///< 前のフレームに画面外なので描かなかった3Dの物の数
    engine::graphics::Object3dRenderQueue::Stats lastQueueStats_ {}; ///< 前のフレームに並べて描いた配置物の数（命令の数・まとめ描きの数）
    bool fastSmokeTest_ = false; ///< 自動テストを速回ししているか（--realtimeなしで起動した時）
    /** @brief 効果音・BGMの割り当て画面（F8のパネルから開く） */
    engine::game::SoundAssignEditor soundAssignEditor_;
    /** @brief 画面全体へ掛けるエフェクトの順番を変えるエディタ（post_process.json） */
    engine::editor::PostProcessOrderEditor postProcessEditor_;
    bool showPostProcessEditor_ = false; ///< 画面の効果の順番のエディタを開いているか
    std::string configReloadStatus_; ///< 設定ファイルを全部読み直した結果の知らせ（F8に出す）
    /** @brief 音の割り当て画面を表示しているか */
    bool showSoundAssignEditor_ = false;
    /** @brief 自動テストプレイ（--smoke-testで起動した時だけ動く） */
    SmokeTestRunner smokeTest_;
    game::GameSmokeTest gameSmokeTest_ { smokeTest_ }; ///< ゲーム固有のテスト手順
    /** @brief 描画が遅れた時に遅れた分だけ更新を回すための時計 */
    engine::FixedStepClock frameClock_ { engine::engineConstants::kFrameDeltaTime };
};

} // namespace engine
