/**
 * @file FusionBookView.h
 * @brief 合体図鑑（このランで作った武器の合体の組み合わせを、土台×素材の表で見せる、ポーズから開く）
 */
#pragma once
#include "Vector2.h"
#include <memory>
#include <string>
#include <vector>

namespace engine {
class Input;
class Audio;
} // namespace engine

namespace engine::graphics {
class Camera;
class ModelCommon;
class Object3d;
} // namespace engine::graphics

namespace engine::game {
class FontRenderer;
struct MenuTourState;
struct CommandPreviewRenderer;

/**
 * @brief 合体図鑑の画面
 * @note 縦が土台、横が素材の武器の表、作った組み合わせのマスが開き、作っていないマスは ？ のまま
 *       上下左右でマスを選ぶと下の欄に詳しい中身が出る、決定でふつうの合体とボスの武器どうしの合体のページを切り替える
 *       記録は RunData（ランごと、NEW GAME で消える）
 *       作った組み合わせを選ぶと、右の欄に合体した武器のモデルを武器欄のアイコンと同じ付け方で回して見せる
 */
class FusionBookView {
public:
    /** @brief 見本を写すカメラを作る */
    FusionBookView();
    /** @brief 見本のモデルとカメラを手放す（前方宣言した型の unique_ptr を消すので cpp で定義する） */
    ~FusionBookView();

    /**
     * @brief 文字の描画先と効果音の再生先を受け取る
     * @param fontRenderer 文字とパネルを積む先（描画の実行は呼び出し側で行う）
     * @param audio カーソル移動の効果音（nullptr なら鳴らさない）
     */
    void Initialize(FontRenderer* fontRenderer, engine::Audio* audio);

    /**
     * @brief 合体した武器の見本に使う武器のモデルを土台と素材の分だけ作る（シーンの初期化で1回）
     * @param modelCommon モデルの描画に使う（シーンが持つもの）
     */
    void InitializePreview(engine::graphics::ModelCommon* modelCommon);

    /** @brief 開いた時に呼ぶ（ふつうの合体のページの左上から始める） */
    void Open();

    /**
     * @brief マスの選択とページの切り替えを受け付ける
     * @return 戻る操作がされたら true
     */
    bool Update(engine::Input* input);

    /** @brief 自動テストが見て回る時の今の様子（マスは土台の武器×素材の武器、ページはふつうの合体とボスの武器どうしの合体） */
    MenuTourState GetTourState() const;

    /** @brief 文字とパネルを積む（毎フレーム、FontRenderer::Reset() の後に呼ぶ） */
    void Draw(const engine::Input* input);

    /** @brief 作った組み合わせを選んでいれば、右の欄に合体した武器のモデルを描く（FontRenderer::Draw() の後に呼ぶ） */
    void DrawPreview(const CommandPreviewRenderer& renderer);

private:
    /** @brief 表の行と列の数（武器の一覧の数） */
    int WeaponCount() const;
    /** @brief 選んでいるマスの詳しい中身を作る */
    std::wstring DetailText() const;
    /** @brief カーソル移動の音を鳴らす */
    void PlayCursorSound() const;
    /** @brief 選んでいるマスの組み合わせをもう作ったか */
    bool IsSelectedKnown() const;

    FontRenderer* fontRenderer_ = nullptr;
    engine::Audio* audio_ = nullptr;
    bool bossPage_ = false; ///< ボスの武器どうしの合体のページを見ているか
    int cursorRow_ = 0; ///< 選んでいる行（土台の武器の武器の一覧での番号）
    int cursorColumn_ = 0; ///< 選んでいる列（素材の武器の武器の一覧での番号）

    /** @brief 見本に出す武器のモデル1本と、武器欄のアイコンと同じ大きさと向きの補正 */
    struct PreviewModel {
        std::unique_ptr<engine::graphics::Object3d> object; ///< 描く物（武器のアイコンの素材が無い武器では空）
        float scale = 0.0f; ///< 武器ごとの高さをそろえる倍率（weapon_icons.json の scale）
        float baseYaw = 0.0f; ///< 正面を手前へ向ける角度（ラジアン）
    };
    std::unique_ptr<engine::graphics::Camera> previewCamera_; ///< 見本の欄だけを写すカメラ
    std::vector<PreviewModel> previewBases_; ///< 土台として描く武器のモデル（武器の一覧の順）
    std::vector<PreviewModel> previewPartners_; ///< 素材として柄頭に逆向きに付ける武器のモデル（土台と同じ種類でも描けるよう別に持つ）
    float previewSpin_ = 0.0f; ///< 見本を縦の軸で回している角度（ラジアン）
    engine::Vector2 previewPos_ { }; ///< 見本の欄の左上（Draw() で決め、DrawPreview() が同じ欄へ描く）
    engine::Vector2 previewSize_ { }; ///< 見本の欄の大きさ
};

} // namespace engine::game
