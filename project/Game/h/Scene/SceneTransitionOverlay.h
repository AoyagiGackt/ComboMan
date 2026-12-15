/**
 * @file SceneTransitionOverlay.h
 * @brief シーン切り替え時のフェードとロード表示をまとめて管理するクラスを定義するファイル
 */
#pragma once
#include "Fade.h"
#include "FontRenderer.h"
#include "SceneTransitionFlow.h"
#include "SpriteCommon.h"
#include <memory>
namespace engine {
    class DirectXCommon;
}
namespace engine::game {
/** @brief 遷移演出の資源と状態をまとめ、ロード画面を送信してから切り替えを許可する */
class SceneTransitionOverlay {
public:
    /** @brief フェードと読み込み表示を用意する */
    void Initialize(engine::DirectXCommon* graphics);
    /** @brief フェードアウトとフェードインの秒数を指定して遷移を始める */
    void Begin(float fadeOutSeconds, float fadeInSeconds);
    /** @brief フェードを進めシーンを切り替える時ならtrueを返す */
    bool Update();
    /** @brief フェードと読み込み中なら読み込み表示を描画する */
    void Draw();
    /** @brief 読み込み表示に出す進み（0〜1、1なら割合を出さない）を受け取る */
    void SetLoadingProgress(float progress) {
        loadingProgress_ = progress;
    }
    /** @brief シーンの切り替えが済んだのでフェードインを始める */
    void FinishSwitch();
    /** @brief 暗転し始めてから明けるまでの切り替えの途中か */
    bool IsChanging() const {
        return flow_.IsChanging();
    }
    /** @brief 暗転した後に次のシーンを読み込んでいる間か */
    bool IsLoading() const {
        return flow_.IsLoading();
    }
private:
    engine::DirectXCommon* graphics_ = nullptr;
    std::unique_ptr<engine::graphics::SpriteCommon> sprites_;
    engine::graphics::Fade fade_;
    FontRenderer font_;
    SceneTransitionFlow flow_;
    bool presented_ = false;
    float loadingProgress_ = 1.0f; ///< 裏の読み込みの進み
    float fadeInSeconds_ = 0.38f;
};
}
