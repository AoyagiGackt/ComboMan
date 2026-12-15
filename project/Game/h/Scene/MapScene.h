/**
 * @file MapScene.h
 * @brief ローグライトのフロア選択マップシーンを定義するファイル
 */
#pragma once
#include "Audio.h"
#include "BaseScene.h"
#include "Camera.h"
#include "DirectXCommon.h"
#include "FontRenderer.h"
#include "ImGuiManager.h"
#include "Input.h"
#include "Model.h"
#include "ModelCommon.h"
#include "PauseMenu.h"
#include "Object3d.h"
#include "Object3dCommon.h"
#include "Player.h"
#include "RunData.h"
#include "ShadowManager.h"
#include "Skydome.h"
#include "SpriteCommon.h"
#include "StageLiberation.h"
#include <memory>
#include <vector>
namespace engine::game {

/** @brief マップの入口へ出入りする演出の調整値（map_portal_motion.json） */
struct PortalMotionTuning {
    float alignSeconds = 0.2f; ///< 入口の前へ寄る秒数
    float enterSeconds = 0.6f; ///< 入口へ入る秒数
    float exitSeconds = 0.7f; ///< 入口から出てくる秒数
    float depth = 1.0f; ///< 入口の奥へ下がる距離
    float smallScale = 0.55f; ///< 奥にいる時の大きさの割合
    float faintAlpha = 0.0f; ///< 奥にいる時の濃さ
    float glowStrength = 0.8f; ///< 出入りの途中で入口を光らせる強さ（0〜1）
    Vector4 glowColor = { 1.0f, 0.95f, 0.7f, 1.0f }; ///< 入口を光らせる色
};
using engine::Audio;
using engine::DirectXCommon;
using engine::Input;
using engine::graphics::Camera;
using engine::graphics::ImGuiManager;
using engine::graphics::Model;
using engine::graphics::ModelCommon;
using engine::graphics::Object3d;
using engine::graphics::Object3dCommon;
using engine::graphics::ShadowManager;
using engine::graphics::Skydome;
using engine::graphics::SpriteCommon;

/**
 * @brief プレイヤーを動かして入口を選ぶステージハブシーン
 */
class MapScene : public BaseScene {
public:
    /** @brief シーンの初期化スプライト・フォント・マップ定義を構築する */
    void Initialize(DirectXCommon* dxCommon, Input* input, Audio* audio) override;
    /** @brief リソースを解放する */
    void Finalize() override;
    /** @brief 入力によるノード選択と遷移判定を更新する */
    void Update() override;
    /** @brief マップノードと現在選択状態を描画する */
    void Draw() override;

    // 床と背景のビルはResources/Levels/map.jsonに置き、F2のステージエディタで編集する
    std::string GetEditorLevelPath() const override {
        return "Resources/Levels/map.json";
    }
    /** @brief マップシーンが持つモデルの共通設定、エディタが置いた配置物のモデルを作る時に使う */
    engine::graphics::ModelCommon* GetEditorModelCommon() override {
        return modelCommon_.get();
    }
    /** @brief マップのゲームの視点のカメラ、エディタを開いている間は編集の視点として動かす */
    engine::graphics::Camera* GetEditorCamera() override {
        return camera_.get();
    }
    /** @brief エディタ表示中（移動停止中）もカメラ移動に合わせて空とプレイヤーと入口ポータルの行列更新する */
    void RefreshVisualTransformsForEditor() override;
    /**
     * @brief チュートリアルへ入る準備をする（入る前の持ち物を覚え、チュートリアルの印を立てる）
     * @note 画面の切り替えはしない、マップの入口と、バグ探しの自動テストプレイの両方から呼ぶ
     */
    static void BeginTutorial();

private:
    static constexpr const char* kLayoutName = "map"; ///< 配置を保存するUILayoutの名前（F2で動かした値はResources/Config/UI/map.json）

    /** @brief Initialize()の下請け フォントと解放演出とポーズ画面を初期化する */
    void InitializeUiSprites();
    /** @brief Initialize()の下請け 描画基盤(Common類・シャドウ・カメラ)とプレイヤーを初期化する */
    void InitializeRenderFoundationAndPlayer();
    /** @brief Initialize()の下請け 地面ブロック・ステージ入口ポータル・街並み背景を初期化する */
    void InitializeStageObjects();
    /** @brief Initialize()の下請け フロア構成を組み、現在のフロアに応じた開始位置へプレイヤーを置く(クリア済みならCLEARへ遷移) */
    void InitializeFloorsAndStartPosition();
    /** @brief Initialize()の下請け ステージをクリアして戻ってきた時だけ、クリアした入口の解放演出を始める */
    void StartLiberationIfPending();
    /** @brief クリアした入口の番号を渡して解放演出を始める（次の入口が無ければ光るだけ） */
    void StartLiberation(int clearedIndex);

    /** @brief Update()の下請け 入力でプレイヤーを動かして通路の端で止めた位置を返す */
    Vector3 MovePlayer();
    /** @brief Update()の下請け 解放演出を進め、その間はプレイヤーをその場で待機させた位置を返す */
    Vector3 HoldPlayerForLiberation();
    /** @brief プレイヤーに一番近い入口を選択中にして選択が変わったら音を鳴らす */
    void SelectNearestPortal(const Vector3& playerPos);
    /** @brief 選択中の入口の前で決定したらそのマスへ進む（まだ届いていないマスなら何もしない） */
    void EnterSelectedStage(int curFloor);
    /** @brief Update()の下請け 入口の位置・大きさ・色を更新する（選択中・クリア済み・まだ行けない入口、解放演出の光） */
    void UpdatePortals(int curFloor);

    /** @brief Draw()の下請け 街並み・地面ブロックのシャドウマップパスを描画する */
    void DrawShadowPass();
    /** @brief Draw()の下請け 背景・街並み・地面ブロック・入口ポータル・プレイヤーを3D描画する */
    void DrawWorld();
    /** @brief Draw()の下請け 各ステージ入口ポータルの上に番号ラベルと決定の案内を描画する */
    void DrawStagePortalLabels(int floor);
    /** @brief 入口の上に名前を、選んでいれば決定の案内も、入口の中央にそろえて出す */
    void DrawPortalLabel(const std::wstring& label, float screenX, float scale, bool selected);
    /** @brief 操作説明を、ほかの案内と同じ板と影付きの文字で出す（明るい背景でも読めるように） */
    void DrawHintPanel(const std::wstring& text, const Vector2& position, float scale, const Vector4& color);
    /** @brief 選択中ノードの説明パネル（右側）を描画する */
    void DrawSelectedNodeInfo(int curFloor, RunData::NodeType hoveredNode);
    /**
     * @brief 右側の説明パネルに見出しと説明を出す（説明は全角スペースで2行に折り返す）
     * @param title 見出し
     * @param desc  説明
     */
    void DrawInfoPanel(const std::wstring& title, const std::wstring& desc);

    /** @brief チュートリアルの入口があるか（game_rules.jsonのtutorialLevelPathが空なら無い） */
    bool HasTutorialPortal() const {
        return tutorialPortal_ != nullptr;
    }
    /** @brief Initialize()の下請け チュートリアルの入口を作る */
    void InitializeTutorialPortal();
    /** @brief Initialize()の下請け チュートリアルから戻ってきた時に、持ち物と体力を入る前に戻して入口から出る */
    void ReturnFromTutorialIfNeeded();
    /** @brief チュートリアルへ入る（入る前の持ち物を覚えておき、戻った時に戻す） */
    void EnterTutorial();
    /** @brief チュートリアルの入口の位置・大きさ・色を更新する */
    void UpdateTutorialPortal();
    /** @brief チュートリアルの入口の上に名前と決定の案内、選んでいる時は説明を出す */
    void DrawTutorialPortalLabel();
    /** @brief 入口の番号から位置を返す（kTutorialPortalIndexならチュートリアルの入口） */
    float PortalX(int index) const;
    static constexpr int kTutorialPortalIndex = -2; ///< 入口の出入りの演出でチュートリアルの入口を指す番号

    /** @brief 入口の出入りを始める */
    void StartPortalMotion(int index, bool entering);
    /** @brief 入口の出入りを入力なしで進める */
    Vector3 UpdatePortalMotion();
    /** @brief 入口の出入りの演出の段階（演出の間は操作を受けない） */
    enum class PortalMotion { kNone, kExiting, kEntering, kTransitioning };
    PortalMotion portalMotion_ = PortalMotion::kNone;
    int motionPortalIndex_ = -1;
    float portalMotionTimer_ = 0.0f;
    PortalMotionTuning portalTune_; ///< 入口の出入り演出の調整値（マップを開くたびに読み直す）
    Vector3 portalMotionStart_ = {};
    bool playerVisible_ = true;

    DirectXCommon* dxCommon_ = nullptr;
    Input* input_ = nullptr;
    Audio* audio_ = nullptr;

    std::unique_ptr<SpriteCommon> spriteCommon_;

    std::unique_ptr<ModelCommon> modelCommon_;
    std::unique_ptr<Object3dCommon> objectCommon_;
    std::unique_ptr<ShadowManager> shadowManager_;
    std::unique_ptr<Camera> camera_;
    std::unique_ptr<Skydome> skydome_;
    std::unique_ptr<Player> player_;
    Model* blockModel_ = nullptr; // 入口ポータルの見た目（実体はModelManagerが所有・共有する）
    std::vector<std::unique_ptr<Object3d>> portalObjects_;
    std::unique_ptr<Object3d> tutorialPortal_; ///< チュートリアルの入口（無ければnullptr）
    bool tutorialSelected_ = false; ///< チュートリアルの入口の前にいるか

    FontRenderer fontRenderer_;
    StageLiberation liberation_; ///< クリアして戻ってきた時の解放演出
    PauseMenu pauseMenu_; ///< Pauseキーで開く一時停止画面（音量・全画面の切り替えの案内・コマンド表、退出項目はタイトルへ戻る）

    // マップ定義floors_[floor][col] = NodeType
    std::vector<std::vector<RunData::NodeType>> floors_;
    // このマップを開いた時点の入口配置を保持する
    std::vector<float> stageWorldX_;

    // 選択状態
    int selectedCol_ = 0;
};

} // namespace engine::game
