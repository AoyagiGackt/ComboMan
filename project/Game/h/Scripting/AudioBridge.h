/**
 * @file AudioBridge.h
 * @brief ノードグラフからAudioを鳴らすための橋渡しシングルトン
 * @note GraphRuntimeはSceneへのポインタを持たないため、EnemyRegistryと同じパターンで
 * Scene::Initialize()が現在のAudio*を登録してノード実行側はここ経由で呼び出す
 */
#pragma once
#include "Audio.h"
#include <map>
#include <mutex>
#include <string>
namespace engine::game {

/**
 * @brief ノードグラフからSE/BGMを再生するための橋渡しシングルトン
 * @details 現在のシーンのAudio*を経由してPlaySE/PlayBGMを実行して読み込んだSoundDataはpathをキーにキャッシュする
 */
class AudioBridge {
public:
    /**
     * @brief 唯一のAudioBridgeインスタンスを取得する（未生成なら生成する）
     * @return AudioBridgeのインスタンス
     */
    static AudioBridge* GetInstance();

    /** @brief 現在のシーンのAudioを登録する（Scene::Initialize()から呼ぶ） */
    void SetAudio(engine::Audio* audio) {
        audio_ = audio;
    }

    /** @brief SEを再生する（未ロードなら初回のみファイルを読み込みキャッシュする） */
    void PlaySE(const std::string& path, float volume);

    /** @brief 鳴らす前に読み込んでおく（初めて鳴らした時に読み込みで止まらないように、読めたらtrue） */
    bool Preload(const std::string& path) {
        return LoadOrGet(path) != nullptr;
    }

    /** @brief BGMを再生する（前のBGMは自動停止） */
    void PlayBGM(const std::string& path, bool loop);

    /** @brief BGMを停止する */
    void StopBGM();

private:
    /** @brief 音声再生先が未接続の橋渡しを作る */
    AudioBridge() = default;
    AudioBridge(const AudioBridge&) = delete;
    AudioBridge& operator=(const AudioBridge&) = delete;

    /** @brief pathのSoundDataをキャッシュから探す無ければAudio::LoadAudio()で読み込んでキャッシュする */
    const engine::SoundData* LoadOrGet(const std::string& path);

    engine::Audio* audio_ = nullptr;
    std::mutex cacheMutex_; ///< 先読みのスレッドと同時に触るので守る
    std::map<std::string, engine::SoundData> cache_;
};

} // namespace engine::game
