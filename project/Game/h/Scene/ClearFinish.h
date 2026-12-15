/**
 * @file ClearFinish.h
 * @brief クリアの決め演出（倒した武器ごとの並べ方で斬線か衝撃を入れる → 静止の後に決めの一撃 → 画面が割れ落ちて結果画面が現れる）を段階ごとに進めるクラス
 * @note 斬線や衝撃の数・間隔・並べ方・秒数・演出レシピ名はResources/Config/clear_finish.jsonで決めて武器ごとの違いはweaponsに書く
 *       段階はIPhaseの派生クラス、斬線か衝撃かの違いはIStrikeStyleの派生クラスで差し替える
 */
#pragma once
#include "Sprite.h"
#include "SpriteCommon.h"
#include "Vector2.h"
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace engine::graphics {
class GlassShatterEffect;
class ParticleManager;
}

namespace engine::game {

class CameraShaker;
namespace clearFinishTuning {
struct FinishProfile;
struct FinishTuning;
}

/** @brief クリアの決め演出 */
class ClearFinish {
public:
    /** @brief 演出を始める時にシーンから渡す情報 */
    struct Setup {
        std::string profile; ///< 倒し方の名前、武器の種別名かBomb（clear_finish.jsonのweaponsに無ければ既定の決め方）
        float resultSeconds = 0.0f; ///< 割れ落ちた後に結果画面を見せる長さ
    };
    /** @brief 演出が借りるシーンの部品（非所有） */
    struct Services {
        engine::graphics::GlassShatterEffect* glass = nullptr; ///< 画面を割る全画面エフェクト（撮影と描画はシーンが行う）
        engine::graphics::ParticleManager* particles = nullptr;
        CameraShaker* shaker = nullptr;
        std::mt19937* rng = nullptr;
    };

    ClearFinish();
    ~ClearFinish();

    /** @brief 暗幕・斬線・爆発のスプライトを作る（シーンのInitializeで1回） */
    void Initialize(engine::graphics::SpriteCommon* spriteCommon);
    /** @brief 演出を最初から始める */
    void Start(const Setup& setup, const Services& services);
    /** @brief 1フレーム進める */
    void Update();
    /** @brief 演出を始めてからシーンを切り替えるまでの間か */
    bool IsActive() const {
        return active_;
    }
    /** @brief 決めの斬線や衝撃を入れている段階か（終わると割れ始める） */
    bool IsStriking() const {
        return striking_;
    }
    /**
     * @brief 割る前のゲーム画面を描くべきか（決めの間と、割る前の画面を撮る1フレーム）
     * @note falseの間は、シーンはゲーム画面の代わりに結果画面を描き、その上に割れた破片を重ねる
     */
    bool ShowsGameFrame() const;
    /** @brief 最後まで見せ終えた最初の1回だけtrueを返す（シーンはこれで次の画面へ切り替える） */
    bool ConsumeFinished();
    /** @brief 割れたガラスが集まり直して結果画面になった最初の1回だけtrueを返す（シーンはこれでクリアの曲を流す） */
    bool ConsumeResultShown();
    /** @brief 暗幕・斬線・爆発を描く（ゲーム画面の上、割る前の画面を撮る前に、SpriteCommonの共通設定を済ませた後に呼ぶ） */
    void DrawStrikeOverlay();

    class IPhase;
    class StrikePhase;
    class ShatterPhase;
    class ResultPhase;
    class IStrikeStyle;
    class BladeStyle;
    class ImpactStyle;

    /** @brief 画面に入れる斬線1本・衝撃1つ（始めるたびに並びを作り直す、並べる関数から使うので公開する） */
    struct Mark {
        Vector2 uv { 0.5f, 0.5f }; ///< 斬線が通る点、または衝撃の中心（画面に対する0〜1）
        float angle = 0.0f; ///< 斬線の傾き（ラジアン）
        float delay = 0.0f; ///< 決めを始めてから入るまでの秒数
        bool finale = false; ///< 静止の後の決めの一撃か（太く大きく揺れも強い）
    };

private:
    /** @brief 今の倒し方の調整値（始める前は既定の決め方） */
    const clearFinishTuning::FinishTuning& Tuning() const;

    /** @brief 段階を次へ進める（最後まで行ったら終える） */
    void AdvancePhase();
    /** @brief 決めの間、画面を暗くしていく */
    void UpdateDim();
    /** @brief 入る時刻が来た斬線・爆発の揺れとフラッシュを出す */
    void StartDueMarks();
    /** @brief 最後の斬線・爆発が入る時刻 */
    float LastMarkDelay() const;

    Setup setup_;
    Services services_;
    const IStrikeStyle* style_ = nullptr;
    const clearFinishTuning::FinishProfile* profile_ = nullptr; ///< 今の倒し方の決め方（設定の中を指す）
    std::vector<const IPhase*> phases_;
    size_t phaseIndex_ = 0;
    float phaseTimer_ = 0.0f;
    bool active_ = false;
    bool playing_ = false; ///< 段階を進めている途中か（見せ終えた後もactive_のまま結果画面を保つ）
    bool finishedPending_ = false; ///< 見せ終えたことをシーンへまだ伝えていない
    bool resultShownPending_ = false; ///< 結果画面が出たことをシーンへまだ伝えていない
    bool striking_ = false; ///< 決め（斬線・爆発）の段階か
    float strikeTimer_ = 0.0f; ///< 決めを始めてからの秒数（斬線と爆発の進み具合はこれから求める）
    float dimAlpha_ = 0.0f; ///< 暗幕の濃さ（0〜1、JSONの色の不透明度に掛ける）
    std::vector<Mark> marks_; ///< 入れる順に並べた斬線・爆発
    size_t marksStarted_ = 0; ///< 入れ始めた斬線・爆発の数（揺れとフラッシュを1回ずつ出す）
    Vector2 impactUV_ { 0.5f, 0.5f }; ///< 割れが広がり始める画面上の点（0〜1）

    std::unique_ptr<engine::graphics::Sprite> dim_;
    std::vector<std::unique_ptr<engine::graphics::Sprite>> slashCores_;
    std::vector<std::unique_ptr<engine::graphics::Sprite>> slashGlows_;
    std::vector<std::unique_ptr<engine::graphics::Sprite>> blastGlows_; ///< 爆発の火の玉（小さな爆発の数と大爆発の1つぶん）
    std::vector<std::unique_ptr<engine::graphics::Sprite>> blastCores_; ///< 爆発の白く熱い芯（火の玉と同じ数）
};

} // namespace engine::game
