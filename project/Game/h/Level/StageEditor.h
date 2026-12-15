/**
 * @file StageEditor.h
 * @brief レベル実体、編集パネル、中央ビュー制御を統括するステージエディタ
 * @note オブジェクトの生成・毎フレームUpdate/Drawは通常ビルドでも動くレベルの実体そのものであり、
 * F2で開くImGuiパネル（Hierarchy/Inspector）だけがUSE_IMGUIビルド限定のデバッグ機能
 * ロジックはノードグラフ（GraphEditor）側の役目なので、ここではトリガーのフラグを立てるまでしかやらない
 */
#pragma once
#include "TextBufferCapacity.h"
#include "IPositionTarget.h"
#include "CollisionConfig.h"
#include "EditorHistory.h"
#include "StageEditorSnap.h"
#include "EnemyTypeEditor.h"
#include "GameModeLibrary.h"
#include "LevelGraphRunner.h"
#include "LevelLoader.h"
#include "ModelThumbnailBaker.h"
#include "StageEditorContentFactory.h"
#include "StageEditorEventConnection.h"
#include "StageEditorViewport.h"
#include "StageEditorTypes.h"
#include "TriggerVolume.h"
#include "Weapon.h"
#include "Object3dRenderQueue.h"
#include <functional>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace engine {
class Input;
}
namespace engine::graphics {
class Model;
class ModelCommon;
class Object3d;
class Camera;
class ParticleManager;
}

namespace engine::game {

class KnightEnemy;
class EnemyEntity;
class IEnemyEntity;
class FontRenderer;
class UILayout;
class StageEditorSelectionService;
class StageEditorHierarchyPanel;
class StageEditorInspectorPanel;
class StageEditorEventPanel;
class StageEditorGameModePanel;
class StageEditorLevelPanel;
class StageEditorWorkflowPanel;
class ObjectKind;

/**
 * @brief レベルデータの読み書きと配置物の実行および編集UIを統括する
 *
 * JSONに保存する編集データとゲーム中に動作する実体を対応付ける
 * 編集入力と表示は専用サービスへ委譲して配置物の所有権とライフサイクルを管理する
 */
class StageEditor {
    friend class StageEditorSelectionService;
    friend class StageEditorHierarchyPanel;
    friend class StageEditorInspectorPanel;
    friend class StageEditorEventPanel;
    friend class StageEditorGameModePanel;
    friend class StageEditorLevelPanel;
    friend class StageEditorWorkflowPanel;
    friend class ObjectKind;

public:
    // 編集パネルと中央ビューの操作判定で共有するレイアウト定数
    // 画面座標のテキストがパネルに隠れるかの判定にも使う
    static constexpr float kToolbarHeight = 112.0f;
    static constexpr float kLeftPanelWidth = 280.0f; // ヒエラルキー＋アセットパレットの列
    static constexpr float kRightPanelWidth = 300.0f; // 詳細設定(インスペクタ)の列

    // ステータスバーへ出すメッセージの表示秒数（内容の重要度に応じて使い分ける）
    static constexpr float kStatusBriefSeconds = 1.5f;
    static constexpr float kStatusShortSeconds = 2.0f;
    static constexpr float kStatusNormalSeconds = 3.0f;
    static constexpr float kStatusLongSeconds = 4.0f;
    static constexpr float kStatusVeryLongSeconds = 5.0f;

    // unique_ptr<KnightEnemy>/<EnemyEntity>をObjectEntryが持つため、それらの完全な定義が無い
    // 翻訳単位（BaseScene経由でStageEditorを持つ全シーン等）でも安全にコンパイルできるよう、
    // コンストラクタ/デストラクタは両方とも.cpp側（KnightEnemy.h/EnemyEntity.hをインクルード済みの場所）で
    // 定義する（暗黙生成に任せると、生成先の翻訳単位でobjects_絡みの完全性チェックが走ってしまうため）
    /** @brief 空のステージエディタを構築する */
    StageEditor();
    /** @brief 保持しているレベル実体と外部参照を破棄する */
    ~StageEditor();

    /**
     * @brief 現在レベルを開いているStageEditorを返す（ノードグラフの配置物操作ノードが名前引きに使う）
     * @return Open()済みのStageEditor、無ければnullptr
     * @note シーンは同時に1つしか動かないため、最後にOpen()したものを有効とする、Finalize()で解除する
     */
    static StageEditor* GetActive() {
        return sActiveEditor;
    }
    /** @brief 開いているレベルのJSONの場所 */
    const std::string& GetLevelPath() const {
        return levelPath_;
    }
    /**
     * @brief 配置物ごとに、配置の情報とワールドの位置を渡してfnを呼ぶ（画面に固定する文章などは除く）
     * @note 自動テストプレイが、変えた配置物の近くへプレイヤーを移す時に使う
     */
    void ForEachWorldObject(const std::function<void(const ObjectDesc&, const Vector3&)>& fn) const;

    /**
     * @brief レベルJSONを読み込み、配置物とトリガーを生成する
     * @param levelPath 読み込むレベルJSONのパス
     * @param modelCommon 配置物のモデル生成に使用する共通処理
     * @param camera 編集ビューとカメラポイントに使用するカメラ
     */
    void Open(const std::string& levelPath, engine::graphics::ModelCommon* modelCommon, engine::graphics::Camera* camera);

    /**
     * @brief GPUの使用完了を待ってからレベル実体と外部参照を破棄する
     * @note 複数回呼んでも安全で、シーンの終了処理から明示的に呼び出す
     */
    void Finalize();

    /** @brief 現在の内容をOpenで指定したパスへ書き戻す */
    void Save();

    /**
     * @brief 毎フレーム呼ぶF2でパネルの表示/非表示を切り替える
     * @param input 編集操作に使用する入力
     * @param playerPos トリガー判定に使用するプレイヤー位置
     * @note トリガー判定（フラグを立てる処理）はパネルの表示状態に関係なく常に行う
     */
    void Update(engine::Input* input, const Vector3& playerPos);

    /**
     * @brief 生成済みオブジェクトのトランスフォームを反映する（Draw前に毎フレーム呼ぶ）
     * @param pm        敵エンティティのパーティクル演出に使う（enemy_knight配置が無ければnullptrでよい）
     * @param playerPos 敵のAIターゲットに使う（enemy_knight配置が無ければ既定値でよい）
     * @note enemy系配置は、エディタ表示中（IsVisible）は編集用に位置を固定して非表示中は
     * 実際のAI/重力Update()を回す（編集中に止めるのはPlayerと同じ決まり）
     */
    void UpdateObjects(engine::graphics::ParticleManager* pm = nullptr, const Vector3& playerPos = { });

    /** @brief 生成済みオブジェクトを3D描画パスへ描画する */
    void DrawObjects();

    /**
     * @brief 配置物の見た目モデルをシャドウマップへ描く
     * @note シーンのシャドウパス内（ModelCommon::BeginShadowPass()の後）で呼ぶこと、敵は対象外
     */
    void DrawObjectShadows();
    /** @brief 表示中の配置モデルを法線キャプチャへ描く */
    void DrawObjectNormals();

    /**
     * @brief kind=="ui_text"の配置物をFontRendererへ描画コマンドとして積む
     * @param font 呼び出し元シーンが所有するFontRenderer、fontRenderer_.Reset()の後、Draw()の前に呼ぶこと
     * @note textSpace=="world"の配置物はcamera_の現在位置を基準にスクリーン座標へ投影する（sceneShared::WorldToScreenと同じ変換）
     */
    void DrawUIText(FontRenderer& font) const;

    /**
     * @brief このフレーム中にDrawObjects()が呼ばれ済みかどうか
     * @return 描画済みの場合はtrue
     * @note Scene::Draw()内でHUDより前に自分でDrawObjects()を呼んだ場合、
     * BaseScene::Render()側の自動呼び出しをスキップしてブロックの二重描画/UI上乗せを防ぐために使う
     */
    bool WasObjectsDrawnThisFrame() const {
        return objectsDrawnThisFrame_;
    }

    /**
     * @brief 配置済みのナイト敵一覧を返す
     * @return エディタが所有する生存期間限定のナイト敵ポインタ一覧
     * @note 戦闘判定はシーン側が一覧を走査して行う
     */
    std::vector<KnightEnemy*> GetKnights();

    /**
     * @brief 武器種別が設定されたkind=="enemy_basic"の配置物一覧を返す（毎フレーム呼ぶ想定）
     * @return エディタが所有する生存期間限定のEnemyEntityポインタと武器種別/ボス指定の一覧
     * @note 倒して奪取できる武器持ち敵をコード側で決め打ちせず、レベル側の配置とInspector設定だけで
     * 増減・変更できるようにするための仕組み（GetKnights()と同じ規約）
     */
    std::vector<CombatEnemyRef> GetCombatEnemies() const;
    /** @brief 敵グループの全滅を待つ条件ごとに、成立したかと見ている敵の様子を返す（自動テストプレイの監視用） */
    std::vector<EnemyGroupWatch> CollectEnemyGroupWatches() const;

    /**
     * @brief kind=="breakable"で未破壊の配置物一覧を返す（毎フレーム呼ぶ想定）
     * @return HP/破壊フラグへの可変参照を含む一覧、ヒット判定と爆風ダメージはシーン側が行う
     * @note 破壊時はシーン側がdestroyedをtrueにしてあわせてGameFlagsのbroken_<name>を立てること
     */
    std::vector<BreakableRef> GetBreakables();
    /** @brief 開き始めた扉の足元を取り出し通知を消費する */
    std::vector<Vector3> ConsumeOpenedGatePositions();

    /**
     * @brief kind=="pickup"の回収状況を返す（HUDのx / y表示用）
     * @param outCollected 回収済み個数
     * @param outTotal 有効な収集物の総数
     */
    void GetPickupCounts(int& outCollected, int& outTotal) const;

    // 名前引きの配置物操作（ノードグラフのSetObjectVisible/TeleportObject/MoveObject/SetObjectEnabledノードから使う）
    /** @brief 配置物の表示/非表示を切り替える（レベルJSONには保存しない一時状態） @return 名前が見つかればtrue */
    bool SetObjectVisibleByName(const std::string& name, bool visible);
    /** @brief 配置物のローカル位置を即座に書き換える @return 名前が見つかればtrue */
    bool TeleportObjectByName(const std::string& name, const Vector3& position);
    /** @brief 配置した敵を世界の位置へ置き直す（進行を止めている間も、その位置に留まるよう配置情報も書き換える） @return その敵が見つかればtrue */
    bool PlaceEnemyAt(const EnemyEntity* enemy, const Vector3& worldPosition);
    /** @brief 配置物のローカル位置をseconds秒かけて目標へ補間移動させる（0以下なら即座） @return 名前が見つかればtrue */
    bool MoveObjectByName(const std::string& name, const Vector3& target, float seconds);
    /** @brief 配置物の有効/無効を上書きする（activationFlagより優先、レベルJSONには保存しない） @return 名前が見つかればtrue */
    bool SetObjectEnabledByName(const std::string& name, bool enabled);

    /**
     * @brief solid=trueのオブジェクトのワールドAABB一覧を返す（毎フレーム呼ぶ想定）
     * @return 現在の配置状態から構築したワールドAABB一覧
     * @note ブロックの追加・移動・削除がそのまま次フレームの当たり判定に反映される
     */
    std::vector<engine::AABB> GetSolidColliders() const;
    /** @brief 敵の体を除いた、壁と床だけの当たり判定の一覧を返す（技で動かす先が壁の中かを調べる時に使う） */
    std::vector<engine::AABB> GetTerrainColliders() const;
    /** @brief まだ壊れていない置いてある爆弾の箱の一覧（自動テストの監視が、敵のめり込みを調べるのに使う） */
    std::vector<engine::AABB> GetPlacedBombBounds() const {
        return CollectBombBlockers();
    }
    /** @brief 読み込んだ時点の置物1つ（自動テストプレイで地形への埋まりと敵との重なりを調べる） */
    struct PlacementItem {
        std::string name; ///< 配置データの修正箇所を特定する名前
        Vector3 center {}; ///< 親の移動を含めた設置位置
        AABB bounds {}; ///< 地形との重なりを測るための配置時の箱
        bool pickup = false; ///< 浮いて回る回収物は中心が埋まった時だけ知らせる
        bool bomb = false; ///< 爆風を持つ置物だけが敵を押し戻す
    };
    /** @brief 読み込み時の埋まりを調べるために有効な置物の名前と箱を返す */
    std::vector<PlacementItem> GetPlacementItems() const;
    /** @brief 配置時から動いた置物も調べられるよう現在の位置を渡す */
    void ForEachActivePlacement(const std::function<void(const std::string&, const Vector3&)>& visit) const;
    /** @brief 武器の有無にかかわらず爆弾で押し戻す対象の敵を配置名とともに渡す */
    void ForEachBombBlockingEnemy(const std::function<void(const std::string&, const EnemyEntity&)>& visit) const;
    /** @brief 今のブランコ一本の姿（つかまる取っ手の位置と、飛び出す勢いを場面が求めるのに使う） */
    struct SwingState {
        std::string name; ///< 配置物の名前、つかまっている間に同じブランコを探し直す
        Vector3 pivot {}; ///< 支点のワールド位置
        float length = 0.0f; ///< 支点から取っ手までの長さ
        float angle = 0.0f; ///< 真下からの角度（正で取っ手が +X側）
        float angularSpeed = 0.0f; ///< 毎秒の角度の変わる量
    };
    /** @brief 動いているブランコの今の姿を全部返す（見えていない物と止まっている物は除く） */
    std::vector<SwingState> GetSwingStates() const;
    /**
     * @brief カメラが動ける範囲を測るための当たり判定の一覧を返す（敵の体と、条件で開く扉を除いた地形だけ）
     * @note 扉はせり上がって開くので、含めるとその間だけステージの上端が伸び、空中にいるとカメラが上へ付いていく
     */
    std::vector<engine::AABB> GetCameraBoundColliders() const;
    /** @brief 条件が成立するまで道を塞いでいる、まだ閉まっている扉の当たり判定の一覧を返す（画面外の敵を指す矢印が扉の向こうを指さないように使う） */
    std::vector<engine::AABB> GetClosedGateColliders() const;

    /**
     * @brief 編集UIが表示中か返す
     * @return 編集UIが表示中の場合はtrue
     */
    bool IsVisible() const {
        return visible_;
    }
    /** @brief エディタをゲームのウィンドウの中に表示するかを返す */
    bool UsesGameWindow() const {
        return visible_ && !viewportFocusMode_;
    }
    /** @brief ゲーム画面のプレビュー用テクスチャと表示範囲（UV）を設定する */
    void SetGamePreview(uint64_t textureId, float u0, float v0, float u1, float v1) {
        previewTextureId_ = textureId;
        previewU0_ = u0; previewV0_ = v0; previewU1_ = u1; previewV1_ = v1;
    }

    /**
     * @brief エディタ表示中にゲーム更新を停止すべきか返す
     * @return 編集停止モードの場合はtrue
     */
    bool ShouldPauseGame() const {
        return visible_ && !playTestMode_;
    }
    /** @brief ゲームの進行（敵のAIと重力・動く仕掛け・レベルのグラフ）を止める（ポーズ中や開始演出の間、見た目の位置だけは追従させる） */
    void SetGameplayHeld(bool held) {
        gameplayHeld_ = held;
    }
    /** @brief 敵をプレイヤーからも押し離すか（プレイヤーのいるシーンが毎フレーム決める、乱舞で密着させる間などはfalse） */
    void SetEnemiesAvoidPlayer(bool avoid) {
        enemiesAvoidPlayer_ = avoid;
    }
    /** @brief 敵を爆弾の外へ押し戻すか（falseでも当たった記録は積む、火が付いて爆発する爆弾なら敵を止めずに通す） */
    void SetEnemiesBlockedByBombs(bool blocked) {
        enemiesBlockedByBombs_ = blocked;
    }
    /** @brief 敵が歩いて爆弾にぶつかった記録（押し戻す前の箱と位置でシーン側が爆弾を転がす判定に使う） */
    struct EnemyBombBump {
        engine::AABB body {}; ///< 押し戻す前の敵の体の箱（爆弾と重なっている）
        float enemyX = 0.0f; ///< 押し戻す前の敵のX
        const EnemyEntity* enemy = nullptr; ///< 持ち上げる敵を識別するための非所有参照
    };
    /** @brief 直前のUpdateObjectsで歩いて爆弾にぶつかった敵の一覧（UpdateObjectsのたびに作り直す、ボスと倒れた敵は入らない） */
    const std::vector<EnemyBombBump>& GetEnemyBombBumps() const {
        return enemyBombBumps_;
    }

    /**
     * @brief Player/EnemyEntity/KnightEnemy等、レベルJSONに属さないランタイム上の実体をエディタで
     * 選択・ドラッグ移動できるようにする（Scene::Initialize等で、対象生成後に1回呼ぶ）
     * @param name     Hierarchy上の表示名（一意にすること同名を渡すと既存の登録を上書きする）
     * @param positionTarget 実体側が提供する位置の取得と更新の操作
     * @note 対象の寿命はシーンが管理する、エディタで変更した座標はJSONへ保存しない
     */
    void RegisterExternalEntity(const std::string& name, IPositionTarget* positionTarget,
        std::function<int()> getVisualPreset = { },
        std::function<void(int)> setVisualPreset = { },
        std::function<void(const std::string&, const std::string&)> setStaticVisualModel = { },
        std::function<std::string()> getStaticVisualModel = { },
        std::function<std::string()> getStaticVisualTexture = { });
    /**
     * @brief トリガーのspawnsWaterSplashが成立した瞬間に呼ぶコールバックを登録する
     * @note 水しぶきの実体（パーティクル発生）はシーン側の責務のため、StageEditorはここでは何もしない
     */
    void SetWaterSplashCallback(std::function<void(const Vector3&)> callback) {
        onWaterSplashRequested_ = std::move(callback);
    }
    /**
     * @brief レベルの空の画像が変わった時（読み込み・エディタで選び直し・元に戻す）に呼ぶコールバックを登録する
     * @note 空の実体はシーンが持つので、StageEditorは画像の場所を渡すだけ
     */
    void SetSkyChangedCallback(std::function<void(const std::string&)> callback) {
        onSkyChanged_ = std::move(callback);
    }
    /** @brief レベルの空の画像（空なら既定の空） */
    const std::string& GetSky() const {
        return sky_;
    }
    /** @brief レベルのゲームの型のid（空なら横スクロール） */
    const std::string& GetGameMode() const {
        return gameMode_;
    }
    /** @brief 道に沿って進む型の道（通る順） */
    const std::vector<PathPointDesc>& GetPath() const {
        return path_;
    }
    /** @brief エディタのテストプレイ中か */
    bool IsPlayTestMode() const {
        return playTestMode_;
    }
    /** @brief 編集カメラを指定の位置が画面の中央に来るよう動かす（記録の欄などほかの部品から使う入口） */
    void FocusEditorCamera(const Vector3& worldPosition) {
        FocusCameraOn(worldPosition);
    }
    /** @brief 今のレベルの常駐のグラフのファイル（空なら無し、ノードエディタが今のレベルのグラフを開くのに使う） */
    const std::string& GetResidentGraphPath() const {
        return graphPath_;
    }
    /** @brief このグラフが今のレベルでどう使われているかを普通の言葉で返す（使われていなければ空、StageEditorGraphLink.cpp） */
    std::string DescribeGraphUse(const std::string& path) const;
    /** @brief このグラフを今のレベルの常駐のグラフにして、動かし直す（元に戻せる） */
    void UseAsResidentGraph(const std::string& path);
    /** @brief 今の設定でレベルのグラフを最初から動かし直す（保存したグラフの中身が反映される） */
    void RestartLevelGraphs();
    /** @brief プレイヤーの出る位置からテストを始める（ステージエディタを開いていない時は何もしない） */
    void PlayTestFromSpawn();

private:
    /** @brief 今選んでいる物の種類（操作の振る舞いは種類ごとのクラスが持つ） */
    enum class SelKind { kNone,
        kObject,
        kTrigger,
        kExternal };

    // 1オブジェクト定義ぶんの編集単位（"row"は複数インスタンスを1エントリにまとめる）
    // kind=="prop"ならinstancesを使い、kindがenemy系ならknight/enemyのどちらかだけが生成される
    /** @brief 配置物1件ぶんの編集データと、生成済みランタイム実体（見た目のみ/ナイト/汎用敵のいずれか）を束ねる */
    struct ObjectEntry {
        /** @brief この配置物が現在所有する敵の識別番号 */
        uint64_t enemyInstanceId = 0;
        ObjectDesc desc;
        std::vector<std::unique_ptr<engine::graphics::Object3d>> instances;
        std::unique_ptr<KnightEnemy> knight;
        std::unique_ptr<EnemyEntity> enemy;
        int patrolTargetIndex = 0; // patrolRoute上で現在向かっているWaypoint番号を保持する
        Vector3 authoredPosition = { }; // ギミック演出やテスト終了後に戻す編集時の基準位置
        float runtimeTimer = 0.0f; // 条件成立後の遅延と演出経過時間を保持する
        bool conditionWasMet = false;
        bool runtimeActive = true;
        bool previousActivationFlag = false; // 前フレームの有効化フラグ
        bool activationFlagInitialized = false; // フラグ履歴の初期化済み状態
        bool fallFloorWasSolid = true; // "fall"ギミック用: 直前フレームの床の有無（崩落/復帰の瞬間だけ砂ぼこりを出す判定に使う）
        float healTimer = 0.0f; // healer用: 次の回復までの経過秒数（runtimeTimerは出現の遅れに使うので分ける、共有すると遅れて出た回復役が消えたり出たりする）
        bool healChanneling = false; // healer用: 詠唱（回復発動までのタメ）中かどうか
        int healChannelHpAtStart = 0; // healer用: 詠唱開始時のHP、詠唱中に減ったら被弾＝中断とみなす
        bool pickupCollected = false; // pickup用: 回収済みなら描画・判定から外す
        WeaponType enemyWeapon = WeaponType::kSword; // enemy_basic用: 実体を作った時に決めた持たせる武器（抽選した時は配置のweaponTypeと違う）
        int breakableHp = 0; // breakable用: 残りHP（RegenerateInstancesでdesc.breakableHpから初期化）
        bool breakableDestroyed = false; // breakable用: 破壊済みなら描画・判定から外す
        bool visibleOverride = true; // グラフのSetObjectVisibleで切り替える一時的な表示状態
        int enabledOverride = -1; // グラフのSetObjectEnabledによる上書き（-1: 無し / 0: 無効 / 1: 有効）
        bool graphMoveActive = false; // グラフのMoveObjectによる補間移動中か
        Vector3 graphMoveFrom = { };
        Vector3 graphMoveTo = { };
        float graphMoveTimer = 0.0f;
        float graphMoveDuration = 0.0f;

        /** @brief ナイト型・汎用のどちらであっても敵の本体を返す（敵でなければnullptr） */
        IEnemyEntity* EnemyBody() const;
    };

    /** @brief objects_内の配置物の番号を返す（種類クラスへ配置物を渡す時に使う） */
    int IndexOf(const ObjectEntry& entry) const {
        return static_cast<int>(&entry - objects_.data());
    }
    /** @brief pickup配置物の回収判定と演出（プレイヤーが半径内に入ったら回収して覚醒ゲージを増やす） */
    void UpdatePickupEntry(ObjectEntry& entry, engine::graphics::ParticleManager* pm, const Vector3& playerPos);
    /** @brief グラフのMoveObjectによる補間移動を1フレーム進める */
    void UpdateGraphMove(ObjectEntry& entry, float dt);
    /** @brief 名前から配置物を探す（無ければnullptr） */
    ObjectEntry* FindEntryByName(const std::string& name);
    /** @brief 名前から配置物の設定を探す（無ければnullptr） */
    const ObjectDesc* FindDescByName(const std::string& name) const;

    /**
     * @brief モデル+テクスチャの組み合わせをキャッシュから探して無ければロードして登録する
     * @param modelPath OBJファイルパス
     * @param texPath テクスチャパス
     * @return キャッシュ済み、または新規ロードしたModelへのポインタ
     */
    engine::graphics::Model* GetOrLoadModel(const std::string& modelPath, const std::string& texPath);

    /** @brief モデル/軸/個数など構造が変わったときの再構築（instances/knight/enemyを作り直す） */
    void RegenerateInstances(ObjectEntry& entry);
    /** @brief 描画に使った実体を破棄する前に、GPUがそれを使い終わるのを待つ（描画の準備ができていなければ何もしない） */
    void WaitForGpuIdle() const;
    /** @brief ファクトリが生成した配置データをレベル実体へ追加する */
    void AppendGeneratedContent(StageEditorGeneratedContent content);
    /** @brief 位置/回転/スケールだけを既存instancesへ反映する軽量パス（kind=="prop"専用） */
    void RefreshTransforms(ObjectEntry& entry);
    /** @brief 回復役の詠唱を1フレーム進める、詠唱中に体力が減れば中断して終われば周りの敵を回復する */
    void UpdateHealerEntry(ObjectEntry& entry, engine::graphics::ParticleManager* pm);
    /** @brief 回復役のまわりの倒れていない敵を回復して緑の波と光の筋を出す（pmが無ければ回復だけ行う） */
    void ApplyHealPulse(const ObjectEntry& entry, engine::graphics::ParticleManager* pm) const;
    /**
     * @brief enemy系エントリ1つぶんの毎フレーム処理
     * @note エディタ表示中はdesc.positionを実体へ書き戻して静止表示（RefreshVisualTransforms相当）、
     * 非表示中は実体の本物のUpdate()（AI/重力）を回して逆にdesc.positionへ現在地を書き戻す（表示専用、保存はしない）
     */
    void UpdateEnemyEntry(ObjectEntry& entry, engine::graphics::ParticleManager* pm, const Vector3& playerPos);
    /** @brief 全員の移動が終わった後に、重なった敵どうしを横へ押し離す（ボスは動かさず相手だけ押す、playerPositionを渡すとプレイヤーからも離す） */
    void SeparateOverlappingEnemies(const std::vector<engine::AABB>& walls, const std::optional<Vector3>& playerPosition);
    /** @brief 置いてある爆弾にめり込んだ敵を横の近い側へ出す（ボスは技の動きを止めないよう対象にしない、高さは変えないので爆弾に登らない） */
    void PushEnemiesOutOfBombs(const std::vector<engine::AABB>& bombs);
    /** @brief 歩く敵の高さを地形に合わせる（壁を登る・段差に乗る・足場から落ちる、ボスと巡回する敵は配置どおり） */
    void UpdateEnemiesOnTerrain(const std::vector<engine::AABB>& solids);
    /** @brief 落とした武器と撃破後に浮かべる武器を地形に合わせる（進行を止めている間に倒した敵の武器も天井に刺さらないように） */
    void ResolveDroppedWeapons(const std::vector<engine::AABB>& solids);
    /** @brief 敵の位置の真下にある床の上で、倒れた体を置く高さを返す（床が無ければ空） */
    std::optional<float> FindCorpseFloorY(const Vector3& position, const std::vector<engine::AABB>& solids) const;
    /** @brief 配置物を今の当たり判定の対象にするかを返す、ギミックの動きで一時的に消えているかは見ない */
    bool IsSolidColliderEntry(const ObjectEntry& entry, bool includeEnemyBodies, bool includeGates, const ObjectDesc* ignored) const;
    /** @brief 地形の描画モデルの三角形を1枚ずつ囲む箱をresultの後ろへ足す、モデルを読んでいなければ何もしない */
    void AppendMeshColliders(const ObjectDesc& desc, const Vector3& basePos, std::vector<engine::AABB>& result) const;
    /** @brief solid=trueの配置物のワールドAABB一覧（includeEnemyBodies=falseなら敵の体を除いた地形だけ） */
    std::vector<engine::AABB> CollectSolidColliders(bool includeEnemyBodies, bool includeGates = true,
        const ObjectDesc* ignored = nullptr, bool extendGates = true) const;
    /** @brief まだ壊れていない置いてある爆弾の箱の一覧（プレイヤーは通り抜けられるが、敵は手前で止める） */
    std::vector<engine::AABB> CollectBombBlockers() const;
    /** @brief 敵を倒す等の条件が成立するまで道を塞ぐ扉で、まだ条件が成立していないか */
    static bool IsClosedGate(const ObjectDesc& desc);
    /** @brief 敵を倒す等の条件が成立すると開く扉か（条件成立で消える当たり判定持ちのギミック） */
    static bool IsGate(const ObjectDesc& desc);
    /** @brief 閉じている扉の当たり判定を、ほかの当たり判定の上端まで伸ばす（カメラの移動範囲は変えない） */
    static void ExtendGatesToStageTop(std::vector<engine::AABB>& colliders, const std::vector<size_t>& gateIndices);

    /** @brief 削除・Open()の再読み込み・破棄の前に、enemy_basic配置分をEnemyRegistryから解除する（ダングリングポインタ防止） */
    void UnregisterEnemyEntity(const ObjectEntry& entry);
    /** @brief 敵の実体を作るたびに増やす再利用しない識別番号 */
    uint64_t nextEnemyInstanceId_ = 0;
    /** @brief 生成する敵に再利用しない番号を発行する */
    uint64_t AllocateEnemyInstanceId();
    /** @brief 配置物が所有する描画実体と敵実体を安全な順序で破棄する */
    void DestroyObjectRuntime(ObjectEntry& entry, bool waitForGpu);
    /** @brief enabledとactivationFlagを評価してゲーム側で有効な配置か返す */
    bool IsRuntimeActive(const ObjectDesc& desc) const;
    /** @brief ノーコード条件を評価して対応するゲームフラグへ反映する */
    void EvaluateEventConditions(float dt);
    /** @brief 有効化フラグと遅延から全配置物の実行状態を更新する */
    void UpdateRuntimeActivation(float dt);
    /** @brief 扉の配置全体を囲む箱の下端中央を通知へ追加する */
    void QueueOpenedGatePosition(const ObjectEntry& entry);
    /** @brief 実行中の配置物一件へ種別固有の更新を適用する */
    void UpdateRuntimeEntry(ObjectEntry& entry, engine::graphics::ParticleManager* pm,
        const Vector3& playerPos, float dt);
    /** @brief 敵に設定された巡回ルートへ沿って位置を更新する */
    bool UpdatePatrol(ObjectEntry& entry);
    /** @brief 回復役から回復された敵へ走る光の筋と、回復された敵から立ちのぼる粒を出す */
    void EmitHealLink(engine::graphics::ParticleManager& pm, const Vector3& from, const Vector3& to) const;

    /** @brief F2による編集セッションの開始と終了を処理する */
    void UpdateEditorVisibility(engine::Input* input);
    /** @brief 編集操作のキーボードショートカットを処理する */
    void HandleEditorShortcuts();
    /** @brief 現在のレイアウト状態に応じて編集パネルを表示する */
    void RenderEditorPanels();
    /** @brief 補助パネル（フラグ・イベント・グラフなど）を1つでも開いているか */
    bool HasOpenAuxPanel() const;
    /** @brief ゲームビューの下に固定した補助パネルの領域とタブ列を始める（開いている補助パネルが無ければfalse） */
    bool BeginAuxPanelArea();
    /** @brief BeginAuxPanelArea()がtrueだった時に、タブ列と領域を閉じる */
    void EndAuxPanelArea();
    /** @brief ゲーム画面のプレビューを描きビューポートでの入力をエディタへ渡す */
    void RenderGameViewport();
    /** @brief 編集停止とゲーム動作テストを切り替えて時間倍率を同期する */
    void SetPlayTestMode(bool enabled);

    /** @brief 階層パネルの実際の編集内容を描画する（StageEditorHierarchyPanel::Renderへ委譲） */
    void RenderHierarchy();
    /** @brief 中央シーンビューの上部に編集モードと補助パネルの操作を表示する */
    void RenderEditorToolbar();
#ifdef USE_IMGUI
    /** @brief ツールバーの1段目の前半に今のモードとここから遊ぶと保存と未保存の印と戻すとやり直すを並べる */
    void RenderToolbarSaveAndHistoryControls();
    /** @brief ツールバーの1段目の後半に変形ツールとスナップと編集とテストの切り替えを並べ、区切り線で段を閉じる */
    void RenderToolbarTransformAndPlayTestControls();
    /** @brief ツールバーの2段目に補助パネルの開け閉めのボタンを並べる、押すと対応する表示の印が反転する */
    void RenderToolbarPanelToggles();
    /** @brief ツールバーの3段目に置き方と追加と調整値と敵を作る画面と表示のメニューと使い方の操作を並べる */
    void RenderToolbarToolRow();
    /** @brief 置き方の設定のポップアップと文章UIの追加ボタンを出す、テストプレイ中は押せない */
    void RenderToolbarPlacementControls();
    /** @brief 表示とその他のボタンとそのポップアップを出す、ポップアップでは表示の切り替えと画面UIの印の表示を変える */
    void RenderToolbarDisplayMenu();
#ifdef _DEBUG
    /** @brief Debug起動の開始画面を選ぶ欄を出す、選んだら設定ファイルへ保存して結果を案内に出す */
    void RenderDebugStartSceneSelector();
#endif
    /** @brief ツールバーの右端に直前の操作の結果か今の状態に合った操作の案内を1行出す */
    void RenderToolbarStatusText();
#endif
    /** @brief ゲーム画面を広く確認するための最小操作バーを表示する */
    void RenderViewportFocusBar();
    /** @brief 詳細パネルの実際の編集内容を描画する（StageEditorInspectorPanel::Renderへ委譲） */
    void RenderInspector();
    /** @brief モデル/テクスチャをプリセットから選んで置ける一覧パネル選択中の配置物があればそれに適用、無ければ新規追加する */
    void RenderAssetPalette();
#ifdef USE_IMGUI
    /** @brief 新規配置と見た目の変更を切り替える選択欄を描画する、選択中の配置物へ差し替える状態ならtrueを返す */
    bool RenderAssetPaletteModeControls();
    /** @brief Resources配下のモデルファイルを走査して既知のプリセット以外を一覧へ収集する */
    void ScanDiscoveredAssets();
    /** @brief 推奨部品とプリセットと検出済み素材をタイル状に並べて描画する */
    void RenderAssetPaletteGrid(bool applyToSelection);
    /** @brief 検索条件に一致した素材1件のタイルを描画してクリック時の配置か差し替えを行う、描画したらtrueを返す */
    bool RenderAssetPaletteTile(const char* label, const char* model, const char* texture,
        int columns, bool applyToSelection, int& column);
#endif
    /** @brief 中央ビューに道の線と点を描く */
    void DrawPathOverlay() const;
    /** @brief クリックした所が道の点の近くなら、その点を掴む（掴んだらtrue、ほかの選択はしない） */
    bool BeginPathPointDrag(float mouseX, float mouseY);
    /** @brief 掴んでいる道の点をマウスに付いて動かして離したら確定する（掴んでいる間はtrue） */
    bool UpdatePathPointDrag();
    /** @brief レベルの空の画像を変えてシーンへ知らせる */
    void SetSky(const std::string& sky);
    /** @brief チェックポイントとトリガーの範囲を球と十字で描く */
    void DrawCheckpointAndTriggerGizmos();
    /** @brief 配置物1つの十字と選択の枠と当たり判定と親への線を描く、画面に固定した文字は2Dの印だけを描く */
    void DrawObjectGizmo(int i, const ObjectDesc& d);
    /** @brief 画面に固定した文字の位置に十字と枠と文言を2Dで描く */
    void DrawScreenAnchorMarker(const ObjectDesc& d, bool sel) const;
    /** @brief 有効化のフラグを持つ配置物へ、そのフラグを立てる物から線を引く */
    void DrawEventConnectionLines() const;
    /** @brief 位置を持つ外部の実体を十字で描き、選択中の物は大きく黄色にする */
    void DrawExternalEntityGizmos() const;
    /** @brief 範囲選択のドラッグ中だけ、始点からマウスまでの矩形を描く */
    void DrawBoxSelection() const;
    /** @brief チェックポイント・トリガー・配置物・イベント接続線・外部エンティティの補助表示（十字・AABB・接続線）を描画する */
    void DrawGizmos();

    /** @brief 画面中央(z=0平面)に新規の配置物を1つ追加して選択状態にする（+ボタン/アセットパレット共通） */
    void AddPropAtScreenCenter(const std::string& model, const std::string& texture);
    /** @brief WASD(+QEで奥/手前)でカメラを移動するImGuiのテキスト入力中は無効化する */
    void UpdateFreeCamera(engine::Input* input, float dt);

    /** @brief 3Dビュー上での左クリック選択とドラッグ移動（ImGuiウィンドウ上のマウスは無視する） */
    void UpdateViewportInteraction();
    /** @brief マウスが配置物のモデルの画面上の外接矩形に重なっているかを返す、重なっていればoutAreaに矩形の面積を入れる */
    bool FindModelHitArea(const ObjectEntry& entry, float mouseX, float mouseY, float& outArea) const;
    // UpdateViewportInteraction()の下請け（責務ごとに分割）
    /**
     * @brief クリック位置の対象を探す（印のすぐ近くの物を最優先して次にモデル外形に重なる物のうち画面上で小さい物、最後にkPickRadiusPx以内で最も近い物）
     * @param mouseX,mouseY 判定するスクリーン座標
     * @param outKind 見つかった対象の種別（見つからなければSelKind::kNoneのまま）
     * @param outIdx  見つかった対象のインデックス（見つからなければ-1のまま）
     * @return 何かヒットしたか
     */
    bool PickViewportTarget(float mouseX, float mouseY, SelKind& outKind, int& outIdx) const;
    /** @brief 左クリック時の選択処理（親子リンク待機中ならその接続、それ以外は選択+ドラッグ開始準備）を行う */
    void HandleViewportClick(float mouseX, float mouseY);
    /** @brief ドラッグ中の選択物を移動させる（Shift中はマウス垂直移動をZ移動、それ以外はXY平面移動） */
    void UpdateViewportDrag(float mouseX, float mouseY);

    /** @brief マウススクリーン座標をゲーム平面(z=0)上のワールド座標へ変換する */
    bool MouseToGround(float mouseX, float mouseY, Vector3& outWorld) const;

    /** @brief 親チェーンを解決したワールド位置を返す（親のZ回転も反映して循環は深さ上限で打ち切る） */
    Vector3 WorldPositionOf(const ObjectDesc& desc) const;
    /** @brief ワールド位置worldをdescの親から見た位置へ直す（ドラッグや親の付け替えで使う） */
    Vector3 LocalPositionOf(const ObjectDesc& desc, const Vector3& world) const;
    /** @brief candidateNameがselfNameの子孫かどうか（親に設定すると循環になる相手の判定） */
    bool IsDescendantOf(const std::string& candidateName, const std::string& selfName) const;

    /** @brief 空の名前・重複した名前に一意な自動名を振る（Open直後に呼ぶ） */
    void EnsureUniqueNames();

    /** @brief 編集カメラを指定ワールド位置が画面中央に来るよう移動する（奥行きは維持） */
    void FocusCameraOn(const Vector3& worldPosition);
    /** @brief 現在の選択物（配置物/トリガー/外部エンティティ）へカメラを寄せる、未選択ならプレイヤーへ */
    void FocusCameraOnSelection();
    /**
     * @brief プレイヤー実体を指定位置へ移してテストモードを開始する（配置した場所から即プレイして確かめる用）
     * @return RegisterExternalEntityで"Player"が登録されていなければfalse
     */
    bool StartPlayTestAt(const Vector3& worldPosition);
    /** @brief 選択中の配置物・トリガーを矢印キーで少しずつ動かす（スナップONならその間隔、OFFなら固定の微動量） */
    void NudgeSelection(float dx, float dy, float dz);
    /** @brief スナップONの間、z=0平面にスナップ間隔のグリッド線を描く */
    void DrawGridOverlay();
    /** @brief 画面中央のz=0平面上のワールド座標を返す（テンプレート生成の基準位置） */
    Vector3 ViewCenterOnGround() const;

    // ── ビューポート直接操作（画面上のハンドル、右クリックメニュー、範囲選択、親子付け）──
    /** @brief 変形ツール（W: 移動 / E: 回転 / R: 拡縮）、ハンドルの見た目とドラッグの意味が変わる */
    enum class TransformTool { kMove,
        kRotate,
        kScale };
    /**
     * @brief 選択物のワールド位置を返す（配置物/トリガー/外部エンティティ共通）
     * @return 何も選択していなければfalse
     */
    bool SelectionWorldPosition(Vector3& outWorld) const;
    /**
     * @brief クリック位置が選択物のハンドル（軸の矢印・回転リング・中央の四角）に乗っているか判定する
     * @param outAxis 乗っていた軸（1: X / 2: Y / 3: Z / 0: 中央）
     * @param outUniform 拡縮ツールで中央を掴んだ（全軸同時）ならtrue
     * @return ハンドルを掴んだならtrue
     */
    bool PickTransformHandle(float mouseX, float mouseY, int& outAxis, bool& outUniform) const;
    /** @brief 選択物にツールごとのハンドルを画面固定サイズで描く（DrawGizmosから呼ぶ） */
    void DrawTransformHandles();
    /** @brief 回転/拡縮ツールのドラッグを反映する（ドラッグ開始時の値へ、開始からの累積量を掛ける） */
    void UpdateRotateScaleDrag(float mouseX, float mouseY);
    /** @brief 範囲選択の矩形を確定して内側の配置物を選択する（小さすぎる矩形はクリック扱いで選択解除） */
    void FinishBoxSelect(float mouseX, float mouseY);
    /**
     * @brief 画面UI（UILayoutの位置項目）の印をクリック位置から探す
     * @param outLayout 見つかった項目のレイアウト
     * @param outIndex 見つかった項目のレイアウト内番号
     * @return 印の上をクリックしていたらtrue
     */
    bool PickUILayoutHandle(float mouseX, float mouseY, UILayout*& outLayout, size_t& outIndex) const;
    /** @brief 画面UIの位置項目を四角い印で描く（名前はマウスが乗った印と選択中の印にだけ出す、DrawGizmosから呼ぶ） */
    void DrawUILayoutHandles();
    /** @brief 右クリックのメニューに置ける物を並べ、選ばれた種類をatに置く */
    void RenderPlacementMenu(const Vector3& at);
    /** @brief 右クリックのメニューにひな形を並べ、選ばれた配置物の組をatに作る */
    void RenderTemplateMenu(const Vector3& at);
    /** @brief 右クリックメニューを描く（RenderEditorPanelsから毎フレーム呼ぶ） */
    void RenderViewportContextMenu();
    /**
     * @brief 種類に応じた既定値で配置物を指定位置へ追加して選択する
     * @param kind "prop" "pickup" "breakable" "enemy_basic" "spawn_point" "gimmick" "camera_point" "patrol_point" "ui_text"
     * @return 追加した配置物の添字
     */
    int AddObjectAt(const std::string& kind, const Vector3& position);
    /** @brief 指定したワールド座標にUI文字を追加しその番号を返す */
    int AddUITextAt(const Vector3& position, bool screenSpace = true);
    /** @brief トリガーを指定位置へ追加して選択する */
    void AddTriggerAt(const Vector3& position);
    /**
     * @brief 設定済みのトリガーを追加して、それだけを選択した状態にする（元に戻す履歴は呼び出し側で取る）
     * @param desc 追加するトリガーの設定
     */
    void AppendTriggerAndSelect(const TriggerDesc& desc);
    /**
     * @brief 文章UIを隠している間で、ビュー上で扱わない配置物か
     * @param desc 調べる配置物
     */
    bool IsHiddenUIText(const ObjectDesc& desc) const;
    /** @brief 隠している文章UIを除いた配置物すべてにvisit(番号, 配置情報)を呼ぶ（中央ビューで扱う物だけを回す） */
    void VisitShownObjects(const std::function<void(int, const ObjectDesc&)>& visit) const;
    /**
     * @brief 見た目の位置を変えずに親を付け替える
     * @param childIndex 子にする配置物
     * @param parentIndex 親にする配置物（-1で親を外す）
     */
    void SetParentPreservingWorld(int childIndex, int parentIndex);
    /** @brief 全配置物を選択する（Ctrl+A） */
    void SelectAllObjects();
    /** @brief 選択を解除する（Escape） */
    void ClearSelection();
    /** @brief 最後に追加した配置物だけを選択した状態にする */
    void SelectLastObject();
    /** @brief 敵を作る画面で作った種類の敵を画面中央に置いて選択する */
    void PlaceEnemyOfType(const EnemyTypeDef& type);

    TransformTool transformTool_ = TransformTool::kMove;
    SelKind hoverKind_ = SelKind::kNone; // マウス直下の対象（ハイライト表示用）
    int hoverIndex_ = -1;
    bool contextMenuRequested_ = false; // 右クリックの直後、次のRenderでメニューを開く
    SelKind contextKind_ = SelKind::kNone;
    int contextIndex_ = -1;
    Vector3 contextWorldPos_ = { }; // 右クリックした地面位置（生成メニューの配置先）
    Vector3 contextScreenPos_ = {};
    bool focusTextEditor_ = false;
    std::vector<EnemyBombBump> enemyBombBumps_; // 歩いて爆弾にぶつかった敵をシーンへ渡すための記録（毎フレーム作り直す）

    /** @brief 開くレベルのパスと描画に使う共通処理とカメラを覚え、ビューへカメラを渡す */
    void BindOpenedLevelContext(const std::string& levelPath, engine::graphics::ModelCommon* modelCommon,
        engine::graphics::Camera* camera);
    /** @brief 読み込んだレベルのスポーン位置や空や道などの設定を写してこのレベルが立てるフラグを戻す */
    void ApplyLoadedLevelSettings(const LevelData& data);
    /** @brief 読み込んだ配置の設定を配置物の一覧へ移す、dataの配置の設定は移した後の空の状態になる */
    void CreateObjectEntries(LevelData& data);
    /** @brief 配置物とトリガーの名前の末尾の番号を見て、新しく振る連番がそれらと重ならない所まで進める */
    void AdvanceSerialPastLoadedNames(const LevelData& data);
    /** @brief 読み込んだトリガーを作り直してチェックポイントを写す、前のトリガーは捨てる */
    void CreateTriggersAndCheckpoints(const LevelData& data);
#ifdef USE_IMGUI
    /** @brief 開いたレベルに合わせて入力欄と履歴と未保存の印を戻して復旧用ファイルが新しいかを調べる */
    void ResetEditSessionForOpenedLevel();
#endif
    /** @brief 編集操作のキー割り当てを上から順に見て、最初に押されたもの1つだけを実行する */
    void HandleEditActionShortcuts();
    /** @brief WとEとRで変形ツールを切り替える、右ボタンを押している間とCtrl中は切り替えない */
    void HandleTransformToolKeys();
    /** @brief 矢印キーで選択物か画面UIの印を少し動かす、1フレームに動かすのは最初に押された1つだけ */
    void HandleNudgeKeys();

    /** @brief Hierarchyツリーに1エントリ＋その子を再帰的に描く */
    void DrawHierarchyEntry(int index, int depthLevel);

#include "StageEditorState.inl"
};

} // namespace engine::game
