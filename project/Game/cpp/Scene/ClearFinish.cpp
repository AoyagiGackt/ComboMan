/**
 * @file ClearFinish.cpp
 * @brief クリアの決め演出（ClearFinish）の段階ごとの処理（調整値の読み込みはClearFinishTuning.cpp）
 */
#include "ClearFinish.h"
#include "TestCoverage.h"

#include "ClearFinishTuning.h"
#include "GameSounds.h"
#include "AudioBridge.h"
#include "Easing.h"
#include "GameConstants.h"
#include "GlassShatterEffect.h"
#include "HitEffectLibrary.h"
#include "Vector4.h"
#include <algorithm>
#include <cmath>
#include <string>
using namespace engine::graphics;

namespace engine::game {
using namespace clearFinishTuning;
namespace {
constexpr const char* kBlastTexture = "Resources/Effects/circle2.png"; // 爆発の火の玉（ふちがぼけた丸）
constexpr const char* kImpactStyleName = "impact"; // 衝撃を次々に入れる見せ方の名前（それ以外は斬線）
constexpr const char* kDefaultProfileName = "default"; // weaponsに無い倒し方を自動テストの網羅で数える時の名前
constexpr float kHalf = 0.5f; // 半分の割合
constexpr float kQuarterTurn = gameConstants::kPi * 0.5f; // 直角（ラジアン）
constexpr float kBounceSpanJitter = 0.06f; // bounceで跳ねる点の横の間隔をずらす幅（画面の幅に対する割合）
constexpr float kRowJitterV = 0.03f; // rowで衝撃の高さをずらす幅（画面の高さに対する割合）

/** @brief 斬線・爆発が入った瞬間の揺れ・フラッシュ・音を出す（名前が空のものは出さない） */
void PlayStrikeEffects(const HitEffectPlayer& fx, const std::string& flash, const std::string& impact, const std::string& sound, float volume) {
    if (!flash.empty()) {
        fx.Flash(flash);
    }
    if (!impact.empty()) {
        fx.Impact(impact);
    }
    if (!sound.empty()) {
        AudioBridge::GetInstance()->PlaySE(sound, volume);
    }
}

/** @brief 画面の対角の長さ（斬線をこれより長く伸ばして傾けても端が見えないようにする） */
float ScreenDiagonal() {
    return std::hypot(gameConstants::kScreenWidth, gameConstants::kScreenHeight);
}

/** @brief 画面に対する0〜1の位置を画面の座標にする */
Vector2 ToScreen(const Vector2& uv) {
    return { uv.x * gameConstants::kScreenWidth, uv.y * gameConstants::kScreenHeight };
}

/** @brief min以上max未満の乱数を1つ作る */
float RandomRange(std::mt19937& rng, float min, float max) {
    return std::uniform_real_distribution<float>(min, max)(rng);
}

/** @brief 最大の本数から0〜jitter本を減らした本数を返す（スプライトは最大の本数ぶんしか無いので増やさない） */
int RandomCount(std::mt19937& rng, int maxCount, int jitter) {
    return maxCount - std::uniform_int_distribution<int>(0, jitter)(rng);
}

/**
 * @brief 間隔にばらつきを持たせて、count個ぶんの入る時刻を並べる
 * @return 最後の時刻（countが0なら0）
 */
float FillScatteredDelays(std::vector<float>& delays, int count, float interval, float jitter, std::mt19937& rng) {
    float time = 0.0f;
    for (int i = 0; i < count; ++i) {
        delays.push_back(time);
        // 次までの間隔は ±jitterでばらつかせ、同時に入ったり逆戻りしたりしないよう0未満にはしない
        time += (std::max)(interval + RandomRange(rng, -jitter, jitter), 0.0f);
    }
    return delays.empty() ? 0.0f : delays.back();
}

/** @brief 0〜1の並びの中でi番目の割合（1つだけなら真ん中） */
float SpreadRatio(size_t i, size_t count) {
    return count <= 1 ? kHalf : static_cast<float>(i) / static_cast<float>(count - 1);
}

/** @brief 画面の座標で傾きangleの線に直交する向きへ、画面に対する割合でoffsetだけずらした点 */
Vector2 OffsetAcross(const Vector2& uv, float angle, float offset) {
    const float across = angle + kQuarterTurn;
    // 画面の高さを長さの単位にして、縦横比で歪まないよう横は幅で割り直す
    const float pixels = offset * gameConstants::kScreenHeight;
    return { uv.x + std::cos(across) * pixels / gameConstants::kScreenWidth, uv.y + std::sin(across) * pixels / gameConstants::kScreenHeight };
}

/** @brief 細かい斬線を並べ方に合わせて置く、時刻はdelaysの順に入れる */
void PlaceCuts(std::vector<ClearFinish::Mark>& marks, const std::vector<float>& delays, const FinishTuning& tune, std::mt19937& rng) {
    const size_t count = delays.size();
    const float baseAngle = tune.cutAngleDegrees * gameConstants::kDegToRad;
    const float angleJitter = tune.cutAngleJitter * gameConstants::kDegToRad;
    // 放射は全部の線が通る1点を先に決めておく
    const Vector2 hub = { kScreenCenterUV.x + RandomRange(rng, -tune.cutSpreadU, tune.cutSpreadU) * kHalf,
        kScreenCenterUV.y + RandomRange(rng, -tune.cutSpreadV, tune.cutSpreadV) * kHalf };
    for (size_t i = 0; i < count; ++i) {
        ClearFinish::Mark mark;
        mark.delay = delays[i];
        const Vector2 scattered = { kScreenCenterUV.x + RandomRange(rng, -tune.cutSpreadU, tune.cutSpreadU),
            kScreenCenterUV.y + RandomRange(rng, -tune.cutSpreadV, tune.cutSpreadV) };
        if (tune.cutLayout == "radial") {
            // 1点から放射状に、向きを均等に割ってからずらす
            mark.uv = hub;
            mark.angle = gameConstants::kPi * SpreadRatio(i, count + 1) + RandomRange(rng, -angleJitter, angleJitter);
        } else if (tune.cutLayout == "parallel") {
            // ほぼ同じ傾きの線を、線と直交する向きへ並べる
            mark.angle = baseAngle + RandomRange(rng, -angleJitter, angleJitter);
            mark.uv = OffsetAcross(kScreenCenterUV, mark.angle, (SpreadRatio(i, count) * 2.0f - 1.0f) * tune.cutSpreadV);
        } else if (tune.cutLayout == "ring") {
            // 輪に接する線を巡らせて、真ん中に丸い穴が抜けるように割る
            const float around = RandomRange(rng, 0.0f, gameConstants::kTwoPi);
            const float radius = tune.cutRingRadius * gameConstants::kScreenHeight;
            mark.uv = { kScreenCenterUV.x + std::cos(around) * radius / gameConstants::kScreenWidth,
                kScreenCenterUV.y + std::sin(around) * radius / gameConstants::kScreenHeight };
            mark.angle = around + kQuarterTurn;
        } else if (tune.cutLayout == "cross") {
            // 2つの傾きを交互に使って、格子状に斬り刻む
            mark.uv = scattered;
            mark.angle = baseAngle + (i % 2 == 0 ? 0.0f : kQuarterTurn) + RandomRange(rng, -angleJitter, angleJitter);
        } else {
            // 画面の中心のまわりへ散らして向きはどの方向にも振る
            mark.uv = scattered;
            mark.angle = RandomRange(rng, 0.0f, gameConstants::kPi);
        }
        marks.push_back(mark);
    }
}

/** @brief 小さな衝撃を並べ方に合わせて置く、時刻はdelaysの順に入れる */
void PlaceBlasts(std::vector<ClearFinish::Mark>& marks, const std::vector<float>& delays, const FinishTuning& tune, std::mt19937& rng) {
    const size_t count = delays.size();
    const float low = tune.blastMargin;
    const float high = 1.0f - tune.blastMargin;
    // 跳ねる向きと並べる向きは毎回どちらから始めるかを変える
    const bool fromRight = RandomRange(rng, 0.0f, 1.0f) < kHalf;
    for (size_t i = 0; i < count; ++i) {
        ClearFinish::Mark mark;
        mark.delay = delays[i];
        mark.angle = RandomRange(rng, 0.0f, gameConstants::kTwoPi);
        const float ratio = fromRight ? 1.0f - SpreadRatio(i, count) : SpreadRatio(i, count);
        const float alongU = low + (high - low) * ratio;
        if (tune.blastLayout == "bounce") {
            // 上下の端で交互に跳ねながら横切る
            mark.uv = { alongU + RandomRange(rng, -kBounceSpanJitter, kBounceSpanJitter), i % 2 == 0 ? high : low };
        } else if (tune.blastLayout == "row") {
            // 決めた高さに横一列で地面を叩くように並べる
            mark.uv = { alongU, tune.blastRowV + RandomRange(rng, -kRowJitterV, kRowJitterV) };
        } else {
            mark.uv = { RandomRange(rng, low, high), RandomRange(rng, low, high) };
        }
        mark.uv.x = std::clamp(mark.uv.x, low, high);
        marks.push_back(mark);
    }
}
} // namespace

// ══════════════════════════════════════════════════════
// 斬線か衝撃か（倒し方ごとの違い）
// ══════════════════════════════════════════════════════

/** @brief 倒し方ごとに、入れる印の並び・入った時の演出・描き方・割り方を決める */
class ClearFinish::IStrikeStyle {
public:
    /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
    virtual ~IStrikeStyle() = default;
    /** @brief 入れる順に並べた斬線・衝撃を作る */
    virtual std::vector<Mark> BuildMarks(const FinishProfile& profile, std::mt19937& rng) const = 0;
    /** @brief 印が入った瞬間の揺れ・フラッシュ・音を出す */
    virtual void PlayHit(const FinishTuning& tune, const HitEffectPlayer& fx, const Mark& mark) const = 0;
    /** @brief 印を1つ描く（sinceは入ってからの秒数） */
    virtual void Draw(ClearFinish& finish, size_t index, float since) const = 0;
    /** @brief 最後の印が入ってから割れ始めるまでの長さ */
    virtual float TailSeconds(const FinishTuning& tune) const = 0;
    /** @brief 割る前に、割れ方（斬線に沿うか、起点から広がるか）を設定する */
    virtual void PrepareGlass(ClearFinish& finish, GlassShatterEffect& glass) const = 0;
};

/** @brief 近接武器: 細かい斬線を武器ごとの並べ方で入れ、静止の後に決めの一太刀 → 斬線に沿って割れる */
class ClearFinish::BladeStyle final : public ClearFinish::IStrikeStyle {
public:
    /** @brief 並べ方に合わせた細かい斬線と、静止の後の決めの一太刀を並べる */
    std::vector<Mark> BuildMarks(const FinishProfile& profile, std::mt19937& rng) const override {
        const FinishTuning& tune = profile.tuning;
        std::vector<float> delays;
        const int cutCount = RandomCount(rng, tune.cutCount, tune.cutCountJitter);
        const float lastCut = FillScatteredDelays(delays, cutCount, tune.cutInterval, tune.cutIntervalJitter, rng);
        std::vector<Mark> marks;
        PlaceCuts(marks, delays, tune, rng);
        // 決めの一太刀は静止が明けてから、画面の中心の近くを通して振る（通る点と傾きを毎回ずらして割れ方も毎回変える）
        const float finaleStart = delays.empty() ? 0.0f : lastCut + tune.cutSeconds + tune.bladeSilenceSeconds;
        for (const FinishSlash& slash : profile.slashes) {
            const Vector2 through = { kScreenCenterUV.x + RandomRange(rng, -tune.slashOffsetJitter, tune.slashOffsetJitter),
                kScreenCenterUV.y + RandomRange(rng, -tune.slashOffsetJitter, tune.slashOffsetJitter) };
            const float angleDegrees = slash.angleDegrees + RandomRange(rng, -tune.slashAngleJitter, tune.slashAngleJitter);
            marks.push_back({ through, angleDegrees * gameConstants::kDegToRad, finaleStart + slash.delay, true });
        }
        return marks;
    }
    /** @brief 細かい斬線は軽く決めの一太刀は強く揺らす */
    void PlayHit(const FinishTuning& tune, const HitEffectPlayer& fx, const Mark& mark) const override {
        if (mark.finale) {
            PlayStrikeEffects(fx, tune.slashFlash, tune.slashImpact, tune.slashSound, tune.soundVolume);
        } else {
            PlayStrikeEffects(fx, tune.cutFlash, tune.cutImpact, tune.cutSound, tune.soundVolume);
        }
    }
    /** @brief 印の点を通る線を、片方の端からもう片方の端へ一気に走らせ、走り終えたら細い傷にする */
    void Draw(ClearFinish& finish, size_t index, float since) const override {
        const FinishTuning& tune = finish.Tuning();
        const Mark& mark = finish.marks_[index];
        // 太さと走る長さは、決めの一太刀か細かい斬線かで変える
        const float sweepSeconds = mark.finale ? tune.slashSeconds : tune.cutSeconds;
        const float thickness = mark.finale ? tune.slashThickness : tune.cutThickness;
        const float remain = mark.finale ? tune.slashRemainThickness : tune.cutRemainThickness;
        const float sweep = easing::EaseOutCubic(easing::Progress(since, sweepSeconds));
        const float thin = easing::EaseOutCubic(easing::Progress(since - sweepSeconds, tune.slashThinSeconds));
        const float width = thickness + (remain - thickness) * thin;
        // 線は通る点から両側へ画面の対角ぶん伸ばして傾けても端が画面に入らないようにする
        const float length = ScreenDiagonal();
        const Vector2 through = ToScreen(mark.uv);
        const Vector2 start = {
            through.x - std::cos(mark.angle) * length * kHalf,
            through.y - std::sin(mark.angle) * length * kHalf
        };
        auto drawLine = [&](Sprite& sprite, float lineWidth, const Vector4& color) {
            sprite.SetPosition(start);
            sprite.SetSize({ length * sweep, lineWidth });
            sprite.SetRotation(mark.angle);
            sprite.SetColor(color);
            sprite.Update();
            sprite.Draw();
        };
        drawLine(*finish.slashGlows_[index], width * tune.slashGlowScale, tune.slashGlowColor);
        drawLine(*finish.slashCores_[index], width, tune.slashCoreColor);
    }
    /** @brief 決めの一太刀が走り細り少し待つまで */
    float TailSeconds(const FinishTuning& tune) const override {
        return tune.slashSeconds + tune.slashThinSeconds + tune.slashHoldSeconds;
    }
    /** @brief 入れた斬線すべてに沿って割り、決めの一太刀が通った所から順に崩す */
    void PrepareGlass(ClearFinish& finish, GlassShatterEffect& glass) const override {
        std::vector<GlassShatterEffect::CutLine> lines;
        for (const Mark& mark : finish.marks_) {
            lines.push_back({ mark.uv.x, mark.uv.y, mark.angle });
        }
        glass.SetCutLines(lines);
        glass.SetImpactPoints({});
        glass.SetBlast(false);
        finish.impactUV_ = finish.marks_.empty() ? kScreenCenterUV : finish.marks_.back().uv;
    }
};

/** @brief 爆弾や打撃の武器: 小さな衝撃が並べ方どおりに続き、静止の後に真ん中で大きな一撃 → 衝撃の所からひびが広がって割れる */
class ClearFinish::ImpactStyle final : public ClearFinish::IStrikeStyle {
public:
    /** @brief 並べ方に合わせた小さな衝撃と静止の後の大きな一撃を並べる */
    std::vector<Mark> BuildMarks(const FinishProfile& profile, std::mt19937& rng) const override {
        const FinishTuning& tune = profile.tuning;
        std::vector<float> delays;
        const int blastCount = RandomCount(rng, tune.blastCount, tune.blastCountJitter);
        const float lastBlast = FillScatteredDelays(delays, blastCount, tune.blastInterval, tune.blastIntervalJitter, rng);
        std::vector<Mark> marks;
        PlaceBlasts(marks, delays, tune, rng);
        // 大きな一撃は静止が明けてから画面の真ん中で1回
        const float finaleStart = delays.empty() ? 0.0f : lastBlast + tune.blastSeconds + tune.bombSilenceSeconds;
        marks.push_back({ kScreenCenterUV, 0.0f, finaleStart, true });
        return marks;
    }
    /** @brief 小さな衝撃は軽く大きな一撃は強く揺らして光らせる、炎の時だけ爆発の音も重ねる */
    void PlayHit(const FinishTuning& tune, const HitEffectPlayer& fx, const Mark& mark) const override {
        if (mark.finale) {
            PlayStrikeEffects(fx, tune.finaleFlash, tune.finaleImpact, tune.finaleSound, tune.soundVolume);
            if (tune.blastFlame) {
                gameSounds::Play(SoundCue::kExplosion);
            }
        } else {
            PlayStrikeEffects(fx, tune.blastFlash, tune.blastImpact, tune.blastSound, tune.soundVolume);
        }
    }
    /** @brief 衝撃の玉を一気にふくらませて薄れさせ、その真ん中に明るい芯を重ねる */
    void Draw(ClearFinish& finish, size_t index, float since) const override {
        const FinishTuning& tune = finish.Tuning();
        const Mark& mark = finish.marks_[index];
        const float seconds = mark.finale ? tune.finaleBlastSeconds : tune.blastSeconds;
        const float progress = easing::Progress(since, seconds);
        if (progress >= 1.0f) {
            return;
        }
        const float grow = easing::EaseOutCubic(progress);
        const float fade = 1.0f - progress * progress;
        const float size = (mark.finale ? tune.finaleBlastSize : tune.blastSize) * grow;
        const Vector2 center = ToScreen(mark.uv);
        auto drawBall = [&](Sprite& sprite, float ballSize, Vector4 color) {
            color.w *= fade;
            sprite.SetPosition(center);
            sprite.SetSize({ ballSize, ballSize });
            sprite.SetRotation(mark.angle);
            sprite.SetColor(color);
            sprite.Update();
            sprite.Draw();
        };
        drawBall(*finish.blastGlows_[index], size, tune.blastColor);
        drawBall(*finish.blastCores_[index], size * tune.blastCoreScale, tune.blastCoreColor);
    }
    /** @brief 大きな一撃が広がり切って少し待つまで */
    float TailSeconds(const FinishTuning& tune) const override {
        return tune.finaleBlastSeconds + tune.bombHoldSeconds;
    }
    /** @brief 衝撃が入ったすべての所を起点に、放射状のひびを広げて割る（大きな一撃の真ん中から崩れる） */
    void PrepareGlass(ClearFinish& finish, GlassShatterEffect& glass) const override {
        glass.SetCutLines({});
        std::vector<GlassShatterEffect::ImpactPoint> points;
        for (const Mark& mark : finish.marks_) {
            points.push_back({ mark.uv.x, mark.uv.y });
        }
        glass.SetImpactPoints(points);
        // 炎の時は破片が外へ吹き飛び、ひびが炎の色になる
        glass.SetBlast(finish.Tuning().blastFlame);
        finish.impactUV_ = finish.marks_.empty() ? kScreenCenterUV : finish.marks_.back().uv;
    }
};

// ══════════════════════════════════════════════════════
// 段階
// ══════════════════════════════════════════════════════

/** @brief 演出の1段階（状態はClearFinish側が持ち、段階は時間の進め方だけを決める） */
class ClearFinish::IPhase {
public:
    /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
    virtual ~IPhase() = default;
    /** @brief この状態へ入る際の初期設定を適用する */
    virtual void Enter(ClearFinish&) const { }
    /** @return この段階を終えたらtrue */
    virtual bool Update(ClearFinish& finish) const = 0;
};

/** @brief 並べた斬線・爆発を時刻どおりに入れ、最後の一撃から少し待って終える */
class ClearFinish::StrikePhase final : public ClearFinish::IPhase {
public:
    /** @brief 決めを始める */
    void Enter(ClearFinish& finish) const override {
        finish.striking_ = true;
    }
    /** @brief 時刻が来た印を入れ、最後の印の後の待ちが済んだら終える */
    bool Update(ClearFinish& finish) const override {
        finish.StartDueMarks();
        return finish.marksStarted_ >= finish.marks_.size()
            && finish.strikeTimer_ >= finish.LastMarkDelay() + finish.style_->TailSeconds(finish.Tuning());
    }
};

/** @brief 決めを入れた画面をガラスのように割り、破片を落として後ろの結果画面を見せる */
class ClearFinish::ShatterPhase final : public ClearFinish::IPhase {
public:
    /** @brief 割れ方と速さを決めて割り始める（割る前の画面はシーンが次の描画で撮る） */
    void Enter(ClearFinish& finish) const override {
        const FinishTuning& tune = finish.Tuning();
        finish.striking_ = false;
        GlassShatterEffect* glass = finish.services_.glass;
        if (glass == nullptr) {
            return;
        }
        finish.style_->PrepareGlass(finish, *glass);
        glass->SetImpactUV(finish.impactUV_.x, finish.impactUV_.y);
        glass->SetCrackWidth(tune.crackWidth);
        glass->SetShardSpeed(tune.shardSpeed);
        glass->SetDuration(tune.shatterSeconds);
        // 割れて散った破片が集まり直してはまった所から後ろの結果画面が見える
        glass->SetReassemble(true);
        glass->Start();
        gameSounds::Play(SoundCue::kGlassShatter);
    }
    /** @brief 破片が落ち切ったら終える */
    bool Update(ClearFinish& finish) const override {
        GlassShatterEffect* glass = finish.services_.glass;
        if (glass == nullptr) {
            return true;
        }
        glass->Update(gameConstants::kFrameDeltaTime);
        return glass->IsFinished();
    }
};

/** @brief 割れ落ちた後の結果画面を決めた長さだけ見せる */
class ClearFinish::ResultPhase final : public ClearFinish::IPhase {
public:
    /** @brief 結果画面が出たことをシーンへ伝える（シーンはこれでクリアの曲を流す） */
    void Enter(ClearFinish& finish) const override {
        finish.resultShownPending_ = true;
    }
    /** @brief 結果画面を見せ終えたら終える */
    bool Update(ClearFinish& finish) const override {
        return finish.phaseTimer_ >= finish.setup_.resultSeconds;
    }
};

namespace {
/** @brief 段階の並び（決め → 割れる → 結果、倒し方の違いはIStrikeStyleが持つ） */
const std::vector<const ClearFinish::IPhase*>& Phases() {
    static const ClearFinish::StrikePhase kStrike;
    static const ClearFinish::ShatterPhase kShatter;
    static const ClearFinish::ResultPhase kResult;
    static const std::vector<const ClearFinish::IPhase*> kPhases = { &kStrike, &kShatter, &kResult };
    return kPhases;
}

/** @brief 決め方のstyleに合う見せ方（impactなら衝撃、それ以外は斬線） */
const ClearFinish::IStrikeStyle& StyleFor(const FinishTuning& tune) {
    static const ClearFinish::BladeStyle kBlade;
    static const ClearFinish::ImpactStyle kImpact;
    if (tune.style == kImpactStyleName) {
        return kImpact;
    }
    return kBlade;
}

/** @brief 自動テストの網羅で数える名前（weaponsに書いた名前、無ければ既定） */
std::string CoverageNameFor(const std::string& profileName) {
    for (const auto& entry : Config().profiles) {
        if (entry.first == profileName) {
            return entry.first;
        }
    }
    return kDefaultProfileName;
}
} // namespace

// ══════════════════════════════════════════════════════
// 進行
// ══════════════════════════════════════════════════════

ClearFinish::ClearFinish() = default;
/** @brief unique_ptrで持つ不完全型のメンバを破棄するため、定義をcppに置く */
ClearFinish::~ClearFinish() = default;

/** @brief 暗幕・斬線・爆発のスプライトを作る（シーンのInitializeで1回） */
void ClearFinish::Initialize(SpriteCommon* spriteCommon) {
    // 自動テストの網羅のまとめに数える
    testCoverage::Declare("clear_finish", kDefaultProfileName);
    for (const auto& entry : Config().profiles) {
        testCoverage::Declare("clear_finish", entry.first);
    }
    // 途中で作ったり捨てたりしないよう、設定にある本数ぶんを最初に作っておく
    auto create = [spriteCommon](const char* texture) {
        auto sprite = std::make_unique<Sprite>();
        sprite->Initialize(spriteCommon, texture);
        return sprite;
    };
    dim_ = create("Resources/white.png");
    dim_->SetPosition({ 0.0f, 0.0f });
    dim_->SetSize({ gameConstants::kScreenWidth, gameConstants::kScreenHeight });
    // どの武器の決め方でも足りるように一番多い本数ぶんを作る
    const size_t slashCount = MaxSlashSprites();
    for (size_t i = 0; i < slashCount; ++i) {
        // 斬線は始点（左端の中央）を基準に伸ばす
        slashGlows_.push_back(create("Resources/white.png"));
        slashCores_.push_back(create("Resources/white.png"));
        slashGlows_.back()->SetAnchorPoint({ 0.0f, 0.5f });
        slashCores_.back()->SetAnchorPoint({ 0.0f, 0.5f });
    }
    // 衝撃は小さな衝撃の数と大きな一撃の1つぶん（中心を基準に置く）
    const size_t blastCount = MaxBlastSprites();
    for (size_t i = 0; i < blastCount; ++i) {
        blastGlows_.push_back(create(kBlastTexture));
        blastGlows_.back()->SetAnchorPoint({ 0.5f, 0.5f });
        blastCores_.push_back(create(kBlastTexture));
        blastCores_.back()->SetAnchorPoint({ 0.5f, 0.5f });
    }
}

/** @brief 演出を最初から始める */
void ClearFinish::Start(const Setup& setup, const Services& services) {
    // 自動テストの網羅のまとめに数える
    testCoverage::Cover("clear_finish", CoverageNameFor(setup.profile));
    setup_ = setup;
    services_ = services;
    profile_ = &ProfileFor(setup.profile);
    style_ = &StyleFor(profile_->tuning);
    phases_ = Phases();
    phaseIndex_ = 0;
    phaseTimer_ = 0.0f;
    active_ = true;
    playing_ = true;
    finishedPending_ = false;
    resultShownPending_ = false;
    striking_ = false;
    strikeTimer_ = 0.0f;
    dimAlpha_ = 0.0f;
    marksStarted_ = 0;
    impactUV_ = kScreenCenterUV;
    // 斬線・爆発の位置と向きは始めるたびに作り直して毎回違う斬られ方に見せる（乱数が無ければ固定の種で作る）
    std::mt19937 fallbackRng;
    marks_ = style_->BuildMarks(*profile_, services_.rng != nullptr ? *services_.rng : fallbackRng);
    phases_[phaseIndex_]->Enter(*this);
}

/** @brief 今の倒し方の調整値（始める前は既定の決め方） */
const FinishTuning& ClearFinish::Tuning() const {
    return profile_ != nullptr ? profile_->tuning : Config().base.tuning;
}

/** @brief 結果画面が出た最初の1回だけtrueを返す */
bool ClearFinish::ConsumeResultShown() {
    const bool shown = resultShownPending_;
    resultShownPending_ = false;
    return shown;
}

/** @brief 1フレーム進める */
void ClearFinish::Update() {
    if (!playing_) {
        return;
    }
    phaseTimer_ += gameConstants::kFrameDeltaTime;
    if (striking_) {
        strikeTimer_ += gameConstants::kFrameDeltaTime;
        UpdateDim();
    }
    if (phases_[phaseIndex_]->Update(*this)) {
        AdvancePhase();
    }
}

/** @brief 段階を次へ進める（最後まで行ったら終える） */
void ClearFinish::AdvancePhase() {
    ++phaseIndex_;
    phaseTimer_ = 0.0f;
    if (phaseIndex_ >= phases_.size()) {
        // 結果画面はシーンが切り替わるまで出し続ける
        playing_ = false;
        finishedPending_ = true;
        return;
    }
    phases_[phaseIndex_]->Enter(*this);
}

/** @brief 決めの間、画面を暗くしていく */
void ClearFinish::UpdateDim() {
    dimAlpha_ = easing::EaseOutCubic(easing::Progress(strikeTimer_, Tuning().dimSeconds));
}

/** @brief 入る時刻が来た斬線・爆発の揺れとフラッシュを出す */
void ClearFinish::StartDueMarks() {
    while (marksStarted_ < marks_.size() && strikeTimer_ >= marks_[marksStarted_].delay) {
        const HitEffectPlayer fx(services_.particles, services_.shaker, services_.rng);
        style_->PlayHit(Tuning(), fx, marks_[marksStarted_]);
        ++marksStarted_;
    }
}

/** @brief 最後の斬線・爆発が入る時刻 */
float ClearFinish::LastMarkDelay() const {
    return marks_.empty() ? 0.0f : marks_.back().delay;
}

/** @brief 割る前のゲーム画面を描くべきか（決めの間と、割る前の画面を撮る1フレーム） */
bool ClearFinish::ShowsGameFrame() const {
    return striking_ || (services_.glass != nullptr && services_.glass->NeedCapture());
}

/** @brief 最後まで見せ終えた最初の1回だけtrueを返す */
bool ClearFinish::ConsumeFinished() {
    const bool finished = finishedPending_;
    finishedPending_ = false;
    return finished;
}

/** @brief 暗幕・斬線・爆発を描く（ゲーム画面の上、割る前の画面を撮る前に） */
void ClearFinish::DrawStrikeOverlay() {
    if (!active_ || !ShowsGameFrame()) {
        return;
    }
    Vector4 dimColor = Tuning().dimColor;
    dimColor.w *= dimAlpha_;
    dim_->SetColor(dimColor);
    dim_->Update();
    dim_->Draw();
    // 入った印だけを入ってからの秒数に合わせて描く
    for (size_t i = 0; i < marksStarted_; ++i) {
        style_->Draw(*this, i, strikeTimer_ - marks_[i].delay);
    }
}

} // namespace engine::game
