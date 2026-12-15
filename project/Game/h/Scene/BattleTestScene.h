/**
 * @file BattleTestScene.h
 * @brief 訓練マネキンを相手にコンボや武器を試せるデバッグ用バトルシーン
 */
#pragma once
#include "HudLayer.h"
#include "WarpCrystalPortal.h"
#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "Audio.h"
#include "BaseScene.h"
#include "BladeFlashEffect.h"
#include "ComboFeelDirector.h"
#include "ComboMotionEditor.h"
#include "BulletPool.h"
#include "Camera.h"
#include "DirectXCommon.h"
#include "FinisherEffects.h"
#include "FontRenderer.h"
#include "GlassShatterEffect.h"
#include "ImGuiManager.h"
#include "ImageFilter.h"
#include "Input.h"
#include "KnightEnemy.h"
#include "MeshSliceEffect.h"
#include "PrimitivePreview.h"
#include "Model.h"
#include "ModelCommon.h"
#include "Object3d.h"
#include "Object3dCommon.h"
#include "ParticleManager.h"
#include "ComboTrial.h"
#include "HitboxOverlay.h"
#include "PauseMenu.h"
#include "Player.h"
#include "SceneShared.h"
#include "ShadowManager.h"
#include "Skydome.h"
#include "SpaceDistortionEffect.h"
#include "PostProcessStack.h"
#include "Sprite.h"
#include "SpriteCommon.h"
#include "SrvManager.h"
#include "StyleMeter.h"
#include "WeaponManager.h"
namespace engine::graphics {
class GrayscaleEffect;
class HsvFilter;
}

namespace engine::game {
class HitboxOverlay;
class SwingGrab;
class MeleeBladeSweep;
class BattleTestSceneRenderer;
using engine::Audio;
using engine::DirectXCommon;
using engine::Input;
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
using engine::graphics::ShadowManager;
using engine::graphics::Skydome;
using engine::graphics::SpaceDistortionEffect;
using engine::graphics::PostProcessStack;
using engine::graphics::Sprite;
using engine::graphics::SpriteCommon;
using engine::graphics::SrvManager;

/** @brief 訓練マネキン相手にコンボ・武器を試せるデバッグ用シーン */
class BattleTestScene : public BaseScene {
    friend class HitboxOverlay;
    friend class BattleTestSceneRenderer;

public:
    /** @brief 戦闘部品の実装をシーン利用側から隠す */
    BattleTestScene();
    /** @brief 所有する戦闘部品をシーンと一緒に解放する */
    ~BattleTestScene() override;
    /**
     * @brief 訓練用のゲーム実体と描画資源を初期化する
     * @param dxCommon DirectXの共通処理
     * @param input 入力管理
     * @param audio 音声管理
     */
    void Initialize(DirectXCommon* dxCommon, Input* input, Audio* audio) override;
    /** @brief 訓練シーン固有の演出資源を破棄する */
    void Finalize() override;
    /** @brief 訓練用の操作、戦闘、敵、演出を更新する */
    void Update() override;
    /** @brief 訓練ステージとHUDを描画する */
    void Draw() override;
    /**
     * @brief ポストエフェクト対応の有無を返す
     * @return 常にtrue
     */
    bool SupportsPostEffects() const override {
        return true;
    }

    /** @brief ガラス割れ演出を手動テストとして開始する */
    void TriggerGlassShatterTest();

    /** @brief 訓練シーンが持つプレイヤー、エディタの試し遊びとトリガーの判定がこの位置と見た目を使う */
    Player* GetEditorPlayer() const override {
        return player_.get();
    }

    /**
     * @brief 画面左下のキー一覧に足す訓練シーンだけの行
     * @return コライダー表示のホットキー文字列
     */
    const char* GetHotkeyOverlayExtra() const override {
#ifdef USE_IMGUI
        return "F6: コンボ演出の調整\nF7: モーションエディタ";
#else
        return "";
#endif
    }
    /** @brief 共通のホットキー案内を表示するかを返す */
    bool ShouldShowHotkeyOverlay() const override {
        return showHud_;
    }

    // BaseScene::Init()/Tick()からのStageEditor自動配線フック
    /**
     * @brief ステージエディタが読み書きするレベルファイルを返す
     * @return レベルJSONのパス
     */
    std::string GetEditorLevelPath() const override {
        return "Resources/Levels/battletest.json";
    }
    /**
     * @brief このシーンが持つモデルの共通設定、エディタが置いた配置物のモデルを作る時に使う
     * @return シーンが所有するモデル共通処理
     */
    ModelCommon* GetEditorModelCommon() override {
        return modelCommon_.get();
    }
    /**
     * @brief このシーンのゲームの視点のカメラ、エディタを開いている間は編集の視点として動かす
     * @return シーンが所有するカメラ
     */
    Camera* GetEditorCamera() override {
        return camera_.get();
    }
    /**
     * @brief エンジンの共有のパーティクル、エディタが置いたナイトの演出に使う
     * @return 共有パーティクル管理
     */
    ParticleManager* GetEditorParticleManager() override {
        return pm_;
    }
    /** @brief エディタ表示中（ゲームプレイ停止中）にプレイヤー/ナイトの見た目だけ追従させる */
    void RefreshVisualTransformsForEditor() override;

private:
    /** @brief Initialize()の下請け マネージャ取得・各種Common初期化・カメラ生成を行う */
    void InitializeCoreSystems();
    /** @brief Initialize()の下請け 境界ブロック・ワープポータル・ダミー用モデル・パーティクル群を初期化する */
    void InitializeStageModels();
    /** @brief Initialize()の下請け ナイト敵と訓練マネキン1体を生成する */
    void InitializeDummyEnemies();
    /** @brief Initialize()の下請け プレイヤーと弾丸プールを初期化する */
    void InitializePlayerAndBullets();
    /** @brief Initialize()の下請けHUD（覚醒ゲージ・武器スロット・スタイルメーター・フォント等）を初期化する */
    void InitializeHud();
    /** @brief Initialize()の下請け 画面演出エフェクト（ガラス割れ・刃・空間歪み・切断・世界割れ）を初期化する */
    void InitializeEffects();
    /** @brief 訓練シーンの入力、戦闘、演出、HUD更新を順序付けて実行する */
    void UpdateSceneFlow();

    // Slimeモデルの実寸(高さ約1.93)を、これまでのブロック(1x1x1)に近い見た目サイズへ縮小する
    // （見た目・切断演出の両方で使うのでここで共有する）
    static constexpr float kDummyModelScale = 0.55f;
    // d.posは当たり判定AABB(DummyBounds、1x1x1)の中心、ブロックはそれ自体が中心原点なので
    // ずれないが、Slimeモデルの原点は足元(ローカルY≒0)にあるため、そのままd.posへ置くと
    // 半分(0.5)ぶん宙に浮いて見える、見た目だけ下げてAABB下端＝地面に足元を合わせる
    // -0.5だけでは僅かに浮いて見えるので、少し多めに下げている
    static constexpr float kDummyModelFootOffsetY = -0.65f;

    // 訓練用マネキン（動かない敵）
    struct Dummy {
        std::unique_ptr<Object3d> object;
        Vector3 pos;
        Vector3 homePos;
        float hp;
        float maxHp;
        float hitFlash = 0.0f; // 被弾時の白フラッシュタイマー
        float hpDisplay = 1.0f; // HPバー表示用（0→1に回復する演出値）
        float knockVelX = 0.0f;
        float knockVelY = 0.0f;
        float returnTimer = 0.0f; // 最後に被弾してからの秒数（超えたら中央へ戻る）
        bool sliced = false; // 切断演出中は本体モデルを非表示にする
        float yaw = 0.0f; // 今の向き（縦軸まわり、プレイヤーの方へなめらかに振り向く）

        // HPバー用スプライト
        std::unique_ptr<Sprite> hpBarBg;
        std::unique_ptr<Sprite> hpBarFg;
    };

    /** @brief 指定座標にヒットエフェクト（パーティクル）を生成する */
    void SpawnHitEffect(const Vector3& pos);
    /** @brief 指定座標に水しぶきエフェクト（パーティクル）を生成するStageEditorのspawnsWaterSplashのトリガーから呼ばれる */
    void SpawnWaterSplashEffect(const Vector3& pos);
    /** @brief 全マネキンのHPバースプライトを現在HPに合わせて更新する */
    void UpdateHpBars();
    /** @brief 有効なポストエフェクトに応じたオフスクリーンRTV（未使用時はバックバッファ）を返す */
    D3D12_CPU_DESCRIPTOR_HANDLE GetActiveRTVHandle() const;
    /** @brief メイン描画先（GetActiveRTVHandle）とビューポート/シザーを設定する */
    void SetupMainRenderTarget();

    /** @brief プレイヤーを更新しカメラをプレイヤーに追従させる */
    void UpdatePlayerAndCamera();
    /** @brief 生きている練習相手から乱舞中に追い続ける位置を選ぶ */
    Vector3 UpdateRampageTarget(const std::vector<AABB>& terrain);
    /** @brief 通常の戦闘判定を終えてから投げた武器が最初に触れた相手を探す */
    void UpdateThrownWeaponHit();
    /** @brief 影・境界ブロック・ワープポータルの演出を更新する */
    void UpdateEnvironment();
    /** @brief 格闘/乱舞/弾丸の当たり判定を処理する命中があればtrueを返す */
    bool UpdateCombat();
    /** @brief ダミー1体のAABBを返す（当たり判定用） */
    static AABB DummyBounds(const Dummy& d);
    /** @brief ダミーに命中した時の演出を出す位置（胴の高さ）を返す */
    static Vector3 DummyHitEffectPosition(const Dummy& d);
    /** @brief 覚醒/アックス怒り状態を反映した現在の攻撃力倍率を返す */
    float ComputeAttackMult() const;
    /** @brief 命中判定の材料（今の武器・自分の位置・攻撃倍率） */
    struct AttackFrame {
        const WeaponData& weapon; ///< 今持っている武器
        Vector3 playerPos; ///< 自分の位置
        float attackMult; ///< 覚醒などを反映した攻撃倍率
    };
    /** @brief 命中判定の材料を今の状態からまとめて取る */
    AttackFrame CaptureAttackFrame() const;
    /** @brief 格闘コンボのヒット判定を処理して命中があればtrueを返す */
    bool UpdateMeleeComboHit();
    /** @brief 武器固有技（Spaceキー）のヒット判定を処理して命中があればtrueを返す */
    bool UpdateWeaponSkillHits();
    /** @brief 投げ回転の開始と持続中に本編と同じ渦の位置を示す */
    void UpdateGreatswordSpin();
    /** @brief 覚醒乱舞のヒット判定を処理して命中があればtrueを返す */
    bool UpdateRampageHit();
    /** @brief フィニッシャースラッシュの発動演出をトリガーする */
    void TriggerFinisherSlash();
    /** @brief スペースキー スピン連射の発射処理を行う */
    void UpdateSpinShotFire();
    /** @brief フィニッシャースラッシュ演出（斬撃線を1本ずつ表示→本命ヒット）を更新する本命ヒットの瞬間ならtrueを返す */
    bool UpdateFinisherSlash();
    /** @brief UpdateFinisherSlash()の下請け 斬撃線を1本表示して画面内の練習相手に拘束ヒットを与える */
    void UpdateFinisherSlashLine();
    /** @brief UpdateFinisherSlash()の下請け 解放の瞬間に画面内の練習相手へヒットを適用する */
    void ApplyFinisherReleaseHits();
    /** @brief 画面内の練習相手にフィニッシャーの浮かせ・ノックバックとヒット演出を適用する */
    void ApplyFinisherHits(float hitFlash, float knockX, float knockY);
    /** @brief UpdateFinisherSlash()の下請け 解放演出（斬撃線・画面フラッシュ・刃の放出・ダミー切断）を再生する */
    void PlayFinisherReleaseEffects();
    /** @brief UpdateFinisherSlash()の下請け プレイヤー位置を画面UVへ投影し世界割れ演出を開始する */
    void StartFinisherShatterImpact();
    /** @brief ダミー1体への近接ヒット処理（ノックバック・打ち上げ・演出・スタイル加点） */
    void ApplyMeleeHitToDummy(Dummy& d, const MeleeAttackDef* atk, float atkMult);
    /** @brief ダミーのノックバック物理とHPバー表示を更新する */
    void UpdateDummies();
    /**
     * @brief StageEditorで新規配置したナイト（GetStageEditor().GetKnights()）への攻撃判定
     * @note AI/重力自体はBaseScene::Tick()がUpdate()の後にGetStageEditor().UpdateObjects()で回すので、
     * ここでは当たり判定とTakeDamageだけを行う
     */
    void UpdatePlacedKnights();
    /** @brief Shiftキーでのロックオン対象の選択・切り替え・自動解除を処理する */
    void UpdateTargetLock();
    /** @brief 武器スロットUIのスプライトを初期化する */
    void InitializeWeaponSlotHud();
    /** @brief 武器スロットUI（枠・アイコン・光る演出）を毎フレーム更新する */
    void UpdateWeaponSlotHud();
    /** @brief 武器スロットUIを描画する */
    void DrawWeaponSlotHud();
    /** @brief HUD全体（武器一覧・操作説明・コンボランク・覚醒ゲージ）を描画する */
    void DrawHud(bool nearReturnPortal);
    /** @brief 武器一覧と戻りポータルのラベルを描画する */
    void DrawWeaponHud(bool nearReturnPortal);

    DirectXCommon* dxCommon_ = nullptr;
    Input* input_ = nullptr;
    Audio* audio_ = nullptr;
    SrvManager* srvManager_ = nullptr;
    ParticleManager* pm_ = nullptr;

    GrayscaleEffect* grayscaleEffect_ = nullptr;
    ImageFilter* imageFilter_ = nullptr;
    HsvFilter* hsvFilter_ = nullptr;

    GlassShatterEffect glassShatter_;
    std::unique_ptr<Sprite> glassShatterBgSprite_;

    /** @brief 解放時に暗転+斬撃線ごと凍った画面を砕いて素の世界を見せる演出 */
    GlassShatterEffect finisherShatter_;

    /** @brief 空間に走るガラス質の刃パーティクル */
    BladeFlashEffect bladeFlash_;
    /** @brief 近接コンボの手応え演出（刃の軌跡・締めの重さ・振りの向きの斬撃線、F6で調整） */
    ComboFeelDirector comboFeel_;
    /** @brief 段ごとの加算モーションの編集パネル（F7、プレビュー中はゲームを止める） */
    ComboMotionEditor motionEditor_;
    /** @brief プレイヤー中心の空間歪み（レンズ歪み+色収差） */
    SpaceDistortionEffect spaceWarp_;
    /** @brief 3Dの後・UIの前に画面全体へ掛けるエフェクトの列（順番はpost_process.json） */
    PostProcessStack postProcess_;
    /** @brief 解放時にダミーを切断破片へ差し替える演出 */
    MeshSliceEffect dummySlice_;
    /** @brief 操作パネルの見本の図形と色をプレイヤーの近くに描く（パネルで出すまでは描かない） */
    engine::graphics::PrimitivePreview primitivePreview_;

    std::unique_ptr<SpriteCommon> spriteCommon_;
    std::unique_ptr<ModelCommon> modelCommon_;
    std::unique_ptr<Object3dCommon> objectCommon_;
    std::unique_ptr<ShadowManager> shadowManager_;
    std::unique_ptr<Camera> camera_;
    /** @brief ステージの空を描く天球 */
    std::unique_ptr<Skydome> skydome_;

    // 境界ブロック（level01.jsonから読み込む、本番ステージと共通の形状）
    Model* modelBlock_ = nullptr; // 実体はModelManagerが所有・共有する
    // 背景の街並みはStageEditorのkind="background"配置物（battletest.json）として管理する
    // C++側では生成しないため、エディタでの追加・削除がそのまま保存される

    // ワープポータル（トレーニングルームへ戻る）
    WarpCrystalPortal warpPortal_;

    // プレイヤー
    std::unique_ptr<Player> player_;

    // 訓練マネキン
    Model* modelDummy_ = nullptr; // 実体はModelManagerが所有・共有する
    std::vector<Dummy> dummies_;

    // ロックオン（Shift長押し中だけ最寄りの生存ダミーを自動ロック乱舞/コンボの誘導先・プレイヤーの向き・カメラ寄せに使う）
    std::optional<size_t> lockedDummyIndex_; ///< ロック中のダミーの添字（ロックしていなければ空）
    /** @brief ロック中のダミーを返す（ロックしていないか添字が範囲外ならnullptr） */
    const Dummy* LockedDummy() const {
        return lockedDummyIndex_ && *lockedDummyIndex_ < dummies_.size() ? &dummies_[*lockedDummyIndex_] : nullptr;
    }

    // 武器
    WeaponManager* weaponManager_ = nullptr;
    float weaponCycleTimer_ = 0.0f;

    // 弾丸
    BulletPool bulletPool_;

    // ワープ演出
    float warpPulseTimer_ = 0.0f;

    // スタイリッシュランク（右上表示、実際に命中した時だけ加点、同じ技の連発は減衰）
    StyleMeter styleMeter_;

    // 覚醒ゲージUI
    HudLayer hud_;

    // フィニッシャースラッシュ演出の進行状態
    bool finisherActive_ = false;
    int finisherLineIdx_ = 0;
    float finisherBeatTimer_ = 0.0f;
    std::vector<finisherEffects::BeatSlash> finisherSlashes_; ///< 刻んだ斬撃線（解放の瞬間に、この線に沿って画面を割る）

    /** @brief 大技演出中の画面暗転オーバーレイ */
    std::unique_ptr<Sprite> finisherOverlay_;

    std::unique_ptr<SwingGrab> swingGrab_;
    std::unique_ptr<MeleeBladeSweep> bladeSweep_;
    const void* rampageTarget_ = nullptr; ///< 連撃の間に別の的へ乗り移らないための識別子
    std::optional<AABB> meleeHitRange_;
    std::optional<AABB> skillHitRange_;
    std::unique_ptr<HitboxOverlay> hitboxOverlay_; ///< 当たり判定の線と凡例
    bool showColliders_ = false; ///< 当たり判定を出すか（HitboxViewの操作とポーズメニューで切り替える）
    HitboxViewParts hitboxParts_; ///< 当たり判定のどの種類を出すか（ポーズメニューの内訳で切り替える）
    bool showHud_ = true; // F4でテスト用HUDを一括表示・非表示

    FontRenderer fontRenderer_;
    PauseMenu pauseMenu_; ///< Pauseキーで開く一時停止画面（退出項目はトレーニングへ戻る）
    ComboTrial comboTrial_; ///< ポーズメニューから始めるコンボ練習（Resources/Config/combo_trials.json）
};

} // namespace engine::game
