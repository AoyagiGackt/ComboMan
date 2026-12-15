/**
 * @file SceneTransitionFlow.h
 * @brief シーン切り替えの進行状態を管理するクラスを定義するファイル
 */
#pragma once
namespace engine::game {
/** @brief 描画基盤に依存しない遷移状態、ロード表示を送信するまで切り替えを許さない */
class SceneTransitionFlow {
public:
    /** @brief 画面切り替えの進行役が呼び出し元に頼む次の仕事 */
    enum class Action { kNone, kShowLoading, kCommitSwitch };
    SceneTransitionFlow();
    /** @brief 切り替え中でなければフェードアウトを始める */
    void Begin();
    /** @brief 今の状態を1フレーム進め呼び出し側が行う処理を返す */
    Action Update(bool fadeFinished, bool loadingPresented);
    /** @brief シーンの切り替えが済んだらフェードインへ移る */
    void FinishSwitch();
    /** @brief 遷移を止めて待機へ戻す */
    void Reset();
    /** @brief シーンを切り替え中かを返す */
    bool IsChanging() const;
    /** @brief 読み込み中かを返す */
    bool IsLoading() const;
private:
    class State;
    class Idle;
    class FadingOut;
    class Loading;
    class FadingIn;
    /** @brief 現在状態を終了して次状態を開始する */
    void ChangeState(const State& next);
    const State* state_;
};
}
