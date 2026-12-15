/**
 * @file BattleTestSceneRenderer.cpp
 * @brief 訓練シーンの3D描画と画面演出を順序付けて実行する
 */
#include "BattleTestSceneRenderer.h"
#include "HitEffectLibrary.h"
#include "HitboxOverlay.h"

#include "BattleTestScene.h"
#include "SceneShared.h"
#include "GameConstants.h"
#include "GrayscaleEffect.h"
#include "HsvFilter.h"
#include "PipelineStateGuard.h"
#include "SlashMark.h"
#include "StageEditor.h"

using namespace engine::graphics;

namespace engine::game {
namespace {
/** @brief 操作パネルの見本の図形を置く、プレイヤーから見た位置（少し上の奥、体と重ならない所） */
constexpr Vector3 kPrimitivePreviewOffset = { 0.0f, 2.0f, 3.0f };
} // namespace

/** @brief 影のパスの後に訓練場の物と粒を描き順どおりに描く */
void BattleTestSceneRenderer::DrawWorld(BattleTestScene& scene) {
    ID3D12GraphicsCommandList* commandList = scene.dxCommon_->GetCommandList();
    scene.SetupMainRenderTarget();
    scene.modelCommon_->CommonDrawSettings();
    scene.objectCommon_->SetDefaultLight(commandList);
    scene.shadowManager_->SetShadowMap(commandList, scene.srvManager_);
    scene.skydome_->Draw();

    // 3D: ポータル・ダミー（斬られた物は破片の側で描く）・弾・プレイヤー・破片
    scene.warpPortal_.Draw();
    for (auto& dummy : scene.dummies_) {
        if (!dummy.sliced) {
            dummy.object->Draw();
        }
    }
    scene.bulletPool_.Draw();
    scene.player_->Draw();
    scene.dummySlice_.Draw();
    // カメラが動き終わった後の行列で書くため更新も描く直前に行う
    scene.primitivePreview_.Update(scene.player_->GetPosition() + kPrimitivePreviewOffset);
    scene.primitivePreview_.Draw();
    // パーティクル・刃の光・軌跡・配置物
    scene.pm_->Update(scene.camera_.get());
    scene.pm_->Draw(scene.camera_.get());
    scene.bladeFlash_.Draw();
    scene.comboFeel_.DrawTrail();
    scene.GetStageEditor().DrawObjects();
}

/** @brief 体力バーと訓練のHUDを描く（一時停止中と非表示の設定の間は描かない） */
void BattleTestSceneRenderer::DrawHud(BattleTestScene& scene, bool paused) {
    scene.spriteCommon_->CommonDrawSettings();
    if (scene.showHud_ && !paused) {
        for (auto& dummy : scene.dummies_) {
            if (dummy.hp > 0.0f) {
                dummy.hpBarBg->Draw();
                dummy.hpBarFg->Draw();
            }
        }
        scene.styleMeter_.DrawHud();
        scene.DrawWeaponSlotHud();
        scene.comboTrial_.Draw();
    }
}

/** @brief フィニッシャーの暗転と斬撃線と画面の割れをHUDの手前に重ねる */
void BattleTestSceneRenderer::DrawFinisher(BattleTestScene& scene, bool drawingToBackBuffer) {
    // フィニッシャーの暗転と凍結画面をHUDより手前へ合成する
    const bool captureFrame = scene.finisherShatter_.IsActive() && scene.finisherShatter_.NeedCapture();
    if (scene.finisherActive_ || captureFrame) {
        constexpr Vector3 kFinisherOverlayTint = { 0.0f, 0.0f, 0.05f };
        scene.finisherOverlay_->SetColor({ kFinisherOverlayTint.x, kFinisherOverlayTint.y, kFinisherOverlayTint.z,
            HitEffectLibrary::GetInstance()->SceneParticles().finisherOverlayAlpha });
        scene.finisherOverlay_->Update();
        scene.finisherOverlay_->Draw();
    }
    // 斬撃線を重ねてから凍結画面の割れ演出を合成する
    SlashMark::GetInstance()->Draw();
    if (scene.finisherShatter_.IsActive() && drawingToBackBuffer) {
        if (scene.finisherShatter_.NeedCapture()) {
            scene.finisherShatter_.CaptureFrame();
        }
        PipelineStateGuard restoreTarget([&scene] {
            scene.SetupMainRenderTarget();
            scene.spriteCommon_->CommonDrawSettings();
        });
        scene.finisherShatter_.Apply();
    }
}

/** @brief 訓練シーンの現在状態を描画する */
void BattleTestSceneRenderer::Draw(BattleTestScene& scene) {
    // キャプチャ済みのガラス割れ演出中は固定背景と破片だけを描画する
    if (scene.glassShatter_.IsActive() && !scene.glassShatter_.NeedCapture()) {
        scene.spriteCommon_->CommonDrawSettings();
        scene.glassShatterBgSprite_->SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });
        scene.glassShatterBgSprite_->Update();
        scene.glassShatterBgSprite_->Draw();
        scene.glassShatter_.Apply();
        return;
    }

    // 合成系の演出はバックバッファへ直接描いている時だけ行う（オフスクリーン描画中はポストエフェクト側が合成する）
    const bool drawingToBackBuffer = scene.GetActiveRTVHandle().ptr == scene.dxCommon_->GetCurrentBackBufferHandle().ptr;

    // 影パスを完了してからメイン描画先と3D共通状態を設定する
    scene.shadowManager_->RunShadowPass(scene.dxCommon_->GetCommandList(), scene.modelCommon_.get());
    DrawWorld(scene);

    // トーンマップ・空間のゆがみ・締めの放射ブラーを、post_process.jsonの順にUIより先に掛ける
    // （画面を写し取って掛けるので、バックバッファへ直接描いている時だけ、1つ掛けるごとに描画先を戻す）
    if (drawingToBackBuffer) {
        scene.postProcess_.Execute([&scene] {
            scene.SetupMainRenderTarget();
        });
    }

    // 画面座標で管理する訓練HUDをまとめて描画する
    const bool paused = scene.pauseMenu_.IsPaused();
    DrawHud(scene, paused);

    DrawFinisher(scene, drawingToBackBuffer);

    if (scene.showColliders_) {
        scene.spriteCommon_->CommonDrawSettings();
        scene.hitboxOverlay_->Draw(scene);
    }

    // 一時停止中はHUDを隠してポーズメニューだけを見せる
    if (paused) {
        scene.pauseMenu_.Draw(scene.input_);
        scene.fontRenderer_.Draw();
        scene.pauseMenu_.DrawCommandPreview({ scene.dxCommon_, scene.modelCommon_.get(), scene.objectCommon_.get(),
            scene.shadowManager_.get(), scene.srvManager_, scene.GetActiveRTVHandle() });
        scene.spriteCommon_->CommonDrawSettings();
    } else if (scene.showHud_ || scene.showColliders_) {
        if (scene.showHud_) {
            scene.GetStageEditor().DrawUIText(scene.fontRenderer_);
        }
        scene.fontRenderer_.Draw();
    }

    // バックバッファが描画先の場合だけ最終画面をガラス割れ演出へ取り込む
    if (scene.glassShatter_.IsActive() && drawingToBackBuffer) {
        if (scene.glassShatter_.NeedCapture()) {
            scene.glassShatter_.CaptureFrame();
        }
        scene.glassShatter_.Apply();
    }
}

/** @brief 有効なポストエフェクトに応じたオフスクリーンRTV（未使用時はバックバッファ）を返す */
D3D12_CPU_DESCRIPTOR_HANDLE BattleTestScene::GetActiveRTVHandle() const {
    return sceneShared::GetActiveRTVHandle(dxCommon_, { imageFilter_, grayscaleEffect_, hsvFilter_ });
}

/** @brief メイン描画先（GetActiveRTVHandle）とビューポート/シザーを設定する */
void BattleTestScene::SetupMainRenderTarget() {
    sceneShared::SetupMainRenderTarget(dxCommon_, { imageFilter_, grayscaleEffect_, hsvFilter_ });
}


/** @brief ガラス割れ演出を手動テストとして開始する */
void BattleTestScene::TriggerGlassShatterTest() {
    if (glassShatter_.IsActive()) {
        return;
    }
    glassShatter_.Start();
}

} // namespace engine::game
