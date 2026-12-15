/** @file StageEditorTypes.h
 * @brief ステージエディタが外へ渡す型（戦う敵の参照・扉の条件の監視・壊せる配置物の操作）を定義するファイル
 */
#pragma once
#include "LevelLoader.h"
#include "IPositionTarget.h"
#include <functional>
#include "Weapon.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace engine::graphics {
class Object3d;
}

namespace engine::game {
class EnemyEntity;
class UILayout;
namespace stageEditor {

/** @brief kind=="enemy_basic"かつ武器種別を持つ配置物1件ぶんの参照（GetCombatEnemies()の戻り値） */
struct CombatEnemyRef {
    /** @brief 生成された敵の一意な識別番号 */
    uint64_t instanceId = 0;
    std::string name; ///< 配置物の名前
    WeaponType weaponType; ///< 持っている武器の種類、奪うとこの武器が手に入る
    bool hasWeapon = true; ///< falseなら武器を持たないモンスター（倒しても奪う物が無く、消えて覚醒ゲージになる）
    bool isStageBoss = false; ///< ステージのボスとして置いた敵か
    EnemyEntity* enemy = nullptr; // 非所有、StageEditorのobjects_が生存させる
};

/** @brief 敵グループの全滅を待つ条件が見ている敵1体の様子（自動テストプレイの監視用） */
struct WatchedEnemyState {
    std::string name; ///< 配置物の名前
    Vector3 position; ///< 今の位置
    int hp = 0; ///< 残りの体力
    bool defeated = false; ///< 倒された扱いか
    bool visible = true; ///< 見えているか
    bool active = true; ///< 有効か（無効中の敵は攻撃が当たらないので、生きていると倒し切れない）
    bool stageBoss = false; ///< ステージのボスか（段差に入り込んでも押し出されるので、埋まっているかは見ない）
};

/** @brief 敵グループの全滅を待つ条件1つの様子（自動テストプレイの監視用） */
struct EnemyGroupWatch {
    std::string conditionName; ///< 条件の配置物の名前
    std::string group; ///< 見ている敵グループ
    bool met = false; ///< 条件が成立しているか
    bool waitingSpawn = false; ///< まだ出ていない敵がいるか（出現待ちの間は成立しなくて当然）
    std::vector<WatchedEnemyState> enemies; ///< 出ている敵の様子
};

/** @brief 壊せる配置物のヒット判定と爆風に必要な読み取り専用の設定値 */
struct BreakableSettings {
    Vector3 scale; ///< 配置物の拡縮
    Vector4 color; ///< 壊せる物の色
    float radius; ///< 壊した時の爆風の半径、0以下なら爆風なし
    int playerDamage; ///< 爆風がプレイヤーに与えるダメージ
    int enemyDamage; ///< 爆風が敵に与えるダメージ
    bool isWall; ///< 当たり判定ありで爆風なしの物（壊せる壁）、壊すと敵を巻き込みながら吹き飛ぶ
    std::string_view name; ///< 配置物の名前、参照元のObjectDescが生きている間だけ使える
};

/** @brief 壊せる配置物への操作、HPと破壊フラグの格納先は外部へ公開しない */
class BreakableRef {
public:
    /** @brief 配置物が所有する実体と状態に対する非所有の操作を構築する */
    BreakableRef(const ObjectDesc& desc, const Vector3& position, int& hp, bool& destroyed,
        engine::graphics::Object3d* object)
        : desc_(&desc), position_(position), hp_(&hp), destroyed_(&destroyed), object_(object) { }
    /** @brief 判定と爆風に必要な設定だけを値として返す */
    BreakableSettings Settings() const {
        return { desc_->scale, desc_->breakableColor, desc_->breakableRadius,
            desc_->breakablePlayerDamage, desc_->breakableEnemyDamage,
            desc_->solid && desc_->breakableRadius <= 0.0f, desc_->name };
    }
    /** @brief 親の位置を足したワールド座標、この見え方を作った時に決まる */
    Vector3 GetPosition() const {
        return position_;
    }
    /** @brief 同じ壊せる物を識別するキーを返す */
    const void* TargetIdentity() const {
        return desc_;
    }
    /** @brief 外見の色を更新し描画行列へ反映する */
    void SetColor(const Vector4& color) const;
    /** @brief 1回の攻撃を受けHPが尽きたか返す */
    bool TakeHit() const {
        return --*hp_ <= 0;
    }
    /** @brief 以降の描画と当たり判定から配置物を除く */
    void Destroy() const {
        *destroyed_ = true;
    }
private:
    const ObjectDesc* desc_; ///< 設定の参照、StageEditorの配置物の一覧が持つ
    Vector3 position_; ///< 親の位置を足したワールド座標
    int* hp_; ///< 残りの体力の格納先、StageEditorの実行時の状態を指す
    bool* destroyed_; ///< 壊れたかの格納先、StageEditorの実行時の状態を指す
    engine::graphics::Object3d* object_; ///< 見た目の実体、色を変える時に使う
};

/** @brief 外部実体の参照 */
struct ExternalEntityRef {
    std::string name; ///< エディタの一覧に出す名前
    IPositionTarget* positionTarget = nullptr; ///< エディタから位置を読み書きする相手、所有はしない
    std::function<int()> getVisualPreset; ///< 見た目の種類を読む処理（-1自動、0通常、1覚醒）
    std::function<void(int)> setVisualPreset; ///< 見た目の種類を決める処理
    std::function<void(const std::string&, const std::string&)> setStaticVisualModel; ///< (モデルパス, テクスチャパス)
    std::function<std::string()> getStaticVisualModel; ///< 差し替えの見た目のモデルのパスを読む処理
    std::function<std::string()> getStaticVisualTexture; ///< 差し替えの見た目のテクスチャのパスを読む処理
};

/** @brief 画面位置の記録 */
struct UIPositionRecord {
    UILayout* layout = nullptr; ///< 位置を記録した画面の配置、所有はしない
    size_t index = 0; ///< その配置の中の要素の番号
    float x = 0.0f; ///< 画面の左からのピクセル
    float y = 0.0f; ///< 画面の上からのピクセル
};

/** @brief 型の点検で見つかった所の直し方 */
enum class GameModeFix {
    kNone, ///< 自動では直せない
    kResetMode, ///< 見つからない型をやめて横スクロールに戻す
    kPlaceKind, ///< 足りない種類の配置物を画面の中央に置く
    kWidenFloor, ///< 当たり判定のある物の奥行きを動ける幅まで広げる
    kAddPathPoints, ///< 道の点を2つ以上にする
    kFixPathSpeed, ///< 速さが0の道の点を既定の速さにする
};

/** @brief 型の点検の1件（普通の言葉の文と、押すと直せる時の直し方） */
struct GameModeCheck {
    std::string text; ///< 何がおかしいか
    GameModeFix fix = GameModeFix::kNone; ///< 直し方
    std::string kind; ///< kPlaceKindで置く種類
    int index = -1; ///< kFixPathSpeedで直す点の番号
};

/** @brief レベルの編集状態 */
struct LevelSnapshot {
    std::vector<ObjectDesc> objects; ///< 配置物
    std::vector<TriggerDesc> triggers; ///< 進入トリガー
    std::vector<CheckpointDesc> checkpoints; ///< チェックポイント
    Vector3 playerSpawn; ///< プレイヤーが出るワールド座標
    Vector3 enemySpawn; ///< レベルに保存する敵の出現位置のワールド座標
    std::string graphPath; ///< 常駐させるノードグラフのファイル、空ならなし
    std::string sky; ///< 空の種類の名前、空なら既定の空
    std::string gameMode; ///< ゲームの型のid
    std::vector<PathPointDesc> path; ///< 道に沿って進む型の道
    std::string comment; ///< レベルの説明書き（_comment）
    std::vector<FlagGraphBinding> flagGraphs; ///< フラグが立った時に動かすグラフの組
    std::vector<UIPositionRecord> uiPositions; ///< 画面の部品の位置、元に戻す時に一緒に戻す
};

/** @brief 素材の表示情報 */
struct DiscoveredAsset {
    std::string label; ///< パレットに出す名前
    std::string model; ///< モデルのファイル
    std::string texture; ///< モデルに貼るテクスチャのファイル
};

/** @brief 新しいレベルの元にするお手本のステージの一覧の1行 */
struct LevelTemplateEntry {
    std::string path; ///< お手本のファイル
    std::string label; ///< ボタンに出す名前（お手本のゲームの型の名前）
    std::string comment; ///< マウスを乗せた時に出す説明（_comment）
};

/** @brief 部品の棚に並べる部屋のひな形の1つ */
struct RoomShelfEntry {
    std::string name; ///< ひな形の名前（ファイル名から .jsonを除いた物）
    int partCount = 0; ///< 中の配置物の数
};

/** @brief ドラッグ開始時の変形 */
struct DragStartTransform {
    int index = -1; ///< 動かしている配置物の番号
    Vector3 world = { }; ///< 掴んだ時のワールド座標
    float localZ = 0.0f; ///< 掴んだ時の親から見た奥行き
    Vector3 rotation = { }; ///< 掴んだ時の回転（ラジアン）
    Vector3 scale = { }; ///< 掴んだ時の拡縮
    bool followsMove = true; ///< falseなら自分では動かない（親と一緒に動く子、画面座標の文章UI）
};

/** @brief ビューのドラッグ状態 */
struct ViewDragState {
    int activeDragAxis = 0; ///< ハンドルを掴んだドラッグ中の軸（0: 自由 / 1: X / 2: Y / 3: Z）、離すと0に戻る
    bool rotateDragging = false; ///< 回転ツールのドラッグ中か
    bool scaleDragging = false; ///< 拡縮ツールのドラッグ中か
    bool scaleUniform = false; ///< 拡縮ドラッグが全軸同時か
    bool boxSelecting = false; ///< 何も無い場所からの左ドラッグで範囲選択中か
    float boxStartX = 0.0f; ///< 範囲選択を始めた画面のX
    float boxStartY = 0.0f; ///< 範囲選択を始めた画面のY
    bool viewportDragging = false; ///< 3Dビュー上で選択物をドラッグ移動中か
    UILayout* uiDragLayout = nullptr; ///< ドラッグ中の画面UI位置項目（nullptrならUIを掴んでいない）
    size_t uiDragIndex = 0; ///< 掴んでいる画面の部品の配置の中の番号
    float uiDragGrabOffsetX = 0.0f; ///< 掴んだ瞬間の(項目の位置- マウスの画面座標)
    float uiDragGrabOffsetY = 0.0f; ///< 掴んだ瞬間の項目の位置とマウスの縦の差
    float dragRawZ = 0.0f; ///< Shift+ドラッグ(奥行き移動)中のスナップ前のZ累積値
    float dragGrabOffsetX = 0.0f; ///< 掴んだ瞬間の配置物とマウスのワールドの横の差
    float dragGrabOffsetY = 0.0f; ///< 掴んだ瞬間の配置物とマウスのワールドの縦の差
    int gizmoAxis = 0; ///< 0は自由移動、1から3はX・Y・Z軸へ移動を制限する
    std::vector<DragStartTransform> dragStarts; ///< ドラッグ開始時の値（先頭が主選択）
    float dragStartMouseX = 0.0f; ///< ドラッグを始めた時のマウスの画面のX
    float dragStartMouseY = 0.0f; ///< ドラッグを始めた時のマウスの画面のY
    float dragLastMouseX = 0.0f; ///< 最後に分かったマウス位置（ウィンドウ外で座標が取れない時に使う）
    float dragLastMouseY = 0.0f; ///< 最後に分かったマウスの画面のY
    bool dragThresholdPassed = false; ///< 遊びの距離を超えて実際に動かし始めたか
    int clickPendingIndex = -1; ///< 選択中の物を押した時の番号、動かさず離したら選択を確定する
    bool clickPendingAdditive = false; ///< 押した時にCtrlを押していたか（動かさず離したら選択から外す）
    float rotateAccumRadians = 0.0f; ///< 回転ドラッグの開始からの累積角度
    float rotateLastAngle = 0.0f; ///< 前フレームのハンドル中心から見たマウスの角度
    bool rotateAngleValid = false; ///< rotateLastAngleが有効か
    bool hoverHandleActive = false; ///< マウスが変形ハンドルの上にあるか
    int hoverAxis = 0; ///< マウス直下のハンドルの軸（0: 中央 / 1: X / 2: Y / 3: Z）
    bool hoverNeedsRefresh = true; ///< マウスが止まっていても次のフレームで配置物を調べ直すか
    UILayout* uiHoverLayout = nullptr; ///< マウス直下の画面UIの印（nullptrなら無し）
    size_t uiHoverIndex = 0; ///< マウス直下の画面の部品の配置の中の番号
    float uiDragStartX = 0.0f; ///< ドラッグ開始時の印の座標
    float uiDragStartY = 0.0f; ///< ドラッグ開始時の印の縦の座標
};

 } // namespace stageEditor

using CombatEnemyRef = stageEditor::CombatEnemyRef;
using WatchedEnemyState = stageEditor::WatchedEnemyState;
using EnemyGroupWatch = stageEditor::EnemyGroupWatch;
using BreakableSettings = stageEditor::BreakableSettings;
using BreakableRef = stageEditor::BreakableRef;
using GameModeFix = stageEditor::GameModeFix;
using GameModeCheck = stageEditor::GameModeCheck;

} // namespace engine::game
