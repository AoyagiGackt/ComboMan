/**
 * @file ScenePreloader.h
 * @brief 次の画面で読む素材を画面が切り替わる前に裏で読んでおくクラスを定義するファイル
 */
#pragma once
#include "BackgroundLoader.h"
#include <map>
#include <set>
#include <string>

namespace engine::game {

/**
 * @brief 画面ごとに読む素材を覚え次に同じ画面へ移る時は先に裏で読む
 * @note 画面の初期化は決まったスレッドでしか動かせないので時間のかかる展開だけを先に済ませる
 */
class ScenePreloader {
public:
    /** @brief 次の画面の素材を裏で読み始める */
    void Begin(const std::string& sceneName);
    /** @brief 裏の読み込みが終わったか */
    bool IsFinished() const {
        return loader_.IsFinished();
    }
    /** @brief 裏の読み込みの進み（0〜1） */
    float Progress() const {
        return loader_.Progress();
    }
    /** @brief 画面の初期化の直前に呼び読む素材の記録を始める */
    void BeginSceneInit(const std::string& sceneName);
    /** @brief 画面の初期化の直後に呼び記録した素材を次回のために保存する */
    void EndSceneInit();
    /** @brief 裏の読み込みをやめて後片付けする */
    void Stop();

private:
    /** @brief 覚えている一覧をファイルから読む（1回だけ） */
    void LoadListsOnce();
    /** @brief 一覧をファイルへ書き出す */
    void SaveLists() const;

    engine::BackgroundLoader loader_; ///< 裏で読むスレッド
    std::map<std::string, std::set<std::string>> lists_; ///< 画面ごとに読んだ素材のキー
    std::string recordingKey_; ///< 記録している画面の鍵（記録していなければ空）
    bool isListLoaded_ = false; ///< 一覧を読み終えているか
};

} // namespace engine::game
