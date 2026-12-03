/**
 * @file FinisherEffects.cpp
 * @brief フィニッシャースラッシュの演出のうち、本編とバトルテストで共通の部分の実装
 */
#include "FinisherEffects.h"
#include "HitEffectLibrary.h"
#include "CombatTuning.h"
#include "FinisherPatternTuning.h"
#include "BladeFlashEffect.h"
#include "Camera.h"
#include "GameConstants.h"
#include "GlassShatterEffect.h"
#include "SceneShared.h"
#include "SlashMark.h"
#include "SpaceDistortionEffect.h"
#include <algorithm>
#include <cmath>

namespace engine::game::finisherEffects {
namespace {
// 画面割れの中心
constexpr float kMinClipW = 0.0001f; // これ以下のw成分ではスクリーン座標へ変換しない（カメラの背後）
constexpr float kNdcToUvScale = 0.5f; // NDC（-1〜1）を UV（0〜1）へ変える倍率と中心

// 武器ごとの刻み方
constexpr float kGoldenFraction = 0.618034f; // 本数の順に並べても偏らないように散らす割合（黄金比の端数）
constexpr float kGoldenAngle = 2.399963f; // 放射状の線を偏らず散らす角度（ラジアン）
constexpr float kScreenUseRatio = 0.85f; // 画面の端からはみ出さないように使う広さの割合
constexpr float kCrossPairSpreadY = 0.7f; // 十字の斬り跡を縦に散らす広さの割合
constexpr float kCrossSecondOffset = 0.382f; // 十字の縦の散らしを横の散らしとずらす割合
constexpr float kCrescentInnerRatio = 0.8f; // 三日月の弧の内側の輪の半径の割合
constexpr float kCrescentOuterRatio = 1.2f; // 三日月の弧の外側の輪の半径の割合
constexpr float kPierceSpreadRatio = 0.3f; // 突き線の中心を敵から横へずらす広さ（radius に対する割合）
constexpr float kBounceHeightRatio = 0.75f; // 跳ね返りの折れ線が届く画面の高さの割合
constexpr float kQuarterTurn = gameConstants::kHalfPi * 0.5f; // 十字の線の傾き（45度）

/** @brief 小数部分を返す */
float Fraction(float value) {
    return value - std::floor(value);
}

/** @brief 0〜1 の値を -1〜1 へ広げる */
float Signed(float unit) {
    return unit * 2.0f - 1.0f;
}

/** @brief 刻み方ごとに、何本目かから斬撃線の中心・向き・片側の長さを決める */
BeatSlash ShapeBeatSlash(std::mt19937& rng, const FinisherPatternData& data, const BeatSlashRequest& request, float baseLength) {
    const int index = request.lineIndex;
    const int lineCount = (std::max)(CombatTune().finisherSlashLines, 1);
    const Vector3& cam = request.cameraPos;
    const Vector3& focus = request.focus;
    const float halfW = gameConstants::kCameraHalfW * kScreenUseRatio;
    const float halfH = gameConstants::kCameraHalfH * kScreenUseRatio;
    const float jitterLimit = data.jitterDegrees * gameConstants::kDegToRad;
    std::uniform_real_distribution<float> jitterDist(-jitterLimit, jitterLimit);
    std::uniform_real_distribution<float> unitDist(0.0f, 1.0f);
    const float jitter = jitterLimit > 0.0f ? jitterDist(rng) : 0.0f;
    const float spread = Signed(Fraction(static_cast<float>(index) * kGoldenFraction));
    const float length = baseLength * data.lengthScale;

    switch (data.pattern) {
    case FinisherPattern::kPierce:
        return { { focus.x + Signed(unitDist(rng)) * data.radius * kPierceSpreadRatio, cam.y + spread * halfH }, jitter, length };
    case FinisherPattern::kCleave:
        return { { cam.x + spread * halfW, cam.y }, gameConstants::kHalfPi + jitter, length };
    case FinisherPattern::kQuake: {
        // 線の片端が敵の所に来るように、向きの方へ長さぶんずらす
        const float angle = static_cast<float>(index) * kGoldenAngle + jitter;
        return { { focus.x + std::cos(angle) * length, focus.y + std::sin(angle) * length }, angle, length };
    }
    case FinisherPattern::kFlurry: {
        const float around = unitDist(rng) * gameConstants::kTwoPi;
        const float distance = std::sqrt(unitDist(rng)) * data.radius;
        return { { focus.x + std::cos(around) * distance, focus.y + std::sin(around) * distance }, unitDist(rng) * gameConstants::kTwoPi, length };
    }
    case FinisherPattern::kCrescent: {
        // 輪の接線を順に回して置き、内側と外側の2重の弧にする
        const float around = gameConstants::kTwoPi * static_cast<float>(index) / static_cast<float>(lineCount) + jitter;
        const float ring = data.radius * (index % 2 == 0 ? kCrescentInnerRatio : kCrescentOuterRatio);
        return { { focus.x + std::cos(around) * ring, focus.y + std::sin(around) * ring }, around + gameConstants::kHalfPi, length };
    }
    case FinisherPattern::kCross: {
        // 2本で1つの十字、同じ中心で傾きを逆にする
        const float pair = static_cast<float>(index / 2);
        const Vector2 center = { cam.x + Signed(Fraction(pair * kGoldenFraction)) * halfW,
            cam.y + Signed(Fraction(pair * kGoldenFraction + kCrossSecondOffset)) * halfH * kCrossPairSpreadY };
        return { center, (index % 2 == 0 ? kQuarterTurn : gameConstants::kHalfPi + kQuarterTurn) + jitter, length };
    }
    case FinisherPattern::kBounce: {
        // 画面の左から右へ、上下の端を交互に結ぶ折れ線の1区間
        const auto corner = [&](int k) {
            const float x = cam.x - halfW + 2.0f * halfW * static_cast<float>(k) / static_cast<float>(lineCount);
            const float y = cam.y + (k % 2 == 0 ? -1.0f : 1.0f) * gameConstants::kCameraHalfH * kBounceHeightRatio;
            return Vector2 { x, y };
        };
        const Vector2 from = corner(index);
        const Vector2 to = corner(index + 1);
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        return { { (from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f }, std::atan2(dy, dx), std::sqrt(dx * dx + dy * dy) * 0.5f };
    }
    case FinisherPattern::kScatter:
    default: {
        // カメラ視界全体のランダムな位置と向き
        std::uniform_real_distribution<float> offXDist(-gameConstants::kCameraHalfW, gameConstants::kCameraHalfW);
        std::uniform_real_distribution<float> offYDist(-gameConstants::kCameraHalfH, gameConstants::kCameraHalfH);
        const float angle = unitDist(rng) * gameConstants::kTwoPi;
        return { { cam.x + offXDist(rng), cam.y + offYDist(rng) }, angle, length };
    }
    }
}

/** @brief 色 a を色 b へ rate の割合で寄せる */
Vector4 MixTowards(const Vector4& a, const Vector4& b, float rate) {
    const float t = std::clamp(rate, 0.0f, 1.0f);
    return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w };
}
} // namespace

/** @brief 武器ごとの刻み方で、解放の瞬間まで残る斬撃線を1本出す */
BeatSlash SpawnBeatSlash(std::mt19937& rng, const BeatSlashRequest& request) {
    const auto& visuals = HitEffectLibrary::GetInstance()->FinisherVisuals();
    const FinisherPatternData& data = FinisherPatternTuning::Get(request.weapon);
    std::uniform_real_distribution<float> lenDist(visuals.slashLineLengthMin, visuals.slashLineLengthMax);
    std::uniform_real_distribution<float> thickDist(visuals.slashLineThicknessMin, visuals.slashLineThicknessMax);
    const BeatSlash slash = ShapeBeatSlash(rng, data, request, lenDist(rng));
    const Vector2 dir = { std::cos(slash.angle), std::sin(slash.angle) };
    const Vector3& cameraPos = request.cameraPos;
    const int lineIndex = request.lineIndex;
    const Vector4 color = MixTowards(visuals.slashLineColor, request.weaponColor, data.tint);

    // 解放の瞬間まで全ての斬撃線を画面に残す（後の線ほど残す時間が短い）
    const float duration = (CombatTune().finisherSlashLines - 1 - lineIndex) * CombatTune().finisherLineInterval
        + CombatTune().finisherImpactDelay + visuals.slashLineLingerSeconds;
    sceneShared::SpawnSlashMarkWorld(
        { slash.center.x - dir.x * slash.length, slash.center.y - dir.y * slash.length },
        { slash.center.x + dir.x * slash.length, slash.center.y + dir.y * slash.length },
        cameraPos.x, cameraPos.y, color, thickDist(rng) * data.thicknessScale, duration);
    return slash;
}

/** @brief 斬撃線の位置でガラス質の刃を明滅させる */
void EmitBeatBlades(engine::graphics::BladeFlashEffect& blades, const Vector3& center) {
    const auto& visuals = HitEffectLibrary::GetInstance()->FinisherVisuals();
    blades.Emit(center, visuals.beatBladeCount, visuals.beatBladeRadius, visuals.beatBladeSpeedMin, visuals.beatBladeSpeedMax);
}

/** @brief 解放の瞬間に、刃を一斉に放ち、空間のゆがみを最大にする */
void EmitReleaseBlades(engine::graphics::BladeFlashEffect& blades, engine::graphics::SpaceDistortionEffect& warp,
    const Vector3& center) {
    const auto& visuals = HitEffectLibrary::GetInstance()->FinisherVisuals();
    blades.Emit(center, visuals.releaseBladeCount, HitEffectLibrary::GetInstance()->SceneParticles().finisherSlashRadius, visuals.releaseBladeSpeedMin, visuals.releaseBladeSpeedMax);
    warp.AddImpulse(visuals.releaseWarpImpulse);
}

/** @brief 溜めた斬撃線を白く光らせてから消し、center を通る太く短い斬撃線を重ねる */
void SpawnReleaseSlashes(std::mt19937& rng, const Vector3& center, const Vector3& cameraPos,
    std::vector<BeatSlash>* released) {
    const auto& visuals = HitEffectLibrary::GetInstance()->FinisherVisuals();
    SlashMark::GetInstance()->FlashAll(visuals.slashFlashColor, visuals.slashFlashSeconds);
    std::uniform_real_distribution<float> angleDist(0.0f, gameConstants::kTwoPi);
    // center を通るランダムな向きの斬撃線を、フィニッシャーの半径いっぱいに引く
    for (int i = 0; i < visuals.releaseSlashCount; ++i) {
        const float ang = angleDist(rng);
        const Vector2 dir = { std::cos(ang), std::sin(ang) };
        if (released != nullptr) {
            released->push_back({ { center.x, center.y }, ang, HitEffectLibrary::GetInstance()->SceneParticles().finisherSlashRadius });
        }
        sceneShared::SpawnSlashMarkWorld(
            { center.x - dir.x * HitEffectLibrary::GetInstance()->SceneParticles().finisherSlashRadius,
                center.y - dir.y * HitEffectLibrary::GetInstance()->SceneParticles().finisherSlashRadius },
            { center.x + dir.x * HitEffectLibrary::GetInstance()->SceneParticles().finisherSlashRadius,
                center.y + dir.y * HitEffectLibrary::GetInstance()->SceneParticles().finisherSlashRadius },
            cameraPos.x, cameraPos.y, visuals.slashFlashColor, visuals.releaseSlashThickness, visuals.releaseSlashSeconds);
    }
}

/** @brief world を画面の UV へ投影し、そこから画面が割れる演出を始める（カメラの後ろなら中心は前回のまま） */
void StartShatterAt(engine::graphics::GlassShatterEffect& shatter, const engine::graphics::Camera& camera,
    const Vector3& world) {
    Vector2 uv;
    if (ProjectToUv(camera, world, uv)) {
        shatter.SetImpactUV(uv.x, uv.y);
    }
    shatter.Reset();
    shatter.Start();
}

/** @brief 斬撃線を画面の斬線へ写して割る線にし、そこから画面が割れ落ちる演出を始める */
void StartSlashShatterAt(engine::graphics::GlassShatterEffect& shatter, const engine::graphics::Camera& camera,
    const Vector3& world, const std::vector<BeatSlash>& slashes) {
    std::vector<engine::graphics::GlassShatterEffect::CutLine> lines;
    for (const BeatSlash& slash : slashes) {
        Vector2 uv;
        if (!ProjectToUv(camera, { slash.center.x, slash.center.y, world.z }, uv)) {
            continue;
        }
        // ワールドは上が +Y、画面は下が +Y なので、傾きは向きを反転して渡す
        lines.push_back({ uv.x, uv.y, -slash.angle });
    }
    shatter.SetCutLines(lines);
    shatter.SetImpactPoints({});
    StartShatterAt(shatter, camera, world);
}

/** @brief 行ベクトルの射影規約に従ってUVを求め、透視除算できない位置を除外する */
bool ProjectToUv(const engine::graphics::Camera& camera, const Vector3& world, Vector2& uv) {
    // 行ベクトル規約  clip = world * VP
    const Matrix4x4 vp = Multiply(camera.GetViewMatrix(), camera.GetProjectionMatrix());
    const float cx = world.x * vp.m[0][0] + world.y * vp.m[1][0] + world.z * vp.m[2][0] + vp.m[3][0];
    const float cy = world.x * vp.m[0][1] + world.y * vp.m[1][1] + world.z * vp.m[2][1] + vp.m[3][1];
    const float cw = world.x * vp.m[0][3] + world.y * vp.m[1][3] + world.z * vp.m[2][3] + vp.m[3][3];
    if (cw > kMinClipW) {
        // NDC は上が +Y、UV は下が +V なので Y だけ反転する
        // 中心が画面の外（連撃で高く打ち上がった敵など）だと、割れや歪みが画面ごと上へ引っ張られて見えるので、画面の中に収める
        uv = { std::clamp(cx / cw * kNdcToUvScale + kNdcToUvScale, 0.0f, 1.0f), std::clamp(kNdcToUvScale - cy / cw * kNdcToUvScale, 0.0f, 1.0f) };
        return true;
    }
    return false;
}

/** @brief ガラス割れと共通の射影・背面判定を使って空間歪みの中心を更新する */
void UpdateWarpCenter(engine::graphics::SpaceDistortionEffect& warp, const engine::graphics::Camera& camera,
    const Vector3& world) {
    Vector2 uv;
    if (ProjectToUv(camera, world, uv)) {
        warp.SetCenterUV(uv.x, uv.y);
    }
}

/** @brief シーン終了時に、画面割れ・空間のゆがみ・刃・斬撃の跡をまとめて片付ける */
void FinalizeAll(engine::graphics::GlassShatterEffect& shatter, engine::graphics::GlassShatterEffect& finisherShatter,
    engine::graphics::SpaceDistortionEffect& warp, engine::graphics::BladeFlashEffect& blades) {
    shatter.Finalize();
    finisherShatter.Finalize();
    warp.Finalize();
    blades.Clear();
    SlashMark::GetInstance()->Clear();
}

} // namespace engine::game::FinisherEffects
