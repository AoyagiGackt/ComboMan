/**
 * @file BattleTestSceneRenderer.h
 * @brief 訓練シーン固有の描画順序と画面演出を構成するファイル
 */
#pragma once

namespace engine::game {

class BattleTestScene;

/**
 * @brief 訓練シーンの3D描画、HUD、キャプチャ型画面演出を統括する
 *
 * BattleTestSceneから描画パスの責務を分離して更新処理がレンダーターゲットの
 * 遷移順序へ依存しない構造を保つ
 */
class BattleTestSceneRenderer {
public:
    /**
     * @brief 訓練シーンの現在状態を描画する
     * @param scene 描画対象の訓練シーン
     */
    static void Draw(BattleTestScene& scene);

private:
    /** @brief 影のパスの後に訓練場の物と粒を描き順どおりに描く */
    static void DrawWorld(BattleTestScene& scene);
    /** @brief 体力バーと訓練のHUDを描く（一時停止中と非表示の設定の間は描かない） */
    static void DrawHud(BattleTestScene& scene, bool paused);
    /** @brief フィニッシャーの暗転と斬撃線と画面の割れをHUDの手前に重ねる */
    static void DrawFinisher(BattleTestScene& scene, bool drawingToBackBuffer);
};

} // namespace engine::game
