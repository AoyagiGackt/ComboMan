/**
 * @file GamePlayScene.h
 * @brief メインの戦闘シーン（ローグライト／サンドボックス両対応）
 */
#pragma once
#include "WeaponCombatEffects.h"
#include <cstdint>
// 乱数の種を共通の窓口から取得する
#include "RandomSeed.h"
#include "HudLayer.h"

// 標準ライブラリ
#include <array>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

// エンジンシステム・基盤
#include "Audio.h"
#include "BaseScene.h"
#include "Camera.h"
#include "CameraRig.h"
#include "PathTrack.h"
#include "DirectXCommon.h"
#include "ImGuiManager.h"
#include "Input.h"
#include "Model.h"
#include "ModelCommon.h"
#include "Object3dCommon.h"
#include "ShadowManager.h"
#include "Sprite.h"
#include "SpriteCommon.h"
#include "SrvManager.h"

// ゲームロジック・オブジェクト
#include "BladeFlashEffect.h"
#include "CameraShaker.h"
#include "Collision.h"
#include "ElementEffect.h"
#include "EnemyEntity.h"
#include "AllyBoss.h"
#include "EnemyRegistry.h"
#include "FontRenderer.h"
#include "GlassShatterEffect.h"
#include "ImageFilter.h"
#include "FinalBossHud.h"
#include "GamePlaySceneTypes.h"
#include "FinisherEffects.h"
#include "LevelLoader.h"
#include "MeshSliceEffect.h"
#include "Object3d.h"
#include "Player.h"
#include "RenderTexture.h"
#include "SceneEditor.h"
#include "SceneShared.h"
#include "Skydome.h"
#include "SpaceDistortionEffect.h"
#include "PostProcessStack.h"
#include "TimeManager.h"
#include "StageEditorTypes.h"
#include "UIMenu.h"
namespace engine::graphics {
class GrayscaleEffect;
class HsvFilter;
class ParticleManager;
}

namespace engine::game {

// 中身を読まずに名前だけ使う部品（cppで作り、使うcppだけがヘッダーを読む）
class GamePlayBugWatcher;
class BossBattleDirector;
struct BossFrameOutput;
struct ComboGuideStyle;
struct ComboGuideLine;
class ScreenBanner;
class StageIntro;
class StageControlsGuide;
class PlayerDefeat;
class BossExecution;
class FinalBossBattle;
class WeaponFatigueTracker;
class HitEscalation;
class SwingGrab;
class ClearFinish;
class ResultBackdrop;
class PauseMenu;
class ComboMotionEditor;
class KickedBombPool;
class ThrownWeaponPool;
class ScriptEffectReceiver;
class MeleeBladeSweep;
class ComboFeelDirector;
class StyleMeter;
struct BombPayload;
struct WeaponFinisherData;
struct MonsterTraitData;
using engine::AABB;
using engine::Audio;
using engine::Collision;
using engine::DirectXCommon;
using engine::Input;
using engine::TimeManager;
using engine::graphics::BladeFlashEffect;
using engine::graphics::Camera;
using engine::graphics::GlassShatterEffect;
using engine::graphics::GrayscaleEffect;
using engine::graphics::HsvFilter;
using engine::graphics::ImageFilter;
using engine::graphics::ImGuiManager;
using engine::graphics::MeshSliceEffect;
using engine::graphics::Model;
using engine::graphics::ModelCommon;
using engine::graphics::Object3d;
using engine::graphics::Object3dCommon;
using engine::graphics::ParticleManager;
using engine::graphics::RenderTexture;
using engine::graphics::ShadowManager;
using engine::graphics::Skydome;
using engine::graphics::SpaceDistortionEffect;
using engine::graphics::PostProcessStack;
using engine::graphics::Sprite;
using engine::graphics::SpriteCommon;
using engine::graphics::SrvManager;

class GamePlaySceneInitializer;

/**
 * @brief メインステージの戦闘、進行、演出、描画を統括する
 *
 * プレイヤーと敵のゲーム進行を調停して個別システムの更新結果を描画パスへ渡す
 */
class GamePlayScene : public BaseScene {
    friend class GamePlaySceneInitializer;

public:
    /** @brief 中身を隠した部品を作る（部品のヘッダーを読むcppで作る） */
    GamePlayScene();
    /** @brief 中身を隠した部品を片付ける（部品のヘッダーを読むcppで消す） */
    ~GamePlayScene() override;
    /**
     * @brief シーンで使用するゲーム実体と描画資源を初期化する
     * @param dxCommon DirectXの共通処理
     * @param input 入力管理
     * @param audio 音声管理
     */
    void Initialize(DirectXCommon* dxCommon, Input* input, Audio* audio) override;
    /** @brief シーン固有の演出資源と登録済みコールバックを破棄する */
    void Finalize() override;
    /** @brief ゲーム進行、戦闘、カメラ、演出を更新する */
    void Update() override;
    /** @brief 3Dワールドと画面UIを描画する */
    void Draw() override;
    /**
     * @brief ポストエフェクト対応の有無を返す
     * @return 常にtrue
     */
    bool SupportsPostEffects() const override {
        return true;
    }
    /** @brief 武器を選ぶ画面（入れ替え・合体の主軸、とどめの前も含む）でゲームを止めているか */
    bool IsWaitingForMenuChoice() const override {
        return IsWeaponChoiceOpen();
    }
    /** @brief 一時停止中かやられた後のメニューの様子（自動テストプレイがメニューを順に開いて調べるのに使う） */
    MenuTourState GetMenuTourState() const override;

    /** @brief 本編のプレイヤー、エディタの試し遊びとトリガーの判定がこの位置と見た目を使う */
    Player* GetEditorPlayer() const override {
        return player_.get();
    }

    /**
     * @brief ステージエディタが読み書きするレベルファイルを返す
     * @return レベルJSONのパス（game_rules.jsonのlevelPathsから現在フロアに対応するもの）
     */
    std::string GetEditorLevelPath() const override;
    /**
     * @brief ステージ配置物の生成に使用するモデル共通処理を返す
     * @return シーンが所有するモデル共通処理
     */
    ModelCommon* GetEditorModelCommon() override {
        return modelCommon_.get();
    }
    /**
     * @brief ステージエディタの表示と操作に使用するカメラを返す
     * @return シーンが所有するカメラ
     */
    Camera* GetEditorCamera() override {
        return camera_.get();
    }
    /**
     * @brief エディタ配置敵の演出に使用するパーティクル管理を返す
     * @return 共有パーティクル管理
     */
    ParticleManager* GetEditorParticleManager() override {
        return pm_;
    }
    /** @brief 編集中にプレイヤーの表示座標を現在位置へ同期する */
    void RefreshVisualTransformsForEditor() override;

    /** @brief StageEditorへ配置済みの敵（武器持ち雑魚・ボス）をenemy_/weaponEnemies_へ結び付ける */
    void OnEditorLevelLoaded() override;
    /**
     * @brief StageEditorの戦闘対象一覧とweaponEnemies_を同期する（毎フレーム呼ぶ）
     * @note spawn_pointが後から出した敵を取り込み、無効化された敵を外す、既存の項目はHP・奪取状態を保つ
     */
    void SyncCombatEnemies();
    /** @brief エディタが配置物の実体を作り直していたら、ボスとロック対象を含む参照を取得し直す */
    void SynchronizeEditorReferences() override;
    /** @brief 配置されたボスを取得して新しい実体の時だけ初期のHPと色を設定する */
    void BindEditorBoss();
    /** @brief 現在参照しているボス実体の識別番号 */
    uint64_t bossInstanceId_ = 0;

    /** @brief クリアの決め演出を確認用に始める（剣の演出を使う、ランの結果やセーブには反映しない） */
    void TriggerGlassShatterTest();
    /** @brief デバッグ用にその場でクリアする（進行度を進め、マップで解放演出を見せる） */
    void TriggerDebugClear();
    /** @brief ボスを倒さずにクリアの決め演出を始める（previewOnlyなら進行とセーブに反映しない） */
    void StartDebugClear(bool previewOnly);

    /**
     * @brief 画面左下のキー一覧に足す本編だけの行
     * @return シーン調整パネルのホットキー文字列
     */
    const char* GetHotkeyOverlayExtra() const override {
        return "F3: シーン調整パネル\nF6: コンボ演出の調整\nF7: モーションエディタ";
    }

private:
    /** @brief このシーンの描画先で武器の戦闘演出を組み立てる */
    WeaponCombatEffects WeaponEffects();
    static constexpr const char* kSceneName = "GAMEPLAY"; ///< scene_flow.jsonのキー（SceneFactoryの登録名と同じ）
    static constexpr const char* kLayoutName = "gameplay"; ///< 画面UIの配置を引く名前（F2のエディタで動かした値はResources/Config/UI/gameplay.jsonに保存される）
    static constexpr float kCenterFactor = 0.5f; ///< 文字を左右の中央にそろえる時に幅へ掛ける割合

    // シーンの中で使う状態の構造体（定義はGamePlaySceneTypes.h）
    using FinisherTarget = gamePlayScene::FinisherTarget;
    using StageBounds = gamePlayScene::StageBounds;
    using AllyDevice = gamePlayScene::AllyDevice;
    using StealTarget = gamePlayScene::StealTarget;
    using MonsterTraitState = gamePlayScene::MonsterTraitState;
    using WeaponEnemyEntry = gamePlayScene::WeaponEnemyEntry;
    using WeaponEnemyHit = gamePlayScene::WeaponEnemyHit;
    using EnemyBullet = gamePlayScene::EnemyBullet;
    using EnemyVolleyShot = gamePlayScene::EnemyVolleyShot;
    using BossWave = gamePlayScene::BossWave;
    using GhostEntry = gamePlayScene::GhostEntry;
    using RoomClearWatch = gamePlayScene::RoomClearWatch;


    /** @brief シーンが所有するゲーム実体、描画資源、演出を責務順に初期化する */
    void InitializeCoreSystems();
    /** @brief InitializeCoreSystems()の下請け 描画基盤(Common類・シャドウ・カメラ)とスカイドームを初期化する */
    void InitializeRenderFoundation();
    /** @brief InitializeCoreSystems()の下請け レンダーテクスチャとクリア演出用オーバーレイスプライトを初期化する */
    void InitializeRenderTargetsAndOverlays();
    /** @brief InitializeCoreSystems()の下請け パーティクル・水面・武器スロットHUDを初期化する */
    void InitializeParticlesAndHud();
    /** @brief InitializeCoreSystems()の下請け 残像用オブジェクト・シーンエディタ・画面演出エフェクトを初期化する */
    void InitializeGhostEditorAndEffects();
    // シャドウマップ描画パス
    void DrawShadowPass();
    /** @brief 装備中の武器の推奨ルートか今のコンボの進み具合を板に載せて描く（武器を装備している時だけ呼ぶ） */
    void DrawComboGuide(const ComboGuideStyle& style);
    /** @brief 今のコンボの段と空中かどうかに合う次の一手の案内を返す */
    ComboGuideLine NextComboHint(const ComboGuideStyle& style, int step, int maxStep, bool hasLauncher) const;
    // スタイルランクとコンボ数のUI描画
    void DrawStyleUI();
    /** @brief テストシーンと共通の武器スロットUIを初期化する */
    void InitializeWeaponSlotHud();
    /** @brief 武器スロットUIの選択状態と演出を更新する */
    void UpdateWeaponSlotHud();
    /** @brief 武器スロットUIを描画する */
    void DrawWeaponSlotHud();
    /** @brief プレイヤーの進行位置に対応する操作目標を描画する */
    void DrawStageGuide();
    /** @brief 満杯時の武器交換入力を処理する */
    void UpdateWeaponExchange();
    /** @brief 満杯時の武器交換画面を描画する */
    void DrawWeaponExchange();
    /** @brief 一時停止メニューの初期化（退出項目はステージセレクトへ戻る） */
    void SetupPauseMenu();
    /** @brief 道中の武器敵を更新し攻撃と武器奪取を処理する */
    void UpdateWeaponEnemies();
    /** @brief 武器を奪った結果に応じた後処理（新しく増えたら通知、持っている武器なら覚醒ゲージへ） */
    void ApplyWeaponAcquireResult(WeaponManager::AcquireResult result);
    /** @brief 火の付いた爆弾の残り時間と点滅を進め、時間が来た物はその場で爆発させる */
    void UpdateLitBombFuses();
    /** @brief 壊せる物だと分かるよう色を脈動させる（壁は目印の色との間を行き来させる） */
    void PulseBreakableColor(BreakableRef& barrel, const BreakableSettings& desc);
    /** @brief このフレームの近接・固有技のどれかが壊せる物に当たったか */
    bool IsBreakableHit(const BreakableRef& barrel, const AABB& barrelBounds);
    /** @brief レベルに配置された壊せる物（kind=="breakable"）のヒット判定・爆発ダメージ・演出を処理する */
    void UpdateExplosiveBarrels();
    /** @brief 再命中で爆発までの猶予が延びないよう初回だけ点火する */
    bool LightBombFuse(const BreakableRef& barrel, float dirX);
    /** @brief 導火線と攻撃による破壊で同じ位置に爆風と演出を出す */
    void DestroyBreakableInPlace(const BreakableRef& barrel);
    /** @brief 爆風の有無に応じて破壊演出をまとめて出す */
    void EmitBreakableDestructionEffect(const Vector3& position, const Vector3& footPosition, float radius);
    /** @brief 敵の攻撃の範囲に掛かった置いてある爆弾を、敵から離れる向きへ転がす（転がせない時はその場で爆発させる） */
    void RollBombsHitByEnemy(const AABB& range, float attackerX);
    /** @brief 歩いて触れた敵に爆弾を持たせ持てない時は転がす */
    void RollBombsBumpedByEnemies();
    /** @brief 身構えた敵の投擲と被弾による落下を扱う
     * @param dt 敵の経過秒数
     */
    void UpdateEnemyBombCarry(float dt);
    /** @brief 攻撃を当てた爆弾を吹き飛ばす（吹き飛ばせない物・飛ばす枠が無い時はfalse） */
    bool TryKickBomb(const BreakableRef& barrel, const BreakableSettings& settings, const BombPayload& payload);
    /** @brief 爆風の範囲にいるプレイヤーと敵へダメージを与える */
    void ApplyBombBlast(const Vector3& position, const BombPayload& payload);
    /** @brief 生きている敵の当たり判定のどれかに球が重なったか */
    bool BombTouchesEnemy(const Vector3& position, float radius) const;
    /** @brief 飛んでいる爆弾を進めぶつかった爆弾を爆発させる */
    void UpdateKickedBombs();
    /** @brief プレイヤーから見て対象の向こう側の向き（真上や真下で決まらない時は向いている方） */
    float AwayFromPlayerDirX(const Vector3& position) const;
    /** @brief 壊した壁をプレイヤーの反対側へ吹き飛ばす（飛ばす枠が無い時はfalse） */
    bool LaunchBrokenWall(const BreakableRef& wall, const BreakableSettings& settings);
    /** @brief 飛んでいる壁の箱に重なった敵を、まだ巻き込んでいなければダメージを与えて吹き飛ばす */
    void SweepEnemiesWithWall(const AABB& box, float dirX, std::vector<const void*>& alreadyHit);
    /** @brief その位置へボスを動かすと壁にめり込むか */
    bool IsBossBlockedAt(const Vector3& position) const;
    /** @brief 武器を選ぶ画面（入れ替え・合体の主軸）を出してゲームを止めるか（空中で取った時は着地を待つ） */
    bool IsWeaponChoiceOpen() const;
    /** @brief とどめの演出の前に合体の主軸を選ぶ必要があれば、選ぶ画面を開く（開いたらtrue） */
    bool OpenPreExecutionChoice();
    /** @brief 足元の高さfootYでfromX〜toXを通る時、頭が天井や足場の下面に当たるまでに上がれる高さ（無ければ大きな値） */
    float BossHeadroom(float fromX, float toX, float footY) const;
    /** @brief ボスとプレイヤーの間に壁や閉じた扉が無いか */
    bool BossCanSeePlayer() const;
    /** @brief 敵とプレイヤーの間に、壁や閉じた扉があるか（敵の体の高さで横に細い箱を通して調べる、低い段差は数えない） */
    bool IsWallBetweenEnemyAndPlayer(const Vector3& enemyPosition) const;
    /** @brief ひるみと第2段階に入った瞬間の演出を出す（第2段階ではまわりを押し返す時間も始める） */
    void EmitBossPhaseEffects(const BossFrameOutput& output, const Vector3& bossPosition);
    /** @brief ボスが身構えている間だけ一定の間隔で予告の輪を出す */
    void EmitBossWarning(float dt, const BossFrameOutput& output, const Vector3& bossPosition);
    /** @brief 進行役が出すと決めた弾・衝撃波・着地・渦を場に出す */
    void ReleaseBossMoves(float dt, const BossFrameOutput& output, const Vector3& bossPosition);
    /** @brief 走っているボスの足元の演出と体当たりを進める（当たったら進行役へ知らせる） */
    void UpdateBossRush(float dt, const BossFrameOutput& output, const Vector3& bossPosition);
    /** @brief ボス戦の進行役を1フレーム進め、起きたことに合わせて演出と当たり判定を出す */
    void UpdateStageBoss(float dt);
    /**
     * @brief 第2段階の咆哮の気迫で、範囲にいるプレイヤーをボスから離れる向きへ押し返す
     * @param dt 1フレームの秒数
     * @param bossPosition ボスの位置
     */
    void PushPlayerByBossPressure(float dt, const Vector3& bossPosition);
    /** @brief 画面下の体力バーと名乗りの表示を更新する */
    void UpdateStageBossHud(float dt);
    /** @brief ボスの叩きつけの範囲（第2段階で広がる） */
    float BossSlamRadius() const;
    /** @brief 当てた攻撃でボスが吹き飛んだりのけぞったりするか（ステージボスはひるんでいる間だけ） */
    bool BossReactsToHits() const;

    // ── 武器ごとの締めの動作（GamePlaySceneFinishers.cpp） ──
    /** @brief 締めの動作で狙える生きた敵を集める（ボスと道中の敵） */
    std::vector<FinisherTarget> CollectFinisherTargets() const;
    /**
     * @brief 締めの動作のダメージを与え、吹き飛ばしてよいかを返す（ボスはひるんでいる間だけtrue）
     * @param weapon 当てた武器、ボスに当てた時はとどめの型と姿勢をこの武器で決める
     */
    bool DamageByFinisher(const FinisherTarget& target, float damageMult, float weaponDamage, WeaponType weapon);
    /** @brief 今持っている武器の威力 */
    float CurrentWeaponDamage() const;
    /** @brief 投げる武器（斧）の威力 */
    float ThrownWeaponDamage() const;
    /** @brief 地上コンボの最後の段が当たった瞬間なら、締めの動作を出すと覚える（毎フレーム、プレイヤーの更新の後に呼ぶ） */
    void UpdateWeaponFinisher();
    /** @brief 覚えておいた締めの動作を出す（ボスへの通常の当たりの処理の後に呼ぶ） */
    void ApplyPendingWeaponFinisher();
    /** @brief プレイヤーがその位置に立てるか（体が壁にめり込まず、足元に床がある） */
    bool CanPlayerStandAt(const Vector3& position) const;
    /** @brief プレイヤーを今の位置から横へその位置まで動かす通り道に、壁や閉じた扉があるか（瞬間移動で壁を抜けないように） */
    bool IsPlayerPathBlocked(const Vector3& position) const;
    /** @brief プレイヤーをfromから横へtoまで動かす通り道に、壁や閉じた扉があるか（高さはtoで見る） */
    bool IsPlayerSweepBlocked(const Vector3& from, const Vector3& to) const;
    /** @brief プレイヤーがfromからtoへ動いた間に、体の高さにある壁や閉じた扉の真ん中を横切ったか */
    bool DidPlayerCrossWall(const Vector3& from, const Vector3& to) const;
    /** @brief 敵をfromから横へtoまで動かす通り道に、壁や閉じた扉があるか（halfWidthは敵の体の幅の半分） */
    bool IsEnemyPathBlocked(const Vector3& from, const Vector3& to, float halfWidth) const;
    /** @brief 前方の箱に重なる敵へ関数を呼ぶ */
    void ForEachTargetInFront(float length, float halfHeight, const std::function<void(const FinisherTarget&)>& visit);
    /** @brief 槍: 前へ長く突き当たった敵を横へ突き飛ばす */
    void FinishThrust(const WeaponFinisherData& data);
    /** @brief ハンマー: 地面を叩き、周りの敵を衝撃波で浮かせて崩す */
    void FinishShockwave(const WeaponFinisherData& data);
    /** @brief 大剣: 前へ振り下ろして浮いている敵は地面へ叩きつけ、地上の敵は長く止める */
    void FinishSlamDown(const WeaponFinisherData& data);
    /** @brief 鎌: 回りながら周りの敵を手元へ引き寄せる */
    void FinishPullSpin(const WeaponFinisherData& data);
    /** @brief 短剣: 前にいる一番近い敵の背後へ回り込む */
    void FinishWarpBehind(const WeaponFinisherData& data);
    /** @brief 斧: 前へ投げ貫通して戻ってくる */
    void FinishThrow(const WeaponFinisherData& data);
    /** @brief 投げる武器の見た目を用意する（シーンの初期化で1回） */
    void InitializeThrownWeapons();
    /** @brief 投げた武器を進め、当たった敵にダメージを与える（毎フレーム呼ぶ） */
    void UpdateThrownWeapons();
    /** @brief その位置に立つと壁の中か（足元の床は数えない） */
    bool IsSolidAt(const Vector3& position) const;
    /** @brief 左上にステージ名の見出しを描画する */
    void DrawWeaponListPanel();
    /** @brief ボス・道中の武器敵の頭上HPバーの位置と色を更新する（BattleTestSceneのダミーHPバーと同じ体裁） */
    void UpdateEnemyHpBars();
    /** @brief 左下のプレイヤーHPゲージの位置と色を更新する */
    void UpdatePlayerHpBar();
    // ローグライトのHP/フロア情報HUD描画
    void DrawRogueliteHUD();
    // モデル共通描画設定（PSO/ルートシグネチャ）の適用
    void SetupModelRenderState();
    // ポストエフェクト適用中かで描画先RTVを切り替える
    D3D12_CPU_DESCRIPTOR_HANDLE GetActiveRTVHandle() const;
    /** @brief いまの描画先がバックバッファか（ポストエフェクトを使わずに直接画面へ描いているか） */
    bool IsDrawingToBackBuffer() const;
    // メインレンダーターゲットのセットアップ
    void SetupMainRenderTarget();
    // カメラ位置・回転の移動平均によるスムージング
    void UpdateCameraSmoothing();
    // SceneEditor用の編集コンテキストを構築
    SceneEditor::EditContext BuildEditContext();

    // クリア演出（結果表示）の状態更新表示中ならtrue
    bool UpdateClearState();
    /** @brief 一時停止・開始演出・操作説明・モーションの編集のうちゲームを止める物を進める（止めている間はtrueで以降の更新を飛ばす） */
    bool UpdateBlockingScreens();
    /** @brief 自動テストプレイの監視と頼みを処理する（やられかクリアを始めたらtrueで以降の更新を飛ばす） */
    bool UpdateAutoTestRequests();
    /** @brief ラスボスの演出・とどめ・武器の選択のうち戦闘を止める物を進める（止めている間はtrueで以降の更新を飛ばす） */
    bool UpdateCombatInterruptions();
    /** @brief 戦闘の結果が決まった後の粒・斬撃・画面のゆがみと割れを進める */
    void UpdateCombatVisuals(float dt);
    /** @brief 体力が尽きていたら記録を残してやられ演出を始める（始めたらtrue） */
    bool UpdatePlayerDeath();
    // 戦闘ロジック全体の更新
    void UpdateCombat();
    /** @brief 地形コライダー全体からステージの表示範囲を求める */
    StageBounds GetStageBounds();
    /** @brief ステージ開始演出を始める（最初にレベルを読み込んだ時に1回） */
    void StartStageIntro();
    /** @brief 開始演出の間の1フレーム（操作・HUD・敵を止め、カメラだけ演出に合わせて動かす） */
    void UpdateStageIntro();
    // ── ラスボス戦（GamePlaySceneFinalBoss.cpp） ──
    /** @brief ラスボス戦のレベルを開いているか（最後のステージをクリアしてからラスボスを倒すまで） */
    bool IsFinalBossMode() const;
    /** @brief ラスボス戦の進行役を用意する（Initializeの最後に、ラスボス戦の時だけ） */
    void InitializeFinalBoss();
    /** @brief 演出の途中でプレイヤーの操作を止めている間の1フレーム（止めていなければfalse） */
    bool UpdateFinalBossCinematic();
    /** @brief 闘技場のカメラにする（やられ演出の間は使わない、使ったらtrue） */
    bool UpdateArenaCamera();
    /** @brief 闘技場の刀を画面内の目印と画面端の方向矢印で案内する */
    void DrawArenaWeaponStealPrompt(const Vector3& position, bool selected, float promptScale, const Vector4& promptColor);
    /** @brief ラスボスの攻撃の判定をプレイヤーへ当てる（当たったらtrue、回避中・無敵中は当たらない） */
    bool StrikePlayerFromBoss(const AABB& box, const Vector3& effectPosition, int damage);
    /** @brief プレイヤーのやられ演出を始める（ラン中にHPが尽きた時に1回） */
    void StartPlayerDefeat();
    /** @brief やられ演出の間の1フレーム（操作・HUD・敵を止め、カメラだけ演出に合わせて動かして見せ終えたら選ばれた行き先（同じステージ／マップ）へ） */
    void UpdatePlayerDefeat();
    /** @brief とどめの演出に映り込む物を片付ける（ロックオン・投げた武器・残像） */
    void ClearCombatForExecution();
    /** @brief 膝をついたボスへのとどめの演出を始める（始められない時はfalseを返して従来の吸い寄せで奪う） */
    bool TryStartBossExecution();
    /** @brief とどめの演出の間の1フレーム（操作・敵を止め、演出・切り分け・カメラだけを進め、終わったら武器を渡す） */
    void UpdateBossExecution();
    /** @brief ボスに近接武器を当てた事を覚える（倒した後の当たりは数えない、とどめの型と姿勢をこの武器で決める） */
    void RecordBossMeleeHit(WeaponType weapon);
    /** @brief 自動テストの頼みで、ステージのボスの体力を1にしてプレイヤーをボスの手前へ移す（とどめの型を武器ごとに試すため、ふだんは呼ばれない） */
    void PrepareBossDuelForTest();
    /** @brief 自動テストでボスと向き合う準備ができるか（まだ倒していないステージのボスが出ていて、とどめの途中でない） */
    bool CanPrepareBossDuelForTest() const;
    /** @brief ボスの体の中に中心がめり込んでいる、まだ壊れていない爆弾の名前を返す（無ければ空） */
    std::string FindBombInsideBoss();
    /** @brief とどめの演出で、ボスにめり込んだ爆弾を壊して爆発を出す（プレイヤーと敵は巻き込まない） */
    void DetonateExecutionBomb();
    /**
     * @brief ボスの武器を手に入れ、ボス技を覚える（吸い寄せ・とどめのどちらで奪った時も同じ）
     * @param keepHeldWeapon trueなら手に入れた後も今の武器を持ったままにする（倒した武器のままとどめを刺した時）、falseならボスの武器へ持ち替える
     */
    void CompleteBossWeaponSteal(bool keepHeldWeapon = false);
    /** @brief 道中の武器敵の武器（倒して落ちている物も含む）を描かない・描くに切り替える（とどめの演出の画面に映さないため） */
    void SetWeaponEnemyWeaponsHidden(bool hidden);
    /** @brief 敵（ボスと道中の武器敵）の見た目の行列だけを今のカメラで計算し直す */
    void RefreshEnemyVisualTransforms();
    /** @brief 立っている敵（倒れた敵と消えた敵は除く）の位置を集める */
    std::vector<Vector3> CollectStandingEnemyPositions() const;
    /** @brief 乱舞の相手に向いた敵を選ぶ（ロック中の敵、いなければ近くで一番近い敵、届く所に誰もいなければnullptr） */
    EnemyEntity* PickRampageEnemy() const;
    /** @brief 乱舞の相手を決め直して向かう位置を返す（乱舞の途中は同じ相手を追い、乱舞していない時は近くの敵を選び直す） */
    Vector3 UpdateRampageEnemy();
    /** @brief 乱舞の打ち上げ・連撃・締めを向ける敵（相手を選べずその場で打ち上げた時はnullptr） */
    EnemyEntity* RampageTargetEnemy() const;
    /** @brief 今の戦闘の相手（ボスか道中の敵）の実体か（作り直しで消えた敵を指したままにしないための確認） */
    bool IsCombatEnemy(const EnemyEntity* enemy) const;
    /** @brief カメラに映っている、まだ倒れていない敵（ステージの主の敵と道中の敵）を集める（フィニッシャーの当たる相手） */
    std::vector<EnemyEntity*> CollectOnScreenEnemies() const;
    /**
     * @brief フィニッシャーで狙う敵を決める
     * @return 画面内の敵のうちプレイヤーにいちばん近い敵、画面内に敵がいなければnullptr
     * @note ステージのボスは遠くにいても常に居るので、ボスの位置を使うと道中では画面の外に演出が出てしまう
     */
    EnemyEntity* ChooseFinisherFocusEnemy() const;
    /** @brief 敵のまわりに刻む型の時だけ、演出の中心を狙った敵の今の位置へ合わせ直す（打ち上がって動いても斬撃線が敵に重なるように） */
    void FollowFinisherFocusEnemy();
    /** @brief クリアの決め演出を始める（爆弾なら爆発、近接武器ならその武器の割れ方） */
    void StartClearFinish();
    /** @brief クリアの決め方を選ぶ名前（爆弾はBomb、近接武器はその種別名、どちらでもなければ空） */
    std::string ClearFinishProfileName() const;
    /** @brief クリアの結果画面（黒い背景にCLEAR!、withRunResultならランク・スコアも）を描く */
    void DrawClearResultScreen(bool withRunResult);
    /** @brief 乱舞の相手を打ち上げて輪と火花を出す（相手がいなければ演出だけをeposに出す） */
    void EmitRampageLaunch(EnemyEntity* rampageTarget, const Vector3& epos);
    /** @brief 乱舞の連撃1回ぶんの斬撃と輪を出す（当てた回数が増えるほど強くなる） */
    void EmitRampageHit(const Vector3& epos);
    /** @brief 乱舞の締めの止めと揺れと2重の輪と火花を出す */
    void EmitRampageFinish(const Vector3& epos);
    /** @brief フィニッシャーの溜めを始める（演出の中心をここで決めて画面内の敵を空中に拘束する） */
    void StartFinisherSlash();
    /** @brief このフレームの間に壁や閉じた扉の真ん中を横切っていたら初めの横の位置へ戻す */
    void KeepPlayerInsideWalls(const Vector3& positionBeforeUpdate);
    /** @brief 道中の敵・投げた武器・爆弾・扉の演出を進めて乱舞の終わりを決める（プレイヤーの動きが決まった後に呼ぶ） */
    void UpdateCombatHazards();
    // 攻撃ヒット判定・ダメージ処理などの戦闘イベント更新
    void UpdateCombatEvents();
    /** @brief Shift長押しで最寄りの敵をロックオンしてその方向へ向かせる（BattleTestSceneと同じ規約） */
    void UpdateTargetLock();
    // カメラ追従・シェイクの更新
    void UpdateCamera();
    /** @brief カメラの揺れ・寄り・影の範囲を、決まったカメラの位置に合わせる（どのカメラの付き方でも最後に呼ぶ） */
    void FinishCameraUpdate();
    /**
     * @brief ゲームの型が横スクロール以外のカメラを使うなら、その部品でカメラを置く（GamePlaySceneGameMode.cpp）
     * @return 型のカメラで置いたらtrue（falseなら今までの横スクロールのカメラを使う）
     */
    bool UpdateModeCamera();
    /** @brief 道に沿って進む型なら、道の上の今の位置を進め、プレイヤーをその周りに収める（GamePlaySceneGameMode.cpp） */
    void UpdatePathScroll(float dt);
    /**
     * @brief ノードからのゲームオーバーの頼みを受け取り、やられ演出を始める（GamePlaySceneGameMode.cpp）
     * @return 始めたらtrue（このフレームの残りの更新は飛ばす）
     */
    bool UpdateRuleRequests();
    /** @brief ゲームの型に操作の表があれば、その型を初めて遊ぶ時に操作説明の板で出す準備をする（GamePlaySceneGameMode.cpp） */
    void ArmModeControlsGuide();
    /** @brief 奥行きにも動く型なら、前後左右のキーを横スクロールの操作へ置き換える（プレイヤーの更新の前に呼ぶ） */
    void PrepareDepthInput();
    /** @brief 奥行きにも動く型なら、左右のキーの分だけ奥行きへ動かして敵を同じ奥行きへ寄せる（プレイヤーの更新の後に呼ぶ） */
    void ApplyDepthMovement(float dt);
    /** @brief レベルの道が変わっていたら作り直す（変わっていなければ何もしない） */
    void RebuildPathIfChanged(const std::vector<PathPointDesc>& points);
    // スタイルメーターとUI状態の更新
    void UpdateStyleAndUI(float dt);
    /** @brief UpdateStyleAndUI()の下請け 敵の当たり判定AABBを現在位置から算出する */
    AABB GetEnemyHitBox() const;
    /**
     * @brief 敵の当たり判定AABBを指定位置から算出する（ボス・道中の敵で共通の大きさ）
     * @param position 敵の位置
     */
    static AABB EnemyHitBoxAt(const Vector3& position);
    /**
     * @brief 空中の近接判定を、上下は中心から指定の高さに、左右は指定の幅だけ広げる（高さが合わずに空振りするのを減らす）
     * @param range 広げる近接判定
     * @param center プレイヤーの位置
     * @param halfHeight 上下に取る高さ（中心から片側）
     * @param widthPadding 左右に足す幅（片側）
     */
    static void WidenAirMeleeRange(AABB& range, const Vector3& center, float halfHeight, float widthPadding);
    /**
     * @brief 固有技の判定範囲（プレイヤーを中心にした横長の箱）を返す
     * @param center プレイヤーの位置
     * @param radius 左右の半径
     */
    static AABB SkillRangeAround(const Vector3& center, float radius);
    /** @brief ひるんでいるボスだけを吹き飛ばして硬直させる（ひるんでいなければ何もしない） */
    void ApplyBossMeleeReaction(const MeleeAttackDef* attack, float knockbackMult, bool skillSequence, bool comboFinisher);
    /** @brief ボスに近接が当たった時の演出と属性・合体の効果を出す（武器が疲れている間は弱め属性は出さない） */
    void EmitBossMeleeHitEffects(const MeleeAttackDef* attack, const WeaponData& weapon, bool comboFinisher, float fatigueMult);
    /** @brief 段の締めか一定の連続数に届いた時だけ山の演出を重ねる */
    void EmitComboPeakEffects(const WeaponData& weapon, bool comboFinisher, int chainHits);
    /** @brief 装備中の武器の追加効果をボスに当てる（連鎖は道中の武器持ちの敵へ届く） */
    void ApplyBossWeaponHitBonus();
    /** @brief UpdateStyleAndUI()の下請け 近接コンボのヒット判定とスタイル加点・属性追撃を処理する */
    void ApplyMeleeComboStyleHit(const AABB& enemyAABB);
    /** @brief UpdateStyleAndUI()の下請け 武器固有技（SPACE）のヒット判定とスタイル加点を処理する */
    void ApplyWeaponSkillStyleHit(const AABB& enemyAABB);
    /** @brief UpdateStyleAndUI()の下請け 覚醒乱舞ラッシュのヒット判定とスタイル加点を処理する（乱舞の相手に当てる） */
    void ApplyRampageStyleHit();
    /** @brief 近接の一撃ぶんのスタイルを加える（ボスにも道中の敵にも共通） */
    void AwardMeleeStyle();
    /** @brief 武器固有技の一撃ぶんのスタイルを加える（ボスにも道中の敵にも共通） */
    void AwardSkillStyle();
    /** @brief UpdateStyleAndUI()の下請け スタイルメーターの時間経過による減衰を処理する */
    void DecayStyleMeter(float dt);
    /** @brief 現在のスタイルランクが高いほど多く覚醒ゲージを溜める（攻撃ヒット・ジャスト回避用） */
    void ChargeAwakenGaugeByStyle(float amount);
    /** @brief UpdateStyleAndUI()の下請け 回避の連打ペナルティを処理する（ジャスト回避の加点はTryJustDodge側） */
    void UpdateDodgeStyle();
    /** @brief 覚醒中の武器倍率とジャスト回避直後の強化窓を合わせた、現在の攻撃ダメージ倍率 */
    float CurrentDamageMult() const;
    /**
     * @brief 固有技の判定半径を返す（覚醒中の武器倍率と、習得済みボス技による叩きつけ強化を含む）
     * @param baseRadius 通常時の判定半径
     * @param slam 叩きつけ系（大剣/ハンマー）の技か
     */
    float SkillRadiusFor(float baseRadius, bool slam) const;
    /**
     * @brief 近接ヒットで敵に与える被弾硬直の秒数（次の段が出るまで拘束できる長さ）
     * @param attack ヒットした段（nullptrなら既定値）
     */
    float MeleeHitstunSeconds(const MeleeAttackDef* attack) const;
    /** @brief 同じ武器で当て続けて効きが落ちている時に、持ち替えを促す警告を出す */
    void DrawWeaponFatigueWarning();
    /** @brief レベルに置いた案内文を出すか（1面だけ、エディタのテストプレイでは出す） */
    bool ShowsStageGuideText() const;
    /** @brief 右上のランクの下に、よく使う操作だけの短い一覧を出す */
    void DrawShortControls();
    /** @brief 画面の矩形に自分か生きている敵が重なっているか（重なっている案内は薄くして後ろを見せる） */
    bool IsActorUnderScreenRect(const Vector2& topLeft, const Vector2& size) const;
    /**
     * @brief 案内の板の濃さを、後ろに自分か敵がいる間は薄く、いなくなったら元へ少しずつ戻す
     * @param alpha 案内ごとに持つ今の濃さ（書き換える）
     * @return このフレームに使う濃さ
     */
    float UpdateHudOcclusionFade(float& alpha, const Vector2& topLeft, const Vector2& size) const;
    /** @brief 奪える武器に印を出して届く距離の一番近い1つだけに回収の操作を出す */
    void DrawWeaponStealPrompts(float promptScale, const Vector4& promptColor);
    /** @brief 届く距離の外にある奪える武器を、揺れる矢印か画面端の矢印で指す（横スクロールのステージ用） */
    void DrawWeaponPickupGuide(const Vector3& position);
    /** @brief 画面に敵が1体もいない時に、画面外の一番近い敵の方向を画面端の矢印で指す（閉まった扉の向こうの敵は指さない） */
    void DrawOffscreenEnemyGuide();
    /** @brief 床を抜けてステージの一番下より落ちたら、最後に立っていた床へ戻す（毎フレーム、当たり判定の後に呼ぶ） */
    void UpdateFallRescue();
    /** @brief 読み込んだステージに合わせて空の画像を選ぶ（レベルのJSONのsky、書いていないステージは既定の空） */
    void ApplyStageSky();

    // ── 味方のボスと2人目（GamePlaySceneAlly.cpp） ──
    /** @brief 2Pの機器の画面に出す名前 */
    static const wchar_t* AllyDeviceName(AllyDevice device);
    /** @brief 味方のボスを呼べるか（ボスの武器どうしを合体させていて、倒れた後の待ちが明けている）、呼べない時は理由を返す */
    std::wstring AllyUnavailableReason() const;
    /** @brief 味方のボスを呼び出す（呼べない時は理由を出してfalse） */
    bool SummonAlly();
    /** @brief 2Pを参加させる（味方がいなければ呼ぶ、呼べなければ参加しない） */
    void JoinTwoPlayer(AllyDevice device);
    /** @brief 2Pを抜けさせる（味方のボスは残って自動で戦う、機器は1Pの操作へ戻す） @param message 出す知らせ（nullptrなら出さない） */
    void LeaveTwoPlayer(const wchar_t* message);
    /** @brief 指定した機器で参加と抜けるの同時押しをしたか */
    bool PressedJoinCombo(AllyDevice device) const;
    /** @brief 2Pの機器からこのフレームの操作を読む */
    AllyControl ReadAllyControl() const;
    /** @brief 呼び出し・参加・抜けるの操作を受け付ける */
    void HandleAllyInput();
    /** @brief 味方のボスを1フレーム進める（呼び出し・参加の操作、動き、味方と敵の当たり） */
    void UpdateAlly();
    /** @brief 味方の攻撃が当たった敵にダメージ（体力は1より下げない）・のけぞり・命中演出を出す */
    void ApplyAllyHits(const AllySurroundings& around);
    /** @brief 敵の攻撃と弾を味方に当てる（プレイヤーの体力は減らさない、倒れたら2Pも抜ける） */
    void ApplyEnemyAttacksToAlly(const AllySurroundings& around);
    /** @brief ラスボス戦の援護（2Pの攻撃の合図か、2Pがいなければ自動で時々、分身の横に現れて一撃入れて消える） */
    void UpdateArenaAssist();
    /**
     * @brief ラスボス戦で援護に使うボスの武器を返す（刀だけに差し替える前のボスの枠、主軸と相棒がそろっていればtrue）
     * @param main 主軸の武器
     * @param partner 相棒の武器
     */
    bool ArenaAssistWeapons(const WeaponData*& main, const WeaponData*& partner) const;
    /** @brief 味方のボスの体を描く */
    void DrawAlly();
    /** @brief 味方の頭上の体力バーの位置を決める（毎フレーム、描く前に呼ぶ） */
    void UpdateAllyHud();
    /** @brief 味方の頭上の体力バーを描く */
    void DrawAllyHpBar();
    /** @brief 味方のボスの頭上に、敵と見分ける印を出す（ふだんは 味方、2Pが操作している間は2P） */
    void DrawAllyMark();
    /** @brief 味方の体力バーを作る（シーンの初期化で1回、ゲーム中に作ったり消したりしない） */
    void InitializeAlly();
    /** @brief ステージを読み直した時に、味方を引っ込めて2Pを抜けさせる */
    void ResetAlly();
    AllyBoss ally_; ///< 味方のボス
    AllyDevice allyDevice_ = AllyDevice::kNone; ///< 2Pが使っている機器
    bool allyPutAway_ = false; ///< 1Pが分身を引っ込めたか（引っ込めている間は、ボスの武器を持っていても自動で出さない）
    bool allyAutoSummon_ = false; ///< このステージで分身を自動で出すか（ステージに入った時にボスの武器を持っていた時だけ）
    /** @brief ボスの武器を持っていれば分身を自動で出して主軸の武器か合体が変わったら出し直す */
    void AutoSummonAlly();
    float allyIdleSeconds_ = 0.0f; ///< 2Pが操作していない秒数
    std::unique_ptr<Sprite> allyHpBarBg_; ///< 味方の頭上の体力バーの下地
    std::unique_ptr<Sprite> allyHpBarFg_; ///< 味方の頭上の体力バーの残り
    bool allyHpBarPlaced_ = false; ///< 味方の体力バーの位置をこのフレームに決めたか
    Vector3 lastSafeGround_ {}; ///< プレイヤーが最後に床に立っていた位置（床抜けの救済で戻す先）
    bool hasSafeGround_ = false; ///< lastSafeGround_が入っているか
    /** @brief 今奪える武器を全部集める（ボスと道中の敵） */
    std::vector<StealTarget> CollectStealTargets() const;
    /** @brief 届く距離の中で一番近いものの番号を返す（無ければtargets.size()） */
    size_t FindNearestStealTarget(const std::vector<StealTarget>& targets) const;
    /** @brief このフレームに奪う相手を1体だけ決める（1回押して2体から同時に奪わないように） */
    void SelectStealTarget();
    /** @brief その敵がこのフレームに奪う相手か */
    bool IsSelectedStealTarget(const EnemyEntity* owner) const {
        return owner != nullptr && owner == selectedStealOwner_;
    }

    /**
     * @brief 近接が当たった時の、武器ごとの演出と音（hit_effects.jsonのweapon_hit_<hitStyle>、締めはweapon_finisher_<hitStyle>）
     * @param position 当たった敵の位置
     * @param finisher 締めの一撃か
     */
    void EmitWeaponStyleHit(const Vector3& position, bool finisher);
    /**
     * @brief 近接ヒットのヒットストップとカメラ揺れを要求する（途中の段は控えめ、締めだけ大きく）
     * @param attack        ヒットした段（nullptrなら既定値）
     * @param finisher      コンボの締めか
     * @param defaultFrames 段定義がない時のヒットストップフレーム数
     */
    void RequestMeleeHitStopAndShake(const MeleeAttackDef* attack, bool finisher, int defaultFrames);
    /** @brief 叩きつけ系固有技が習得済みボス技で強化されているか */
    bool HasBossSlamTechnique() const;
    /**
     * @brief 近接敵の攻撃発生フレームに前方判定を出して命中ならプレイヤーへダメージを与える
     * @param attacker 攻撃した敵
     * @note 回避中ならジャスト回避として処理してダメージは入らない
     */
    void ApplyEnemyMeleeSwing(EnemyEntity* attacker);
    /**
     * @brief 敵の攻撃がプレイヤーに届いた瞬間、回避中ならジャスト回避として成立させる
     * @param hitPos 演出を出す位置（弾や着弾点）
     * @return 回避中で攻撃を無効化した場合はtrue（呼び出し側はダメージ処理を行わない）
     * @note 1回の回避につき加点・演出は1回だけ、2発目以降は無効化のみ行う
     */
    bool TryJustDodge(const Vector3& hitPos);
    /** @brief ジャスト回避の後に、プレイヤーの周りの敵だけを遅くする（ボスの台本の技と味方は遅くならない） */
    void SlowEnemiesAfterJustDodge();

    // ── アクションの手応え（GamePlaySceneActionFeel.cpp、調整はaction_feel.json） ──
    /** @brief アクションの手応え（吹き飛んだ敵どうしの衝突・跳ね返りの演出・部屋の最後の1体）を1フレーム進める */
    void UpdateActionFeel();
    /** @brief 吹き飛んで横へ速く飛んでいる敵か（倒れて打ち飛ばされている敵も含む） */
    bool IsFlyingEnemy(const EnemyEntity& enemy) const;
    /** @brief 吹き飛んだ敵がほかの敵に当たったら、相手にダメージを与えて同じ向きへ飛ばす（連鎖は決めた深さまで） */
    void UpdateFlyingEnemyCollisions();
    /** @brief 壁か床で跳ね返った敵に、跳ね返った所で演出を出す（跳ね返り自体は敵の側で起きる） */
    void UpdateEnemyBounceEffects();
    /** @brief 扉の条件が見ている敵グループの最後の1体を倒した瞬間に、スローと寄りで締める（ボスの部屋は除く） */
    void UpdateRoomClearFinale();
    /** @brief 部屋の最後の1体を倒した所で、スロー・寄り・閃光・音で締める */
    void StartRoomClearFinale(const Vector3& position);
    // パーティクルの更新
    void UpdateParticles(float dt);
    /** @brief UpdateParticles()の下請け 着地ほこりとジャンプ煙のパーティクルを更新する */
    void UpdateLandingAndJumpDustParticles();
    /** @brief UpdateParticles()の下請け 横移動・空中時の残像トレイルをスポーン・経年・削除する */
    void UpdateGhostTrail(float dt);
    /** @brief UpdateGhostTrail()の下請け 残像を出さずに、今ある残像の経過時間だけを進めて寿命の尽きた物を消す */
    void AgeGhostTrail(float dt);
    /** @brief 戦闘の更新を止めている間（やられ演出など）に、出ている演出だけを消えるまで進める（新しくは出さない） */
    void FadeOutLingeringEffects(float dt);
    /** @brief UpdateParticles()の下請け プレイヤーと敵の接触ヒット判定・ダメージ・演出を処理する */
    void UpdatePlayerEnemyContactHit(float dt);
    /** @brief 予備動作が明けた敵の攻撃を1回出す（間合いの中の近接は薙ぎ払い、ほかは狙った向きの弾） */
    void FireEnemyAttack(EnemyEntity* shooter);
    /** @brief 敵の弾1発をプレイヤーに当てる（回避や無敵で素通りした時はfalseで弾を残す） */
    bool HitPlayerByEnemyBullet(const EnemyBullet& bullet);
    /** @brief UpdateParticles()の下請け 敵の弾の発射・飛翔・プレイヤーへの命中時のダメージ・無敵開始・演出を処理する */
    void UpdateEnemyAttackOnPlayer(float dt);
    /** @brief UpdateParticles()の下請け ボスの予告円→着弾ダメージのAoEスラム攻撃を処理する */
    void UpdateBossSlamAttack(float dt);
    /** @brief UpdateParticles()の下請け 格闘/瞬歩/覚醒ゲージ・覚醒発動・ランク上昇のスタイル演出パーティクルを更新する */
    void UpdateStyleTechniqueParticles(float dt);
    /** @brief UpdateStyleTechniqueParticles()の下請け 格闘コンボヒット時の斬撃・属性パーティクルを発生させる */
    void EmitComboHitParticles(const Vector3& ppos);
    /** @brief 近接の届く範囲の箱を、刃が実際に通った所に絞る（重ならなければ無し） */
    std::optional<AABB> NarrowMeleeRangeToBlade(const AABB& range) const;
    /** @brief 段を振っている間だけ、刃の根元と先端を覚える */
    void RecordBladeSweep(bool gameAdvanced);

    /**
     * @brief 敵に攻撃が当たった位置へ星・リング・火花を出す（どの攻撃が敵に入ったかを敵側で見せる）
     * @param enemyPos 当たった敵の中心位置
     * @param color 演出の色（武器の属性色など）
     * @param strength 演出の大きさ倍率（1.0が通常ヒット、強い技ほど大きく）
     */
    void EmitEnemyHitEffect(const Vector3& enemyPos, const Vector4& color, float strength,
        int extraBurstCount = 0, float ringRadius = 0.0f);
    /** @brief 武器属性ごとに形・運動の異なる追加命中演出を出す */
    void EmitElementalHitEffect(const WeaponData& weapon, const Vector3& enemyPos, int comboStep);
    /**
     * @brief 属性名ごとの追加命中演出を出す（近接・固有技で共通）
     * @param element  属性名（Water/Fire/Lightning/Ice/Gravity/Blood/Void/Wind、それ以外は何も出さない）
     * @param color    属性色
     * @param enemyPos 命中した敵の位置
     * @param scale    演出の大きさ倍率（連続ヒットによる盛りはこの上に掛かる）
     */
    void EmitElementalHitEffect(const std::string& element, const Vector4& color, const Vector3& enemyPos, float scale);

    /** @brief 属性エフェクトに渡す粒子の発生先・乱数・プレイヤーの向きをまとめる */
    ElementEffectContext ElementContext();
    /** @brief 敵が予備動作に入った瞬間に警告リングを出す（攻撃が来ることを事前に伝え、回避を狙えるようにする） */
    void EmitEnemyTelegraphCue(const EnemyEntity* enemy);
    /** @brief UpdateStyleTechniqueParticles()の下請け 武器固有技（ダガー以外）発動時に技ごとの見た目を出す */
    void EmitWeaponSkillCastParticles(const Vector3& ppos);

    /** @brief UpdateStyleTechniqueParticles()の下請け 覚醒中の継続オーラと発動瞬間の衝撃波を発生させる */
    void EmitAwakenParticles(const Vector3& ppos, float dt);
    /** @brief UpdateStyleTechniqueParticles()の下請けstyleRankHud_のランクが上がった瞬間にリング・火花・カメラシェイク・画面フラッシュを出す */
    void EmitStyleRankUpParticles(const Vector3& ppos);
    /** @brief 近接コンボのモーション中、装備武器の色で手元にトレイル残像を発生させ続ける */
    void UpdateWeaponTrail();

    /**
     * @brief 当てた敵に属性の状態（燃焼・凍結など）を付ける、同じ属性なら残り時間を延ばして違う属性なら上書きする
     * @param enemy   当たった敵（nullptrなら何もしない）
     * @param element 属性名
     * @param color   演出の色
     */
    void ApplyElementStatus(EnemyEntity* enemy, const std::string& element, const Vector4& color);
    /** @brief ボスと道中の敵に残っている属性の状態を進める（継続ダメージ・歩く速さ・体から出る粒） */
    void UpdateElementStatuses(float dt);
    /** @brief 敵1体の属性の状態を進める */
    void UpdateElementStatus(EnemyEntity& enemy, float dt);
    /** @brief 武器を手に入れた瞬間に、胸の高さへ属性の粒を出す（武器名は出さない） */
    void PlayWeaponAcquireEffect(WeaponType type);
    /**
     * @brief 枠が満杯の時に奪った武器を、今持っている武器に合体させる
     * @param result 奪った時のAcquire()の結果
     * @param type 奪った武器の種類
     * @return 合体させたらtrue（交換や覚醒ゲージへの転用などのふだんの後処理はしない）
     */
    bool TryFuseAcquiredWeapon(WeaponManager::AcquireResult result, WeaponType type);
    /**
     * @brief ボスから奪った武器をボスの枠へ入れる（空なら入れ、同じなら覚醒ゲージへ、別の種類なら主軸を選ぶ画面を出す）
     * @param type ボスから奪った武器の種類
     */
    void AcquireBossWeapon(WeaponType type);
    /** @brief 合体の主軸を選ぶ画面の入力（左右で選び、決定で決める、ゲームは止めておく） */
    void UpdateBossMainChoice();
    /** @brief 合体の主軸を選ぶ画面を描く */
    void DrawBossMainChoice();
    bool bossChoiceKeepCurrent_ = true; ///< 主軸を選ぶ画面で今の主軸のままを選んでいるか
    bool preExecutionChoice_ = false; ///< とどめの演出の前に、合体の主軸を選んでいる最中か
    std::optional<bool> preChosenBossKeep_; ///< とどめの前に選んだ主軸（trueで今の主軸のまま、武器を受け取る時に使う）
    bool queuedSteal_ = false; ///< 主軸を選び終えたので、次のクリア判定で奪うボタンが押されたものとして進めるか
    /**
     * @brief 武器が合体した瞬間の演出（2本の色の輪・閃光・両方の属性の粒・合体した名前）
     * @param slot 合体した枠
     * @param bossWeapon ボスの武器どうしの合体か
     */
    void PlayWeaponFusionEffect(int slot, bool bossWeapon);
    /** @brief 合体している武器の近接・固有技のダメージ倍率（合体していなければ1） */
    float FusionDamageMult() const;
    /**
     * @brief 合体している武器で当てた時に、相棒の属性の演出と状態を足して耐久を減らす（尽きたら砕ける演出）
     * @param enemy 当たった敵
     * @param scale 属性演出の大きさ倍率
     */
    void ApplyFusionHit(EnemyEntity* enemy, float scale);
    /**
     * @brief 合体した武器が砕けた瞬間の演出
     * @param weapon 砕けた武器
     * @param partner 合体していた相棒の武器
     */
    void PlayWeaponFusionBreakEffect(const WeaponData& weapon, const WeaponData& partner, bool baseRemains);
    /** @brief 刃の軌跡・締め演出・F6調整パネルを更新する @param gameAdvanced このフレームにプレイヤーが動いたか */
    void UpdateComboFeel(bool gameAdvanced);
    /** @brief フィニッシャーの斬撃を1本出して画面内の敵に当て次の1本までの間を決める */
    void StrikeFinisherBeat(const Vector3& epos);
    /** @brief 溜めた斬撃を炸裂させてフィニッシャーを終える（ステージの主の敵に当たれば体を破片に差し替える） */
    void ReleaseFinisherSlash(const Vector3& epos);
    // フィニッシャースラッシュ演出（斬撃線を1本ずつ表示→本命ヒット）の更新
    void UpdateFinisherSlash(float dt);
    /** @brief 切断演出が飛散に移ったら、隠していた敵本体を再表示する（ラスボスの演出の間も呼ぶ） */
    void RestoreEnemyAfterSlice();
    /** @brief フィニッシャーのどれかの段階の最中か（溜め・斬撃線・解放の画面の割れ・敵の破片）、とどめやクリアはこれが終わってから始める */
    bool IsFinisherBusy() const;
    // 敵撃破などのクリア条件判定
    void CheckClearCondition();

    /** @brief ラン外（エディタのテストプレイなど）のクリアか（結果画面はCLEAR! だけにして、終わったらクリア画面へ） */
    bool IsSandboxClear() const;
    /** @brief ラン中のクリアの結果（ランク・スコア）を求め、applyなら進行とセーブにも反映する（確認用の再生はfalse） */
    void RecordRunClear(bool apply);

    /** @brief Draw()の下請け クリア演出中の専用画面（ローグライト結果表示／サンドボックスのガラス割れ導入）を描画する、描画してDraw()を打ち切るべきならtrueを返す */
    bool DrawClearOverlayIfNeeded();
    /** @brief Draw()の下請け3Dワールド（地形・残像・プレイヤー/敵・パーティクル・空間歪み）を描画する */
    void DrawWorldAndActors();
    /** @brief Draw()の下請け エディタUI・フィニッシャー演出・フォントなど2D上乗せ描画をまとめて行う */
    void DrawOverlaysAndUI();
    /** @brief HPバー・ランク・武器欄・エディタ配置UIなどHUDのスプライトを描く（一時停止中は呼ばない） */
    void DrawHudSprites();

    DirectXCommon* dxCommon_ = nullptr;
    Input* input_ = nullptr;
    Audio* audio_ = nullptr;

    SrvManager* srvManager_ = nullptr;
    GrayscaleEffect* grayscaleEffect_ = nullptr;
    ImageFilter* imageFilter_ = nullptr;
    HsvFilter* hsvFilter_ = nullptr;
    ParticleManager* pm_ = nullptr;

    std::unique_ptr<SpriteCommon> spriteCommon_;
    HudLayer hud_;

    std::unique_ptr<ModelCommon> modelCommon_;
    std::unique_ptr<Object3dCommon> objectCommon_;
    std::unique_ptr<ShadowManager> shadowManager_;
    std::unique_ptr<Camera> camera_;

    std::unique_ptr<Skydome> skydome_;

    std::unique_ptr<Player> player_;
    // ボス敵、実体はStageEditorの配置物(kind=="enemy_basic", isStageBoss=true)が所有して
    // OnEditorLevelLoaded()でポインタだけを受け取る（非所有）
    EnemyEntity* enemy_ = nullptr;
    WeaponType bossWeaponType_ = WeaponType::kSword; ///< ボスの配置物に設定された武器種別（撃破後にこれを奪う）
    // ボス頭上のHPバー（BattleTestSceneのDummy::hpBarBg/Fgと同じ体裁、GamePlayScene初期化時に一度だけ生成）
    const EnemyEntity* selectedStealOwner_ = nullptr; ///< このフレームに奪う相手（SelectStealTargetで決める）
    bool hudReady_ = false; ///< 通常HUDの位置と色を更新し終えたか（済むまで描画しない）
    float comboGuideAlpha_ = 1.0f; ///< コンボ案内の濃さ（後ろに自分か敵がいる間は薄くする）
    float shortControlsAlpha_ = 1.0f; ///< 右上の短い操作の一覧の濃さ（同上）
    std::unique_ptr<Sprite> bossHpBarBg_;
    std::unique_ptr<Sprite> bossHpBarFg_;

    // プレイヤーHPゲージ（左下、数値表示に加えて一目で残量が分かるようにするバー）
    std::unique_ptr<Sprite> playerHpBarBg_;
    std::unique_ptr<Sprite> playerHpBarFg_;

    std::vector<WeaponEnemyEntry> weaponEnemies_;
    /** @brief 道中のモンスターの個性の動きを1フレーム進める（毎フレーム呼ぶ） */
    void UpdateMonsterTraits(float dt);
    /** @brief モンスター1体の個性の動きを進める（待つ → 身構える → 動く） */
    void UpdateMonsterTrait(WeaponEnemyEntry& entry, const MonsterTraitData& data, float dt);
    /** @brief 身構え終わったモンスターの動きを出す */
    void PerformMonsterTrait(WeaponEnemyEntry& entry, const MonsterTraitData& data);
    /** @brief 急降下と戻りを進める */
    void UpdateMonsterSwoop(WeaponEnemyEntry& entry, const MonsterTraitData& data, float dt);

    /**
     * @brief 道中の武器敵に、このフレームの近接・固有技のどれが当たったかを調べる
     * @param enemyBounds 武器敵の当たり判定
     */
    WeaponEnemyHit DetectWeaponEnemyHit(const AABB& enemyBounds) const;
    /**
     * @brief 命中した武器敵にダメージ・吹き飛び・のけぞりを与え、演出を出す
     * @param entry 当たった武器敵
     * @param hit DetectWeaponEnemyHit()の結果（反応の強さを書き足す）
     */
    void ApplyWeaponEnemyHit(WeaponEnemyEntry& entry, WeaponEnemyHit& hit);
    /** @brief 道中の敵への命中1回ぶんから、何で当てたかに合う属性の状態を付ける（効きが落ちた武器では付けない） */
    void ApplyWeaponEnemyElementStatus(EnemyEntity& enemy, const WeaponEnemyHit& hit);
    /** @brief 道中の敵へのこのフレームの命中を、種類ごとに一度だけスタイルへ加える */
    void AwardWeaponEnemyStyle(const WeaponEnemyHit& hit, bool& meleeAwarded, bool& skillAwarded);
    /** @brief 命中時のダメージ量を武器・段・固有技から計算する */
    int ComputeWeaponEnemyDamage(const WeaponEnemyHit& hit) const;
    /**
     * @brief 命中時のパーティクル・属性演出・ヒットストップを出す
     * @param enemyPos 当たった敵の位置
     * @param hit 命中の内訳
     */
    void EmitWeaponEnemyHitEffects(const Vector3& enemyPos, const WeaponEnemyHit& hit);
    /** @brief 武器を持たないモンスターが倒れたら、少し待って弾けて消して覚醒ゲージにする */
    void UpdateMonsterVanish(WeaponEnemyEntry& entry);
    /** @brief 倒れた武器持ち敵の武器を、奪取ボタンで吸い寄せて手に入れる */
    void UpdateWeaponSteal(WeaponEnemyEntry& entry);

    /** @brief ロックオン中の敵（ボスも道中の敵も同じ扱い、ロックオン長押し中は最寄りの敵を自動追従して離すとnullptr） */
    const EnemyEntity* lockedEnemy_ = nullptr;
    /** @brief 乱舞の相手（乱舞を始める時に選び、終わるまで同じ敵を追う、使う前にIsCombatEnemy()で確かめる） */
    EnemyEntity* rampageEnemy_ = nullptr;

    // 収集物（pickup）と壊せる物（breakable）はレベルJSONの配置物としてStageEditorが所有する
    // ここでは壊せる物の脈動表示に使うタイマーだけを持つ
    float explosiveBarrelPulse_ = 0.0f;


    Vector4 skyColor_ = { 1.0f, 1.0f, 1.0f, 1.0f };
    float skyRotOffsetY_ = 0.0f;

    std::unique_ptr<RenderTexture> renderTexture_;
    std::unique_ptr<Sprite> renderTextureSprite_;

    // カメラスムージング
    Vector3 cameraTargetPos_ = { 14.5f, 6.0f, -24.0f };
    Vector3 cameraTargetRot_ = { 0.0f, 0.0f, 0.0f };
    std::deque<Vector3> cameraPosHistory_;
    std::deque<Vector3> cameraRotHistory_;
    int cameraSmoothFrames_ = 1;

    // ゲームの型（横スクロール以外のカメラと、道に沿った自動の進み方）
    PathTrack pathTrack_; ///< レベルの道をなめらかにした物
    std::vector<PathPointDesc> builtPath_; ///< pathTrack_を作った時の道（変わったかを見る）
    float pathDistance_ = 0.0f; ///< 道の上の今の位置（始まりからの道のり）
    bool pathEndRaised_ = false; ///< 道の終わりのフラグを立てたか
    bool lastPlayTest_ = false; ///< 前のフレームにエディタのテスト中だったか（テストを始めたら道の位置を合わせ直す）
    std::string pathLevel_; ///< 道の位置を合わせたレベル（レベルが変わったら合わせ直す）
    std::unique_ptr<engine::graphics::CameraRig> cameraRig_; ///< 型のカメラの部品
    std::string cameraRigType_; ///< cameraRig_を作った時の種類
    bool modeCameraActive_ = false; ///< 前のフレームに型のカメラを使ったか
    Vector3 savedCameraRot_ = { }; ///< 型のカメラを使う前のカメラの向き（横スクロールへ戻る時に戻す）
    bool depthOverrideActive_ = false; ///< このフレームに操作を置き換えたか（置き換えたら必ず戻す）
    float depthSide_ = 0.0f; ///< このフレームの左右の入力（右が +1）
    float depthForward_ = 0.0f; ///< このフレームの前後の入力（前が +1）

    SceneEditor sceneEditor_;

    float hitCooldown_ = 0.0f;
    std::mt19937 rng_ { engine::RandomSeed::Next() };


    // 敵の遠隔攻撃弾ボスと道中の武器持ち敵が共用する（発射時にプレイヤーが射程内にいる敵だけ撃つ）
    // 弾速・寿命・射程はResources/Config/enemy_params.jsonのbullet節（EnemyTuning::Bullet()）で持つ

    std::vector<EnemyBullet> enemyBullets_;
    /** @brief originからtargetへ向けて弾をまとめて出す（gravityが0なら扇状に狙い、そうでなければ山なりに投げる） */
    void SpawnEnemyVolley(const Vector3& origin, const Vector3& target, const EnemyVolleyShot& shot);
    std::vector<BossWave> bossWaves_; ///< 走っている衝撃波
    /** @brief 衝撃波を進め、プレイヤーに当たったらダメージ（毎フレーム呼ぶ） */
    void UpdateBossWaves(float dt);
    /** @brief 渦で引き寄せている間の1フレーム（土煙を吸い込ませ、プレイヤーも中心へ寄せる） */
    void UpdateBossVortexPull(float dt, const Vector3& bossPosition, float progress);
    /** @brief 渦が弾けた瞬間（中心のまわりにダメージを出して吸い込んだ粒を吹き飛ばす） */
    void BurstBossVortex(const Vector3& bossPosition);
    /** @brief 跳びかかりの着地の周りにダメージと演出を出す */
    void LandBossLeap(const Vector3& position);
    /** @brief ボスがふだんの動きで壁にめり込むか足場の外へ出たら、最後に立てていた所へ戻す */
    void KeepStageBossOnGround();

    // ボスの予告円→着弾のAoEスラム攻撃(戦闘演出ギミック)
    // 予告秒数・半径・ダメージはenemy_params.jsonのbossSlam節（EnemyTuning::BossSlam()）、出す時機はボス戦の進行役が決める
    bool bossSlamWarningActive_ = false;
    float bossSlamWarningTimer_ = 0.0f;
    Vector3 bossSlamTargetPos_ = { };
    // 着弾地点に出す予告円（円形グロー画像を着弾範囲の見かけ半径まで拡大して赤く点滅させる）
    std::unique_ptr<Sprite> bossSlamWarningSprite_;

    std::deque<GhostEntry> ghostTrail_;
    std::unique_ptr<Object3d> ghostObject_;
    /** @brief 配置した爆弾ごとに爆発までの猶予と点滅を保つ */
    struct LitBomb {
        const void* identity; ///< 配置物を再取得しても同じ爆弾を見分けるための識別子
        float remaining; ///< 爆発までの残り秒数
        float blinkTimer; ///< 次に色を切り替えるまでの秒数
        bool lit; ///< 警告色を表示する間だけ真になる
    };
    std::vector<LitBomb> litBombs_; ///< 点火した爆弾を爆発までステージ単位で追跡する
    std::unique_ptr<KickedBombPool> kickedBombs_; ///< 攻撃で吹き飛ばした爆弾（見た目は初期化で作って使い回す）
    std::unique_ptr<GamePlayBugWatcher> bugWatcher_; ///< 自動テストプレイの監視（ふだんは何もしない）
    std::map<std::string, RoomClearWatch> roomClearWatches_; ///< 条件の名前 → 様子
    std::map<const EnemyEntity*, std::vector<const EnemyEntity*>> flyerHits_; ///< 吹き飛んでいる敵 → もう当てた敵（同じ相手に2回当てない）
    std::map<const EnemyEntity*, int> flyerChain_; ///< 吹き飛んでいる敵 → 何段目の連鎖で飛ばされたか
    std::unique_ptr<ThrownWeaponPool> thrownWeapons_; ///< 締めで投げた武器（見た目は初期化で作って使い回す）
    bool weaponFinisherPending_ = false; ///< このフレームに締めの動作を出すか（ボスへの通常の当たりの後で出す）
    std::unique_ptr<BossBattleDirector> bossDirector_; ///< ステージボス戦の進行役（名乗り・第2段階・武器ごとの技）
    BossMotionPlayer bossMotion_; ///< ステージボスの技ごとの動きの再生役（boss_motion.json）
    FinalBossHud stageBossHud_; ///< ステージボスの画面下の体力バーと名乗り（ラスボスと同じ見せ方）
    bool bossSlamRequested_ = false; ///< 進行役が叩きつけを頼んだか（予告が始まったら下ろす）
    float bossWarningPulse_ = 0.0f; ///< 身構えの輪を次に出すまでの秒数
    float bossPressureTimer_ = 0.0f; ///< 第2段階の咆哮の気迫でプレイヤーを押し返す残りの秒数
    float bossTrailTimer_ = 0.0f; ///< 走っている間の火花を次に出すまでの秒数
    float bossVortexDebrisTimer_ = 0.0f; ///< 渦のまわりの土煙を次に出すまでの秒数
    std::optional<Vector3> bossSafePosition_; ///< ボスが最後に立てていた所（追いかけて足場の外へ出た時に戻す）
    float bossVortexWarningTimer_ = 0.0f; ///< 渦の中心の輪を次に出すまでの秒数
    float ghostSpawnTimer_ = 0.0f;

    float auraTimer_ = 0.0f;
    float styleMeter_ = 0.0f;
    float peakStyle_ = 0.0f;
    float floorElapsedSeconds_ = 0.0f; ///< このフロアに入ってからの経過秒数（OnEditorLevelLoaded()でリセット、プレイログ用）
    /** @brief 右上のスタイリッシュランクHUD（採点はstyleMeter_側で行い、表示だけこれに委ねる） */
    std::unique_ptr<StyleMeter> styleRankHud_;
    std::unique_ptr<ScreenBanner> banner_; ///< 画面の中央上に出す知らせ（合体した武器の名前・味方の知らせ）
    std::unique_ptr<StageIntro> stageIntro_; ///< ステージ開始演出（Resources/Config/stage_intro.json）
    std::unique_ptr<StageControlsGuide> stageGuide_; ///< 1面の最初に一度だけ出す操作説明（Resources/Config/controls_guide.json）
    bool stageIntroStarted_ = false; ///< エディタでレベルを読み直しても演出をやり直さないための印
    std::unique_ptr<PlayerDefeat> playerDefeat_; ///< プレイヤーのやられ演出（Resources/Config/player_defeat.json）
    std::unique_ptr<BossExecution> bossExecution_; ///< 膝をついたボスへのとどめの演出（Resources/Config/boss_execution.json）
    std::unique_ptr<FinalBossBattle> finalBoss_; ///< ラスボス戦の進行役（Resources/Config/final_boss.json）
    int lastTechniqueId_ = -1;
    int repeatedTechniqueCount_ = 0;
    std::unique_ptr<WeaponFatigueTracker> weaponFatigue_; ///< 同じ武器で当て続けると効きが落ちる仕組み
    std::unique_ptr<HitEscalation> hitEscalation_; ///< 途切れずに当て続けたヒット数（命中演出を段々派手にする）
    std::unique_ptr<SwingGrab> swingGrab_; ///< ブランコにつかまっている間の位置と、離した後の勢い

    // フィニッシャースラッシュ演出の進行状態
    bool finisherActive_ = false;
    int finisherLineIdx_ = 0;
    float finisherBeatTimer_ = 0.0f;
    Vector3 finisherFocus_ {}; ///< 演出の中心、画面全体を斬る型では発動した時の位置のまま、敵のまわりに刻む型では斬るたびに狙った敵へ合わせる
    const EnemyEntity* finisherFocusEnemy_ = nullptr; ///< フィニッシャーで狙った敵（画面内にいない時は追わない）
    std::vector<finisherEffects::BeatSlash> finisherSlashes_; ///< 刻んだ斬撃線（解放の瞬間に、この線に沿って画面を割る）

    /** @brief 大技演出中の画面暗転オーバーレイ */
    std::unique_ptr<Sprite> finisherOverlay_;

    /** @brief 解放時に敵本体を切断破片へ差し替える演出 */
    MeshSliceEffect enemySlice_;

    /** @brief 空間に走るガラス質の刃パーティクル */
    BladeFlashEffect bladeFlash_;
    /** @brief 近接コンボの手応え演出（刃の軌跡・締めの重さ・振りの向きの斬撃線、F6で調整） */
    std::unique_ptr<ComboFeelDirector> comboFeel_;
    std::unique_ptr<MeleeBladeSweep> bladeSweep_; ///< 近接の段を振っている間の刃の通り道（当たりを刃が通った所に絞る）

    /** @brief 敵中心の空間歪み（レンズ歪み+色収差） */
    SpaceDistortionEffect spaceWarp_;
    /** @brief 3Dの後・UIの前に画面全体へ掛けるエフェクトの列（順番はpost_process.json） */
    PostProcessStack postProcess_;

    bool showResult_ = false; ///< フロアクリアの結果（スコア・セーブ）を反映し終えたか
    int lastScore_ = 0; ///< 直近のフロアクリアで加算したスコア（結果表示用）
    int lastPickupBonus_ = 0; ///< 直近のクリアで加えたエネルギーコア全回収のボーナス（結果表示用、無ければ0）
    int lastPickupCollected_ = 0; ///< 直近のクリアまでに集めたエネルギーコアの数（結果表示用）
    int lastPickupTotal_ = 0; ///< 直近のクリアしたステージに置かれたエネルギーコアの数（0なら結果に出さない）
    std::unique_ptr<ScriptEffectReceiver> scriptEffects_; ///< ノードグラフのShowMessage・FocusCamera・LockPlayerControlの受け口

    FontRenderer fontRenderer_;
    CameraShaker cameraShaker_;

    GlassShatterEffect glassShatter_;

    /** @brief 解放時に暗転+斬撃線ごと凍った画面を砕いて素の世界を見せる演出 */
    GlassShatterEffect finisherShatter_;

    bool clearTriggered_ = false;
    bool weaponStealTriggered_ = false;
    bool pendingWeaponMandatory_ = false; ///< 交換待ちの武器が破棄できないボス武器か
    bool mainEnemyDefeatEffectEmitted_ = false;
    bool mainWeaponAbsorbing_ = false;
    float mainWeaponAbsorbTimer_ = 0.0f;
    bool requestClear_ = false;
    bool glassShatterDebugTest_ = false; ///< 確認用の再生か（結果は見せるが、進行とセーブに反映しない）
    bool bossFinishedByBomb_ = false; ///< ボスへのとどめが爆弾の型だったか（クリアの決め演出を爆発にする）
    std::string clearPreviewProfile_; ///< 自動テストのclearShowcaseが決めた倒し方の名前（空なら倒した武器から選ぶ）
    bool bossHitByMelee_ = false; ///< ボスに近接武器（段・固有技・締め・乱舞・フィニッシャー・投げた斧）を当てたことがあるか
    WeaponType bossLastMeleeWeapon_ {}; ///< ボスに最後に当てた近接武器（とどめの型と姿勢をこの武器で決める）
    std::string executionBombName_; ///< とどめの演出で爆発させる、ボスにめり込んだ爆弾の名前（爆弾の型でなければ空）
    std::unique_ptr<ClearFinish> clearFinish_; ///< クリアの決め演出（Resources/Config/clear_finish.json）

    std::unique_ptr<ResultBackdrop> resultBackdrop_; ///< クリアの結果画面の背景（ランクの色の帯・透かし・漂う破片）

    // 一時停止メニュー（Pauseキーで開閉、ゲームプレイ中限定、クリア演出中・武器交換中は開けない）
    std::unique_ptr<PauseMenu> pauseMenu_;
    std::unique_ptr<ComboMotionEditor> motionEditor_; ///< F7で開く、コンボの段ごとのモーションの調整（開いている間はゲームを止める）
};

} // namespace engine::game
