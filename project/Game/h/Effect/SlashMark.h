/**
 * @file SlashMark.h
 * @brief 画面上に一瞬だけ残る斬撃線エフェクトを描画するファイル
 */
#pragma once
#include "MakeAffine.h"
#include "Sprite.h"
#include "SpriteCommon.h"
#include <cstdint>
#include <memory>
#include <vector>
namespace engine::game {
using engine::graphics::Sprite;
using engine::graphics::SpriteCommon;

/** @brief 斬撃線1本分の生成パラメータ（座標はスクリーン座標・ピクセル） */
struct SlashMarkParams {
    Vector2 start; ///< 始点座標
    Vector2 end; ///< 終点座標
    Vector4 color = { 0.85f, 0.95f, 1.0f, 1.0f }; ///< 色（アルファはフェードで上書き）
    float thickness = 6.0f; ///< 線の太さ（ピクセル）
    float duration = 0.18f; ///< 表示時間（秒）
};

/**
 * @brief 画面上に一瞬だけ表示される斬撃線（複数本）を生成・更新・描画するシングルトン
 * @note 1本は光・裂け目・芯・細い線の層を重ね、走るように伸びて開き、細く閉じて消える
 */
class SlashMark {
public:
    /** @brief シングルトンインスタンスを取得する */
    static SlashMark* GetInstance();

    /**
     * @brief 斬撃線用Spriteの生成に使う共通設定を受け取って初期化する
     * @param spriteCommon 2D描画の共通設定オブジェクトのポインタ
     */
    void Initialize(SpriteCommon* spriteCommon);

    /**
     * @brief 新しい斬撃線を登録する
     * @param params 表示パラメータ（SlashMarkParams 参照）
     */
    void Spawn(const SlashMarkParams& params);

    /**
     * @brief 毎フレームタイマーを更新し、時間切れの斬撃線を削除する
     * @param dt デルタタイム（秒）
     */
    void Update(float dt);

    /** @brief 全斬撃線を描画コマンドとして積む */
    void Draw();

    /**
     * @brief 表示中の全斬撃線を指定色で一斉に光らせ、指定時間で消えるようにする
     * @param color    閃光の色
     * @param duration 閃光からフェードアウトまでの時間（秒）
     */
    void FlashAll(const Vector4& color, float duration);

    /** @brief 全斬撃線とプールを解放する（GPUの完了を待った後、シーン終了時にだけ呼ぶ） */
    void Clear();

private:
    /** @brief 斬線が未生成の管理器を作る */
    SlashMark() = default;

    /** @brief 斬撃線1本を作る層の種類（描く順に並ぶ） */
    enum class Layer {
        kGlow, ///< 線のまわりのやわらかい光
        kRift, ///< 空間の裂け目に見せる暗い線
        kCore, ///< 白く光る細い芯
        kHair, ///< 芯の脇に一瞬だけ走る細い線
        kCount, ///< 層の数
    };

    /** @brief 内部管理用エントリ（層1枚分のSpriteと経過時間） */
    struct Entry {
        std::unique_ptr<Sprite> sprite; ///< 層の絵（プールから借りる）
        Layer layer = Layer::kCore; ///< どの層か
        Vector2 start = {}; ///< 始点（スクリーン座標）
        float angle = 0.0f; ///< 向き（ラジアン）
        float length = 0.0f; ///< 伸びきった長さ（ピクセル）
        float thickness = 0.0f; ///< 一番太い時の太さ（ピクセル）
        Vector4 baseColor; ///< 薄くなる前の色
        float delay = 0.0f; ///< 出るまでの待ち時間（秒）
        float timer = 0.0f; ///< 出てからの経過時間（秒）
        float duration = 0.18f; ///< 消えるまでの時間（秒）
        bool grown = false; ///< 伸びきった後か（光らせ直しで伸び直さないように）
        bool visible = false; ///< 今のフレームで描くか
    };

    /** @brief 層1枚分のエントリを登録し、すぐ描ける状態にする */
    void SpawnLayer(Layer layer, const Vector2& start, float angle, float length, float thickness,
        const Vector4& color, float delay, float duration);

    /** @brief 経過時間から層の長さ・太さ・濃さを決めてスプライトへ反映する */
    void ApplyEntry(Entry& entry) const;

    /** @brief 層の種類に合う画像のスプライトをプールから取り出す（無ければ新しく作る） */
    std::unique_ptr<Sprite> AcquireSprite(Layer layer);

    /** @brief 0〜1 の擬似乱数を返す（細い線のずれに使う） */
    float NextRandom();

    SpriteCommon* spriteCommon_ = nullptr; ///< スプライトを作る時の共通設定
    std::vector<Entry> entries_; ///< 表示中の層
    /// 消えた斬撃線のスプライト置き場（層の画像ごと）
    /// @note 前のフレームの描画がGPUで実行中のうちにSpriteのバッファを解放すると壊れるため、
    ///       時間切れでも破棄せずここへ戻して使い回す
    std::vector<std::unique_ptr<Sprite>> spritePool_[static_cast<int>(Layer::kCount)];
    uint32_t randomState_ = 0x9E3779B9u; ///< 細い線のずれを決める乱数の状態
};

} // namespace engine::game
