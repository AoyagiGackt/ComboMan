/**
 * @file SlashMark.cpp
 * @brief 画面上に一瞬だけ残る斬撃線エフェクト（SlashMark）の生成・更新・描画の実装
 */
#include "SlashMark.h"
#include "EngineContext.h"
#include "TextureManager.h"
#include <algorithm>
#include <cmath>
using namespace engine::graphics;

namespace engine::game {
namespace {
// 層ごとの画像
constexpr const char* kCoreTexture = "Resources/Effects/slashCutCore.png"; // 両端が尖った硬い縁の刃の形
constexpr const char* kGlowTexture = "Resources/Effects/slashCutGlow.png"; // 縁がなだらかに消える刃の形

// 線が走って伸びきるまで
constexpr float kDrawOnSeconds = 0.06f; // 伸びきるまでの時間
constexpr float kDrawOnMaxRatio = 0.35f; // 伸びる時間は表示時間のこの割合まで

// 光
constexpr float kGlowWidthMult = 4.2f; // 太さに対する光の幅
constexpr float kGlowAlpha = 0.45f; // 光の濃さ
constexpr float kGlowFlashBoost = 0.8f; // 出た瞬間に光を広げる量

// 空間の裂け目
constexpr float kRiftWidthMult = 1.5f; // 太さに対する裂け目の幅
constexpr float kRiftDarkness = 0.08f; // 裂け目の色に残す元の色の割合
constexpr float kRiftAlpha = 0.9f; // 裂け目の濃さ
constexpr float kRiftDelaySeconds = 0.02f; // 芯が走ってから裂け目が開き始めるまで
constexpr float kRiftOpenSeconds = 0.1f; // 裂け目が開ききるまでの時間
constexpr float kRiftOpenMaxRatio = 0.4f; // 開く時間は表示時間のこの割合まで

// 芯
constexpr float kCoreWidthMult = 0.6f; // 太さに対する芯の幅
constexpr float kCoreWhiteBlend = 0.8f; // 芯の色を白へ寄せる割合
constexpr float kCoreFlashBoost = 1.2f; // 出た瞬間に芯を太らせる量
constexpr float kFlashSeconds = 0.08f; // 出た瞬間の太りが引くまでの時間

// 閉じ方
constexpr float kCloseStartRatio = 0.55f; // 表示時間のこの割合から細く閉じ始める
constexpr float kFadeStartRatio = 0.7f; // 表示時間のこの割合から薄くなり始める

// 芯の脇の細い線
constexpr int kHairCount = 2; // 1本の斬撃線に添える細い線の数
constexpr float kHairWidthMult = 0.22f; // 太さに対する細い線の幅
constexpr float kHairMinWidth = 1.0f; // 細い線の最小の幅（ピクセル）
constexpr float kHairOffsetMin = 1.5f; // 芯からずらす距離の最小（太さの倍率）
constexpr float kHairOffsetMax = 3.5f; // 芯からずらす距離の最大（太さの倍率）
constexpr float kHairAngleJitter = 0.035f; // 向きのずれの最大（ラジアン）
constexpr float kHairLengthMin = 0.45f; // 長さの最小（元の線に対する割合）
constexpr float kHairLengthMax = 0.85f; // 長さの最大（元の線に対する割合）
constexpr float kHairDelayMax = 0.05f; // 出るまでの待ち時間の最大
constexpr float kHairDurationRatio = 0.55f; // 表示時間（元の線に対する割合）

constexpr float kMinVisibleWidth = 0.4f; // これより細い層は描かない（ピクセル）
constexpr float kMinVisibleAlpha = 0.004f; // これより薄い層は描かない

/** @brief 0〜1 へ収めた割合を返す（分母が0なら1） */
float Ratio(float value, float span) {
    if (span <= 0.0f) {
        return 1.0f;
    }
    return std::clamp(value / span, 0.0f, 1.0f);
}

/** @brief 速く出てゆっくり止まる補間 */
float EaseOutCubic(float t) {
    const float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

/** @brief 色を白へ寄せる */
Vector4 BlendToWhite(const Vector4& color, float blend) {
    return { color.x + (1.0f - color.x) * blend, color.y + (1.0f - color.y) * blend,
        color.z + (1.0f - color.z) * blend, color.w };
}
} // namespace

/** @brief シングルトンインスタンスを取得する */
SlashMark* SlashMark::GetInstance() {
    static SlashMark sInstance;
    return &sInstance;
}

/** @brief 斬撃線用Spriteの生成に使う共通設定を受け取って初期化する */
void SlashMark::Initialize(SpriteCommon* spriteCommon) {
    spriteCommon_ = spriteCommon;
    // 最初の斬撃で読み込みが走らないよう、層の画像を先に読んでおく
    engine::Services().textures->LoadTexture(kCoreTexture);
    engine::Services().textures->LoadTexture(kGlowTexture);
}

/** @brief 層の種類に合う画像のスプライトをプールから取り出す（無ければ新しく作る） */
std::unique_ptr<Sprite> SlashMark::AcquireSprite(Layer layer) {
    auto& pool = spritePool_[static_cast<int>(layer)];
    if (!pool.empty()) {
        std::unique_ptr<Sprite> sprite = std::move(pool.back());
        pool.pop_back();
        return sprite;
    }
    auto sprite = std::make_unique<Sprite>();
    sprite->Initialize(spriteCommon_, layer == Layer::kGlow ? kGlowTexture : kCoreTexture);
    sprite->SetAnchorPoint({ 0.0f, 0.5f }); // 始点を基準に長さ方向へ伸ばす
    return sprite;
}

/** @brief 0〜1 の擬似乱数を返す（細い線のずれに使う） */
float SlashMark::NextRandom() {
    // xorshift で十分（見た目のばらつきにしか使わない）
    randomState_ ^= randomState_ << 13;
    randomState_ ^= randomState_ >> 17;
    randomState_ ^= randomState_ << 5;
    constexpr float kToUnit = 1.0f / 4294967296.0f;
    return static_cast<float>(randomState_) * kToUnit;
}

/** @brief 新しい斬撃線を登録する */
void SlashMark::Spawn(const SlashMarkParams& params) {
    if (!spriteCommon_) {
        return;
    }
    const float dx = params.end.x - params.start.x;
    const float dy = params.end.y - params.start.y;
    const float length = std::sqrt(dx * dx + dy * dy);
    const float angle = std::atan2(dy, dx);

    // 下から光・裂け目・芯の順に重ねる
    Vector4 glowColor = params.color;
    glowColor.w *= kGlowAlpha;
    SpawnLayer(Layer::kGlow, params.start, angle, length, params.thickness * kGlowWidthMult, glowColor, 0.0f, params.duration);

    const Vector4 riftColor = { params.color.x * kRiftDarkness, params.color.y * kRiftDarkness,
        params.color.z * kRiftDarkness, params.color.w * kRiftAlpha };
    SpawnLayer(Layer::kRift, params.start, angle, length, params.thickness * kRiftWidthMult, riftColor,
        kRiftDelaySeconds, params.duration);

    const Vector4 coreColor = BlendToWhite(params.color, kCoreWhiteBlend);
    SpawnLayer(Layer::kCore, params.start, angle, length, params.thickness * kCoreWidthMult, coreColor, 0.0f, params.duration);

    // 芯の脇に、少しずれた向きと位置で細い線を一瞬走らせ、空間が何重にも切れたように見せる
    const Vector2 normal = { -std::sin(angle), std::cos(angle) };
    for (int i = 0; i < kHairCount; ++i) {
        const float side = (i % 2 == 0) ? 1.0f : -1.0f;
        const float offset = side * params.thickness * (kHairOffsetMin + (kHairOffsetMax - kHairOffsetMin) * NextRandom());
        const float hairLength = length * (kHairLengthMin + (kHairLengthMax - kHairLengthMin) * NextRandom());
        const float along = (length - hairLength) * NextRandom();
        const float hairAngle = angle + (NextRandom() * 2.0f - 1.0f) * kHairAngleJitter;
        const Vector2 start = { params.start.x + std::cos(angle) * along + normal.x * offset,
            params.start.y + std::sin(angle) * along + normal.y * offset };
        const float width = (std::max)(params.thickness * kHairWidthMult, kHairMinWidth);
        SpawnLayer(Layer::kHair, start, hairAngle, hairLength, width, coreColor, kHairDelayMax * NextRandom(),
            params.duration * kHairDurationRatio);
    }
}

/** @brief 層1枚分のエントリを登録し、すぐ描ける状態にする */
void SlashMark::SpawnLayer(Layer layer, const Vector2& start, float angle, float length, float thickness,
    const Vector4& color, float delay, float duration) {
    Entry entry;
    entry.sprite = AcquireSprite(layer);
    entry.layer = layer;
    entry.start = start;
    entry.angle = angle;
    entry.length = length;
    entry.thickness = thickness;
    entry.baseColor = color;
    entry.delay = delay;
    entry.duration = duration;
    // 更新を待たずに描かれても古い行列で出ないよう、ここで一度反映しておく
    ApplyEntry(entry);
    entries_.push_back(std::move(entry));
}

/** @brief 経過時間から層の長さ・太さ・濃さを決めてスプライトへ反映する */
void SlashMark::ApplyEntry(Entry& entry) const {
    const float elapsed = entry.timer - entry.delay;
    const float life = entry.duration - entry.delay;
    if (elapsed < 0.0f || life <= 0.0f) {
        entry.visible = false;
        return;
    }
    const float t = Ratio(elapsed, life);

    // 始点から終点へ走るように伸びる
    float lengthRate = 1.0f;
    if (!entry.grown) {
        lengthRate = EaseOutCubic(Ratio(elapsed, (std::min)(kDrawOnSeconds, life * kDrawOnMaxRatio)));
    }

    // 出た瞬間に太く光り、終わり際に細く閉じる
    const float flash = 1.0f - Ratio(elapsed, kFlashSeconds);
    const float close = 1.0f - Ratio(t - kCloseStartRatio, 1.0f - kCloseStartRatio);
    const float fade = 1.0f - Ratio(t - kFadeStartRatio, 1.0f - kFadeStartRatio);
    float widthRate = close;
    float alphaRate = fade;
    switch (entry.layer) {
    case Layer::kGlow:
        widthRate = 1.0f + kGlowFlashBoost * flash;
        alphaRate = (1.0f - t) * (1.0f - t);
        break;
    case Layer::kRift:
        // 芯が走った後を追って裂け目が開く
        widthRate = EaseOutCubic(Ratio(elapsed, (std::min)(kRiftOpenSeconds, life * kRiftOpenMaxRatio))) * close;
        break;
    case Layer::kCore:
    case Layer::kHair:
        widthRate = (1.0f + kCoreFlashBoost * flash) * close;
        break;
    default:
        break;
    }

    const float width = entry.thickness * widthRate;
    Vector4 color = entry.baseColor;
    color.w *= alphaRate;
    entry.visible = width >= kMinVisibleWidth && color.w >= kMinVisibleAlpha && lengthRate > 0.0f;
    if (!entry.visible) {
        return;
    }
    entry.sprite->SetPosition(entry.start);
    entry.sprite->SetRotation(entry.angle);
    entry.sprite->SetSize({ entry.length * lengthRate, width });
    entry.sprite->SetColor(color);
    entry.sprite->Update();
}

/** @brief 毎フレームタイマーを更新し、時間切れの斬撃線を削除する */
void SlashMark::Update(float dt) {
    for (auto& entry : entries_) {
        entry.timer += dt;
        if (!entry.grown && entry.timer - entry.delay >= kDrawOnSeconds) {
            entry.grown = true;
        }
        ApplyEntry(entry);
    }

    // 時間切れの線はスプライトを破棄せずプールへ戻す
    for (auto& entry : entries_) {
        if (entry.timer >= entry.duration) {
            spritePool_[static_cast<int>(entry.layer)].push_back(std::move(entry.sprite));
        }
    }
    std::erase_if(entries_, [](const Entry& e) {
        return e.sprite == nullptr;
    });
}

/** @brief 全斬撃線を描画コマンドとして積む */
void SlashMark::Draw() {
    for (auto& entry : entries_) {
        if (entry.visible) {
            entry.sprite->Draw();
        }
    }
}

/** @brief 表示中の全斬撃線を指定色で一斉に光らせ、指定時間で消えるようにする */
void SlashMark::FlashAll(const Vector4& color, float duration) {
    for (auto& entry : entries_) {
        // 裂け目は暗いまま開き直し、ほかの層は濃さを保ったまま色だけ差し替える
        if (entry.layer != Layer::kRift) {
            const float alpha = (std::min)(entry.baseColor.w, color.w);
            entry.baseColor = { color.x, color.y, color.z, alpha };
        }
        entry.grown = true;
        entry.delay = 0.0f;
        entry.timer = 0.0f;
        entry.duration = duration;
        ApplyEntry(entry);
    }
}

/** @brief 全斬撃線とプールを解放する（GPUの完了を待った後、シーン終了時にだけ呼ぶ） */
void SlashMark::Clear() {
    // シーン終了時（SceneManagerがGPUの完了を待った後）に呼ばれるので、プールごと解放してよい
    entries_.clear();
    for (auto& pool : spritePool_) {
        pool.clear();
    }
}

} // namespace engine::game
