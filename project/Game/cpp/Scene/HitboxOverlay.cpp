/**
 * @file HitboxOverlay.cpp
 * @brief テストシーンのゲーム画像に戦闘とブランコの判定を重ねる
 */
#include "HitboxOverlay.h"
#include "BattleTestScene.h"
#include "CombatRanges.h"
#include "FrustumCulling.h"
#include "GameConstants.h"
#include "MeleeBladeSweep.h"
#include "SwingGrab.h"
#include "UiTheme.h"
#include <cmath>
#include <span>

namespace engine::game {
namespace {
constexpr auto kHoldTime = std::chrono::milliseconds(500); // 当たった瞬間の箱を目で追えるよう残す長さ
constexpr float kZero = 0.0f; // 長さ0の線は向きが決まらないので描かない
constexpr Vector4 kColorGreen = { 0.0f, 1.0f, 0.0f, 1.0f };
constexpr Vector4 kColorCyan = { 0.0f, 1.0f, 1.0f, 1.0f };
constexpr Vector4 kColorYellow = { 1.0f, 1.0f, 0.0f, 1.0f };
constexpr Vector4 kColorMagenta = { 1.0f, 0.0f, 1.0f, 1.0f };
constexpr Vector4 kColorWhite = { 1.0f, 1.0f, 1.0f, 1.0f };
constexpr Vector4 kResult = { 160.0f / 255.0f, 1.0f, 90.0f / 255.0f, 1.0f };
constexpr Vector4 kAttack = { 184.0f / 255.0f, 125.0f / 255.0f, 1.0f, 1.0f };
constexpr Vector4 kSwing = { 1.0f, 196.0f / 255.0f, 115.0f / 255.0f, 1.0f };
constexpr Vector4 kEmpty = { 1.0f, 78.0f / 255.0f, 100.0f / 255.0f, 1.0f };

constexpr float kOne = 1.0f; // 正規化した画面の座標の-1～1を0～2へずらす量
constexpr float kHalf = 0.5f; // 線の太さの真ん中を始点に合わせる
constexpr float kMinClipW = 0.0001f; // カメラの後ろへ回った点は画面へ移せないので描かない
constexpr float kThickness = 1.5f; // 線の太さ（画面の点）
constexpr float kDefaultCrossSize = 0.3f; // 位置の印の十字の腕の長さ
constexpr int kDefaultSphereSegments = 20; // つかめる円を何本の線で近づけるか
constexpr Vector2 kLegendPosition = { 16.0f, 230.0f }; // 凡例の左上、左上の見出しと案内の下
constexpr float kLegendLineHeight = 21.0f; // 凡例の行の間隔
constexpr float kLegendScale = 1.0f; // 凡例の文字の大きさ

/** @brief 決まった数のスプライトを細長い四角として使い、ワールドの線を画面に描く */
class OverlayLines {
public:
    /** @brief 使い回すスプライトと、ワールドから画面へ移す行列を受け取る */
    OverlayLines(std::span<Sprite> lines, const Matrix4x4& viewProjection)
        : lines_(lines), viewProjection_(viewProjection) {}

    /** @brief 2点を画面へ移して線を1本引く、スプライトを使い切ったら引かない */
    void DrawLine(const Vector3& from, const Vector3& to, const Vector4& color) {
        if (used_ == lines_.size()) {
            return;
        }
        const auto a = TransformToClip(from, viewProjection_);
        const auto b = TransformToClip(to, viewProjection_);
        if (a.w < kMinClipW || b.w < kMinClipW) {
            return;
        }
        const auto screen = [](const Vector4& p) -> Vector2 {
            return { (kOne + p.x / p.w) * gameConstants::kScreenCenterX,
                (kOne - p.y / p.w) * gameConstants::kScreenCenterY };
        };
        const Vector2 start = screen(a);
        const Vector2 end = screen(b);
        const float dx = end.x - start.x;
        const float dy = end.y - start.y;
        const float length = std::hypot(dx, dy);
        if (length <= kZero) {
            return;
        }
        Sprite& line = lines_[used_++];
        line.SetPosition(start);
        line.SetSize({ length, kThickness });
        line.SetRotation(std::atan2(dy, dx));
        line.SetColor(color);
        line.Update();
        line.Draw();
    }

    /** @brief 箱の12本の辺を引く、画面の外の箱は線を使わずに飛ばす */
    void DrawAABB(const AABB& box, const Vector4& color) {
        if (used_ == lines_.size() || IsBoxOutsideClipSpace(viewProjection_, box.min, box.max)) {
            return;
        }
        const auto& lo = box.min;
        const auto& hi = box.max;
        for (float z : { lo.z, hi.z }) {
            DrawLine({ lo.x, lo.y, z }, { hi.x, lo.y, z }, color);
            DrawLine({ hi.x, lo.y, z }, { hi.x, hi.y, z }, color);
            DrawLine({ hi.x, hi.y, z }, { lo.x, hi.y, z }, color);
            DrawLine({ lo.x, hi.y, z }, { lo.x, lo.y, z }, color);
        }
        for (float x : { lo.x, hi.x }) {
            for (float y : { lo.y, hi.y }) {
                DrawLine({ x, y, lo.z }, { x, y, hi.z }, color);
            }
        }
    }

    /** @brief 3つの軸に沿った十字で1点を示す */
    void DrawCross(const Vector3& p, float size, const Vector4& color) {
        DrawLine({ p.x - size, p.y, p.z }, { p.x + size, p.y, p.z }, color);
        DrawLine({ p.x, p.y - size, p.z }, { p.x, p.y + size, p.z }, color);
        DrawLine({ p.x, p.y, p.z - size }, { p.x, p.y, p.z + size }, color);
    }

private:
    std::span<Sprite> lines_; ///< 線に使うスプライト（持ち主はHitboxOverlay）
    Matrix4x4 viewProjection_; ///< ワールドから画面へ移す行列
    std::size_t used_ = 0; ///< このフレームで使った数
};

/** @brief 記録した刃だけを囲む範囲を取り出す、奥行きは武器の届く範囲に合わせて箱として見えるようにする */
std::optional<AABB> BladeBounds(const MeleeBladeSweep& sweep, const AABB& reach) {
    std::optional<AABB> blade = sweep.Bounds();
    if (blade) {
        blade->min.z = reach.min.z;
        blade->max.z = reach.max.z;
    }
    return blade;
}

/** @brief 空の結果には元の射程を赤く残して判定が発生した位置を示す、出さない種類は飛ばす */
void DrawMelee(OverlayLines& lines, const HitboxViewParts& parts, const AABB& reach, const std::optional<AABB>& blade, const std::optional<AABB>& result) {
    if (parts.reach) {
        lines.DrawAABB(reach, result ? kColorYellow : kEmpty);
    }
    if (parts.blade && blade) {
        lines.DrawAABB(*blade, kColorMagenta);
    }
    if (parts.result && result) {
        lines.DrawAABB(*result, kResult);
    }
}

/** @brief 足元との距離は横と高さだけで調べるので座板を中心に同じ平面の円を描く */
void DrawSwing(OverlayLines& lines, const StageEditor::SwingState& swing) {
    const Vector3 handle = SwingGrab::HandlePosition(swing);
    lines.DrawCross(swing.pivot, kDefaultCrossSize, kSwing);
    lines.DrawLine(swing.pivot, handle, kSwing);
    lines.DrawCross(handle, kDefaultCrossSize, kSwing);
    const float radius = SwingGrab::GrabRadius();
    Vector3 previous = { handle.x + radius, handle.y, handle.z };
    for (int i = 1; i <= kDefaultSphereSegments; ++i) {
        const float angle = gameConstants::kTwoPi * i / kDefaultSphereSegments;
        const Vector3 point = { handle.x + radius * std::cos(angle), handle.y + radius * std::sin(angle), handle.z };
        lines.DrawLine(previous, point, kSwing);
        previous = point;
    }
}

/** @brief 画像の隅で色と空判定を読み取れるよう、文字にも同じ色を使う、出している種類だけ並べる */
void DrawLegend(FontRenderer& font, const HitboxViewParts& parts, bool empty) {
    Vector2 pos = kLegendPosition;
    const auto line = [&](const Vector4& color, const wchar_t* label) {
        uiDraw::ShadowText(font, label, pos.x, pos.y, kLegendScale, color);
        pos.y += kLegendLineHeight;
    };
    line(kColorWhite, L"当たり判定（内訳はポーズで切り替え）");
    if (parts.body) {
        line(kColorGreen, L"体");
    }
    if (parts.targets) {
        line(kColorCyan, L"敵");
    }
    if (parts.reach) {
        line(kColorYellow, L"武器の届く範囲");
        line(kEmpty, empty ? L"赤 刃と届く範囲が重ならず当たらない" : L"赤 当たらなかった届く範囲");
    }
    if (parts.blade) {
        line(kColorMagenta, L"刃の通り道");
    }
    if (parts.result) {
        line(kResult, L"最終的な当たり");
    }
    if (parts.attacks) {
        line(kAttack, L"固有技・乱舞");
    }
    if (parts.swing) {
        line(kSwing, L"ブランコ・乗れる円");
        line(kColorWhite, L"白い十字 足元");
    }
}
}

// 当たり判定の枠に使う線のスプライトを最大本数ぶん先に作る
HitboxOverlay::HitboxOverlay(SpriteCommon* spriteCommon) {
    // 線は始点から右へ伸ばして回すので、四角の左端の真ん中を回転の中心にする
    for (auto& line : lines_) {
        line.Initialize(spriteCommon, "Resources/white.png");
        line.SetAnchorPoint({ kZero, kHalf });
    }
}

/** @brief 近接の判定は1フレームで消えるので目で見える間だけ覚えておく */
void HitboxOverlay::RememberMelee(const AABB& reach, const MeleeBladeSweep& sweep, const std::optional<AABB>& result) {
    const auto now = Clock::now();
    while (!hits_.empty() && hits_.front().reach.until <= now) {
        hits_.pop_front();
    }
    hits_.push_back({ { reach, now + kHoldTime }, BladeBounds(sweep, reach), result });
}

/** @brief その種類の攻撃の一番新しい範囲だけを覚えておく */
void HitboxOverlay::RememberAttack(Attack attack, const AABB& range) {
    attacks_[static_cast<unsigned>(attack)] = { range, Clock::now() + kHoldTime };
}

/** @brief 今の体の箱と覚えておいた攻撃の範囲を線で重ねて描く */
void HitboxOverlay::Draw(BattleTestScene& scene) {
    auto& stage = scene.GetStageEditor();
    OverlayLines lines(lines_, scene.camera_->GetViewProjectionMatrix());
    const Player& player = *scene.player_;
    const HitboxViewParts& parts = scene.hitboxParts_;
    if (parts.body) {
        lines.DrawAABB(player.GetCollider().aabb, kColorGreen);
    }
    if (parts.targets) {
        for (const auto& dummy : scene.dummies_) {
            if (dummy.hp > kZero) {
                lines.DrawAABB(scene.DummyBounds(dummy), kColorCyan);
            }
        }
        for (auto* knight : stage.GetKnights()) {
            if (knight->IsAlive()) {
                lines.DrawAABB(combatRanges::EnemyHitBoxAt(knight->GetPosition()), kColorCyan);
            }
        }
    }
    const auto now = Clock::now();
    bool empty = false;
    if (scene.weaponManager_->HasEquippedWeapon() && player.GetActiveMeleeAttack()) {
        const auto reach = combatRanges::MeleeRange(player, player.GetPosition(), *scene.weaponManager_);
        const auto result = combatRanges::NarrowMeleeRangeToBlade(player, *scene.bladeSweep_, reach);
        DrawMelee(lines, parts, reach, BladeBounds(*scene.bladeSweep_, reach), result);
        empty = !result;
    }
    for (const auto& hit : hits_) {
        if (now < hit.reach.until) {
            DrawMelee(lines, parts, hit.reach.range, hit.blade, hit.result);
            empty = empty || !hit.result;
        }
    }
    for (const auto& attack : attacks_) {
        if (parts.attacks && now < attack.until) {
            lines.DrawAABB(attack.range, kAttack);
        }
    }
    if (parts.swing) {
        for (const auto& swing : stage.GetSwingStates()) {
            DrawSwing(lines, swing);
        }
        // ブランコに乗る時に座板へ合わせる足元と同じ点を出す
        const Vector3& body = player.GetPosition();
        lines.DrawCross({ body.x, body.y - SwingGrab::RideHeight(), body.z }, kDefaultCrossSize, kColorWhite);
    }
    if (!scene.pauseMenu_.IsPaused()) {
        DrawLegend(scene.fontRenderer_, parts, empty);
    }
}
}
