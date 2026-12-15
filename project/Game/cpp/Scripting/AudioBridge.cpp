/**
 * @file AudioBridge.cpp
 * @brief ノードグラフからSE・BGMを鳴らすための橋渡し（AudioBridge）の実装
 */
#include "AudioBridge.h"
#include "Logger.h"
#include <utility>

namespace engine::game {
/** @brief 唯一のAudioBridgeインスタンスを取得する（未生成なら生成する） */
AudioBridge* AudioBridge::GetInstance() {
    static AudioBridge sInstance;
    return &sInstance;
}

/** @brief pathのSoundDataをキャッシュから探す無ければAudio::LoadAudio()で読み込んでキャッシュする */
const SoundData* AudioBridge::LoadOrGet(const std::string& path) {
    {
        const std::scoped_lock lock(cacheMutex_);
        if (const auto it = cache_.find(path); it != cache_.end()) {
            return &it->second;
        }
    }
    if (!audio_) {
        return nullptr;
    }
    // 読み込みは時間がかかるので鍵を外して行い、先に別のスレッドが入れていればそちらを使う
    engine::SoundData loaded = audio_->LoadAudio(path);
    const std::scoped_lock lock(cacheMutex_);
    return &cache_.try_emplace(path, std::move(loaded)).first->second;
}

/** @brief SEを再生する（未ロードなら初回のみファイルを読み込みキャッシュする） */
void AudioBridge::PlaySE(const std::string& path, float volume) {
    if (!audio_) {
        Logger::LogError("[Graph] PlaySE: Audio未登録（AudioBridge::SetAudio()を呼んだシーンで実行してください）");
        return;
    }
    const SoundData* data = LoadOrGet(path);
    if (!data) {
        Logger::LogError("[Graph] PlaySE: 読み込み失敗: " + path);
        return;
    }
    audio_->PlaySE(*data, volume);
}

/** @brief BGMを再生する（前のBGMは自動停止） */
void AudioBridge::PlayBGM(const std::string& path, bool loop) {
    if (!audio_) {
        Logger::LogError("[Graph] PlayBGM: Audio未登録（AudioBridge::SetAudio()を呼んだシーンで実行してください）");
        return;
    }
    const SoundData* data = LoadOrGet(path);
    if (!data) {
        Logger::LogError("[Graph] PlayBGM: 読み込み失敗: " + path);
        return;
    }
    audio_->PlayBGM(*data, loop);
}

/** @brief BGMを停止する */
void AudioBridge::StopBGM() {
    if (audio_) {
        audio_->StopBGM();
    }
}

} // namespace engine::game
