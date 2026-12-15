/**
 * @file SceneEditor.h
 * @brief ゲーム実行中にパラメータをリアルタイムで調整できるデバッグエディタ
 *
 * ImGui（開発者向けGUIライブラリ）を使って、ゲームを動かしながら
 * カメラ位置・オブジェクトの色・パーティクルの数などを即座に変更できる
 * USE_IMGUIビルドでのみ動作してリリースビルドでは何もしない
 *
 * Stateパターンを使っている
 * → Hierarchyパネルでオブジェクトをクリックすると選択状態が変わり、
 *   Inspectorパネルに表示される内容が切り替わる
 *   Cameraを選んだらCameraの設定画面Ringを選んだらRingの設定画面という仕組み
 */
#pragma once
#include "Camera.h"
#include "Cylinder.h"
#include "EditorHistory.h"
#include "FieldMemory.h"
#include "Ring.h"
#include "SkinnedObject3d.h"
#include "Skydome.h"
#include "Sprite.h"
#include "SpriteCommon.h"
#include "TextBufferCapacity.h"
#include <deque>
#include <memory>
#include <string>
#include <vector>
namespace engine {
class Input;
}
namespace engine::game {
using engine::graphics::Camera;
using engine::graphics::Cylinder;
using engine::graphics::Ring;
using engine::graphics::SkinnedObject3d;
using engine::graphics::Skydome;
using engine::graphics::Sprite;
using engine::graphics::SpriteCommon;

/**
 * @brief シーン内オブジェクトのライブ調整、選択状態、設定保存を管理する
 * @note 本編シーンが1つ持つ、USE_IMGUIの時だけ配置一覧と詳細パネルを出す
 *       カメラの値はResources/editor_camera.json、画面の部品の配置はResources/Config/editor_ui.jsonに保存する
 */
class SceneEditor {
public:
    // 現在何が選択されているか
    // Hierarchyパネルで選んだオブジェクトの種類を表す
    // ChangeStateのState生成表はこの並び順で引くので、要素を足す時は表にも足す
    enum class Selection {
        kNone, // 何も選んでいない
        kCamera, // カメラ
        kUIElement, // UIスプライト
        kRing, // ドーナツ型メッシュ
        kCylinder, // 円柱メッシュ
        kSkydome, // 天球（背景）
        kHuman, // スキンメッシュキャラクター
        kWhiteParticles // 白い浮遊パーティクル
    };

    // エディタが編集できるシーンデータへの参照
    // GamePlaySceneから受け取るゲームの今の状態をまとめた構造体
    // ポインタで渡しているので、エディタで値を変えると即座にゲーム側にも反映される
    /** @brief 編集対象となるGamePlayScene側の実体・パラメータへのポインタをまとめた参照コンテキスト */
    struct EditContext {
        // オブジェクト本体へのポインタ（エディタがメソッドを呼ぶのに使う）
        Camera* camera = nullptr;
        Ring* ring = nullptr;
        Cylinder* cylinder = nullptr;
        Skydome* skydome = nullptr; // nullptr = 無効（スカイドームなし）
        SkinnedObject3d* human = nullptr;
        SpriteCommon* spriteCommon = nullptr; // UIスプライト生成に必要

        // カメラの目標位置・角度へのポインタ（スムージングの目標値）
        Vector3* cameraTargetPos = nullptr;
        Vector3* cameraTargetRot = nullptr;
        int* cameraSmoothFrames = nullptr; // 平均を取るフレーム数
        std::deque<Vector3>* cameraPosHistory = nullptr; // 過去の位置履歴
        std::deque<Vector3>* cameraRotHistory = nullptr; // 過去の角度履歴

        // Ringの各パラメータへのポインタ
        Vector3* ringPosition = nullptr;
        Vector3* ringRotation = nullptr;
        Vector4* ringColor = nullptr; // RGBA（各成分0.0〜1.0）
        float* ringScale = nullptr;
        float* ringInnerRadius = nullptr; // 穴の半径
        float* ringOuterRadius = nullptr; // 外側の半径

        // Cylinderの各パラメータへのポインタ
        Vector3* cylinderPosition = nullptr;
        Vector3* cylinderRotation = nullptr;
        Vector4* cylinderColor = nullptr;
        float* cylinderScale = nullptr;
        float* cylinderTopRadius = nullptr; // 上面の半径
        float* cylinderBottomRadius = nullptr; // 下面の半径
        float* cylinderHeight = nullptr; // 高さ
        float* cylinderAlphaRef = nullptr; // 透明度の閾値

        // Skydomeの各パラメータへのポインタ
        Vector4* skyColor = nullptr;
        float* skyRotOffsetY = nullptr; // Y軸回転のオフセット角度

        // Humanの各パラメータへのポインタ
        Vector3* humanPosition = nullptr;
        Vector3* humanRotation = nullptr;
        Vector3* humanScale = nullptr;
        float* humanAnimSpeed = nullptr; // アニメーション再生速度（1.0 = 等速）
        bool* showSkeleton = nullptr; // ボーンをデバッグ表示するか

        // 白パーティクルの各パラメータへのポインタ
        Vector3* whiteParticlePos = nullptr; // 散布の中心
        Vector4* whiteParticleColor = nullptr;
        float* whiteParticleScale = nullptr;
        int* whiteParticleCount = nullptr; // 粒の個数


        // ImGuiの"Game Clear"ボタン用リクエストフラグ
        // trueにするとGamePlayScene側でガラス割れ演出を経由してシーン遷移する
        bool* requestClear = nullptr;
    };

    // Hierarchyに追加したUIスプライト1つ分のデータ
    /** @brief エディタのHierarchyへ追加したUIスプライト1つぶんの名前・実体・テクスチャパス */
    struct UIEntry {
        std::string name; // エディタ上での名前（例"HP Bar"）
        std::unique_ptr<Sprite> sprite; // 実際のスプライトオブジェクト
        std::string texPath; // テクスチャファイルのパス
    };

    // ImGuiパネルのレイアウト定数（画面上の位置・サイズ、単位はピクセル）
    static constexpr float kHierarchyX = 0.0f, kHierarchyY = 0.0f; // 左上に配置
    static constexpr float kHierarchyW = 220.0f, kHierarchyH = 400.0f;
    static constexpr float kInspectorX = 1060.0f, kInspectorY = 0.0f; // 右上に配置
    static constexpr float kInspectorW = 220.0f, kInspectorH = 500.0f;
    static constexpr float kSceneCtrlX = 0.0f, kSceneCtrlY = 400.0f; // 左下に配置
    static constexpr float kSceneCtrlW = 220.0f, kSceneCtrlH = 320.0f;
    static constexpr float kCamCtrlX = 400.0f, kCamCtrlY = 0.0f; // 上中央に配置
    static constexpr float kCamCtrlW = 300.0f, kCamCtrlH = 155.0f;

    // 外部から呼ぶメソッド

    /**
     * @brief 毎フレーム呼ぶF3でパネルの表示/非表示を切り替える（既定は非表示）
     * @param input F3キー判定用（nullptrならトグル操作は無視される）
     * @note ライブ調整用パネルなので、F1/F2のエディタと違い表示中もゲームは止めない
     */
    void Update(const EditContext& ctx, engine::Input* input);

    /** @brief 調整パネルが表示中か返す @return 表示中の場合はtrue */
    bool IsVisible() const {
        return visible_;
    }

    /** @brief 保存済みのカメラとUI設定を読み込む @param ctx 読み込み結果を反映する編集対象 */
    void LoadAll(const EditContext& ctx);

    /** @brief 編集対象のUIスプライトを更新して描画する */
    void DrawUIElements();


private:
    // UIスプライトの大きさの下限と上限（ピクセル）
    static constexpr float kMinSpritePixels = 1.0f;
    static constexpr float kMaxSpritePixels = 4096.0f;

    /** @brief UI要素1つぶんの編集値（元に戻す時の復元に使う） */
    struct UISpriteState {
        Vector2 position;
        Vector2 size;
        float rotation = 0.0f;
        Vector4 color;
    };

    /** @brief 画面上でUI要素を掴んでいる間の状態（離すまで続ける） */
    struct UIDragState {
        bool active = false;
        bool moved = false; ///< しきい値を超えて動いたか（クリックだけでは動かさない）
        int index = -1; ///< 掴んでいるUI要素の番号
        int handleX = 0; ///< 掴んだ辺（-1=左、0=動かさない、1=右、縦横とも0なら移動）
        int handleY = 0; ///< 掴んだ辺（-1=上、0=動かさない、1=下）
        Vector2 startMouse; ///< 押した時のマウス位置（ゲーム画面の座標）
        Vector2 startPosition;
        Vector2 startSize;
    };

    // Stateパターンの基底クラス
    // 今何を選んでいるかによってInspectorパネルの内容を切り替える仕組み
    // 新しいオブジェクト種別を増やしたいときは、このクラスを継承してRenderInspectorを実装する
    /** @brief 選択種別に対応する詳細表示を抽象化するState */
    class IEditorState {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IEditorState() = default;
        // Inspectorパネルに表示するImGuiコントロールを描画する
        virtual void RenderInspector(const EditContext& ctx, SceneEditor& editor) = 0;
    };

    // 各オブジェクト種別に対応するStateクラス（IEditorStateの具体的な実装）
    /** @brief 未選択時の案内を表示するState */
    class NoneState : public IEditorState {
    public:
        /** @brief 何も選んでいないときのインスペクタに案内文を表示する */
        void RenderInspector(const EditContext&, SceneEditor&) override;
    };
    /** @brief カメラ設定を編集するState */
    class CameraState : public IEditorState {
    public:
        /** @brief Cameraを選んでいるときのInspector表示 */
        void RenderInspector(const EditContext& ctx, SceneEditor& editor) override;
    };
    /** @brief リング設定を編集するState */
    class RingState : public IEditorState {
    public:
        /** @brief Ringを選んでいるときのInspector表示 */
        void RenderInspector(const EditContext& ctx, SceneEditor& editor) override;
    };
    /** @brief 円柱設定を編集するState */
    class CylinderState : public IEditorState {
    public:
        /** @brief Cylinderを選んでいるときのInspector表示 */
        void RenderInspector(const EditContext& ctx, SceneEditor& editor) override;
    };
    /** @brief 天球設定を編集するState */
    class SkydomeState : public IEditorState {
    public:
        /** @brief Skydomeを選んでいるときのInspector表示 */
        void RenderInspector(const EditContext& ctx, SceneEditor& editor) override;
    };
    /** @brief キャラクター表示設定を編集するState */
    class HumanState : public IEditorState {
    public:
        /** @brief Humanを選んでいるときのInspector表示 */
        void RenderInspector(const EditContext& ctx, SceneEditor& editor) override;
    };
    /** @brief パーティクル設定を編集するState */
    class ParticlesState : public IEditorState {
    public:
        /** @brief White Particlesを選んでいるときのInspector表示 */
        void RenderInspector(const EditContext& ctx, SceneEditor& editor) override;
    };
    /** @brief UI要素の配置と表示を編集するState */
    class UIElementState : public IEditorState {
    public:
        /** @brief UI Elementを選んでいるときのInspector表示 */
        void RenderInspector(const EditContext& ctx, SceneEditor& editor) override;

    private:
#ifdef USE_IMGUI
        /** @brief 元に戻すボタンと画面上のドラッグの設定を出す */
        static void RenderEditTools(SceneEditor& editor);
        /** @brief 削除・保存・読み込みのボタンを出す（削除するとidxの要素は無効になる） */
        static void RenderFileActions(const EditContext& ctx, SceneEditor& editor, int idx);
#endif
    };

    // 選択状態を変え、対応するStateクラスに切り替える
    void ChangeState(Selection sel);

    // 各ImGuiパネルの描画メソッド
    void RenderHierarchy(const EditContext& ctx); // 左 オブジェクト一覧
    void RenderInspector(const EditContext& ctx); // 右 選択中オブジェクトのプロパティ
    void RenderSceneControls(const EditContext& ctx); // 左下 スコア・ゲーム時刻・シーン操作
    void RenderCameraControl(const EditContext& ctx); // 上中央 カメラ位置の簡易操作

    // JSONファイルへの保存・読み込み
    // "Resources/editor_camera.json"にカメラのパラメータを保存/読込する
    /**
     * @brief カメラの目標位置・角度・スムージングフレーム数をJSONへ書き出す
     * @param ctx カメラパラメータへのポインタを持つ編集対象
     */
    bool SaveCameraParams(const EditContext& ctx);
    /**
     * @brief 保存済みのカメラ目標位置・角度・スムージングフレーム数をJSONから読み込む（ファイルが無ければ何もしない）
     * @param ctx 読み込み結果を書き込む編集対象
     */
    void LoadCameraParams(const EditContext& ctx);

    // "Resources/Config/editor_ui.json"にUIスプライトのレイアウトを保存/読込する
    /** @brief uiElements_の各スプライトの位置・サイズ・回転・色・テクスチャをJSONへ書き出す */
    void SaveUILayout();
    /** @brief 保存の成否と保存先を画面に伝える */
    bool SetSaveResult(bool saved, const char* path);
    /** @brief 最後に保存した結果を表示する */
    void DrawSaveResult() const;
    /**
     * @brief 保存済みのUIスプライト一覧をJSONから読み込み、uiElements_を再構築する
     * @param ctx スプライト生成に使うSpriteCommon等を持つ編集対象
     */
    void LoadUILayout(const EditContext& ctx);

    /** @brief UI要素を選択しインスペクタを切り替える */
    void SelectUIElement(int index);
    /** @brief 全UI要素の編集値を取り出す */
    std::vector<UISpriteState> CaptureUIState() const;
    /** @brief 取り出しておいた編集値をUI要素へ書き戻す（数が違えば何もしない） */
    void RestoreUIState(const std::vector<UISpriteState>& states);
    /** @brief UI要素の編集を1つ戻す */
    void UndoUIEdit();
    /** @brief 戻したUI要素の編集をやり直す */
    void RedoUIEdit();
    /**
     * @brief 直前のImGui項目の操作開始・変更・終了に合わせて履歴を記録する
     * @param changed この項目でこのフレームに値が変わったか
     * @return changedをそのまま返す
     */
    bool TrackUIEdit(bool changed);
    /** @brief ゲーム画面の上でUI要素を選択・移動・リサイズする枠を処理して描く */
    void UpdateUIGizmo();
    /** @brief 掴んでいるUI要素をマウス位置に合わせて動かす */
    void UpdateUIDrag();

    // 状態管理
    bool visible_ = false; // F3で表示/非表示（既定は非表示にして画面を占有しない）
    Selection selection_ = Selection::kNone; // 現在選んでいるオブジェクト種別
    int selectionIndex_ = -1; // UIElementリスト内のインデックス（-1 = 未選択）
    std::unique_ptr<IEditorState> currentState_; // 現在アクティブなState

    std::vector<UIEntry> uiElements_; // Hierarchyに追加したUIスプライト一覧
    std::string saveError_;
    float savedTimer_ = 0.0f; // 保存成功を表示する残り時間
    static constexpr int kNoEditedUiIndex = -1; // 名前の入力欄がどのUI要素も指していない時の値
    int uiNameEditIndex_ = kNoEditedUiIndex; // 名前の入力欄に読み込んであるUI要素の番号
    char uiNameBuffer_[textBufferCapacity::kIdentifier] = { }; // UI要素の名前の入力欄
    EditorHistory<std::vector<UISpriteState>> uiHistory_; // UI要素の編集履歴（追加・削除・読み込みをしたら消す）
    UIDragState uiDrag_; // 画面上でUI要素を掴んでいる間の状態
    bool uiDirty_ = false; // UI要素に未保存の変更があるか
    bool uiSnapEnabled_ = false; // 画面上のドラッグを格子に合わせるか（Ctrlで一時的に反転）
    static constexpr int kDefaultUISnapStep = 8; // スナップの間隔の初期値（ピクセル）
    int uiSnapStep_ = kDefaultUISnapStep; // スナップの間隔（ピクセル）
#ifdef USE_IMGUI
    engine::editor::FieldMemory fields_; // 各項目の開いた時の値（パネルを開き直すとForgetで覚え直す）
#endif
};

} // namespace engine::game
