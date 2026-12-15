/**
 * @file PlayerBridge.h
 * @brief ノードグラフから現在のPlayerを操作するための橋渡しシングルトン
 * @note EnemyRegistry/AudioBridgeと同じパターン、Scene::Initialize()がPlayer*を登録する
 */
#pragma once
namespace engine::game {

class Player;

/**
 * @brief ノードグラフから操作するプレイヤーへの参照を管理する
 * @note ノードグラフのノードはシーンを知らないので操作するPlayerをここから引く
 *       シーンが初期化でSetPlayerに自分のPlayerを渡し終了処理でnullptrに戻す、所有はしない
 */
class PlayerBridge {
public:
    /**
     * @brief 唯一のPlayerBridgeインスタンスを取得する（未生成なら生成する）
     * @return PlayerBridgeのインスタンス
     */
    static PlayerBridge* GetInstance();

    /** @brief 現在のシーンのPlayerを登録する（Scene::Initialize()から呼ぶ） */
    void SetPlayer(Player* player) {
        player_ = player;
    }

    /**
     * @brief シーンの終了処理から呼んでそのシーンのPlayerを指していれば登録を外す
     * @param player 消えるシーンのPlayer（別のシーンが登録し直した後なら何もしない）
     * @note 消えたPlayerをノードグラフから読まれると落ちるので終了処理で必ず呼ぶ
     */
    void ReleasePlayer(const Player* player) {
        if (player_ == player) {
            player_ = nullptr;
        }
    }

    /** @brief 登録されていなければnullptr */
    Player* Get() const {
        return player_;
    }

private:
    /** @brief プレイヤーが未接続の橋渡しを作る */
    PlayerBridge() = default;
    PlayerBridge(const PlayerBridge&) = delete;
    PlayerBridge& operator=(const PlayerBridge&) = delete;

    Player* player_ = nullptr;
};

} // namespace engine::game
