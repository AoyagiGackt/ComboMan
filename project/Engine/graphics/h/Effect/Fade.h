/**
 * @file Fade.h
 * @brief 帯で画面を覆って開くフェード（Fade）の宣言
 */
#pragma once
#include "Sprite.h"
#include <memory>
#include <array>
namespace engine::graphics {
/**
 * @brief 帯で画面を覆う段階と開く段階を進め呼び出し側が画面遷移の完了を判定できるようにする
 */
class Fade {
public:
    /** @brief 画面の明るさを変える向き */
    enum class Status {
        kNone, ///< 待機中
        kFadeIn, ///< 暗い状態から明るくなる
        kFadeOut, ///< 明るい状態から暗くなる
    };

    /**
     * @brief 画面を覆う帯と縁のスプライトを準備する
     * @param spriteCommon 2D描画共通設定
     */
    void Initialize(SpriteCommon* spriteCommon);

    /**
     * @brief 経過時間を進めて各帯の位置に反映する、毎フレーム呼ぶ
     */
    void Update();

    /**
     * @brief 現在の被覆状態を帯と縁のスプライトで画面に重ねる
     */
    void Draw();

    /**
     * @brief 指定した秒数で帯を開閉する状態に切り替える
     * @param status フェードの種類（InまたはOut）
     * @param duration かける時間（秒）
     */
    void Start(Status status, float duration);

    /**
     * @brief フェードが完了したか確認
     */
    bool IsFinished() const;

    /** @brief 呼び出し側へ現在のフェード種別を返す */
    Status GetStatus() const;

private:
    class IState;
    class IdleState;
    class FadeInState;
    class FadeOutState;
    /** @brief 暗転の進行段階に応じた共有状態を返す */
    static const IState& Idle();
    /** @brief フェードインの共有状態を返す */
    static const IState& FadingIn();
    /** @brief フェードアウトの共有状態を返す */
    static const IState& FadingOut();
    /** @brief 旧状態の終了と次状態の開始を順に実行する */
    void ChangeState(const IState& next);
    /** @brief 共通の経過時間を進め完了したら待機へ戻す */
    void Advance(bool coverWhenFinished);
    /** @brief 現在状態の補間値を帯と縁へ反映する */
    void UpdateSprites();
    static constexpr size_t kBandCount = 8;
    SpriteCommon* spriteCommon_ = nullptr;
    std::array<std::unique_ptr<Sprite>, kBandCount> bands_;
    std::array<std::unique_ptr<Sprite>, kBandCount> edges_;
    bool covered_ = false;
    const IState* state_ = &Idle(); ///< 現在の状態オブジェクト
    float duration_ = 0.0f; /// 目標時間
    float counter_ = 0.0f; /// 経過時間タイマー
};

} // namespace engine::graphics
