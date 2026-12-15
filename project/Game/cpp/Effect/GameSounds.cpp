/**
 * @file GameSounds.cpp
 * @brief 場面ごとの効果音（sounds.json）の読み込みと再生（gameSounds）の実装
 */
#include "GameSounds.h"
#include "EngineContext.h"
#include "AudioBridge.h"
#include "JsonHelper.h"
#include "Logger.h"
#include "Player.h"
#include "TimeManager.h"
#include <unordered_map>
#include <iterator>
#include <string>

namespace engine::game::gameSounds {
namespace {
constexpr const char* kConfigPath = "Resources/Config/sounds.json";
constexpr float kDefaultVolume = 1.0f;

/** @brief 場面1つに割り当てた音 */
struct CueSound {
    std::string path; ///< 鳴らす音のパス（空なら鳴らさない）
    float volume = kDefaultVolume; ///< 音量（0〜1）
};

/** @brief SoundCueの並び順に、sounds.jsonでの項目名 */
constexpr const char* kCueKeys[] = {
    "dodge",
    "swing",
    "finisherBeat",
    "finisherRelease",
    "glassShatter",
    "explosion",
    "rubble",
    "rampageStart",
    "rampageLaunch",
    "rampageSlash",
    "rampageFinish",
};
static_assert(std::size(kCueKeys) == static_cast<size_t>(SoundCue::kCount), "SoundCue と項目名の数をそろえる");

using CueTable = std::unordered_map<std::string, CueSound>;

/** @brief sounds.jsonの項目をすべて名前で引ける形に読む（pathを持つ項目だけ） */
CueTable LoadCues() {
    CueTable cues;
    const nlohmann::json root = JsonHelper::Load(kConfigPath);
    if (!root.is_object()) {
        Logger::LogWarning(std::string("GameSounds: ") + kConfigPath + " が読めません。効果音を鳴らしません");
        return cues;
    }
    for (const auto& [key, entry] : root.items()) {
        if (!entry.is_object()) {
            continue;
        }
        cues[key] = { entry.value("path", std::string()), entry.value("volume", kDefaultVolume) };
    }
    return cues;
}

/** @brief 読み込み済みの割り当て（初回と保存時に読む） */
CueTable& Cues() {
    static CueTable sCues = LoadCues();
    return sCues;
}

/** @brief 名前の音のパスが書いてあれば鳴らす（鳴らしたらtrue） */
bool PlayKey(const std::string& key) {
    const auto it = Cues().find(key);
    if (it == Cues().end() || it->second.path.empty()) {
        return false;
    }
    AudioBridge::GetInstance()->PlaySE(it->second.path, it->second.volume);
    return true;
}
} // namespace

/** @brief 効果音の割り当てを読み直す */
void Reload() {
    Cues() = LoadCues();
}

/** @brief sounds.jsonに書いた音を全部読み込んでおく（ステージの読み込み中に呼ぶ、読み込み済みの音は読み直さない） */
void PreloadAll() {
    for (const auto& [key, cue] : Cues()) {
        if (!cue.path.empty() && !AudioBridge::GetInstance()->Preload(cue.path)) {
            Logger::LogWarning("GameSounds: 先読みできませんでした: " + key + " " + cue.path);
        }
    }
}

/** @brief sounds.jsonに書いた音のパスを全部返す（空の物は除く） */
std::vector<std::string> CollectPaths() {
    std::vector<std::string> paths;
    for (const auto& [key, cue] : Cues()) {
        if (!cue.path.empty()) {
            paths.push_back(cue.path);
        }
    }
    return paths;
}

/** @brief 場面に割り当てた効果音を鳴らす（パスが空なら何もしない） */
void Play(SoundCue cue) {
    const size_t index = static_cast<size_t>(cue);
    if (index < std::size(kCueKeys)) {
        PlayKey(kCueKeys[index]);
    }
}

/** @brief sounds.jsonの 名前_styleの音を鳴らす（無いか空なら 名前 の音） */
void PlayStyled(const std::string& name, const std::string& style) {
    if (!style.empty() && PlayKey(name + "_" + style)) {
        return;
    }
    PlayKey(name);
}

/** @brief プレイヤーのこのフレームの行動（回避・攻撃の振り）に合わせて鳴らす */
void PlayPlayerActions(const Player& player) {
    // 止まっている間は行動の印が前のフレームのまま残っているので鳴らさない
    if (engine::Services().time->IsHitStopped()) {
        return;
    }
    if (player.JustDodged()) {
        Play(SoundCue::kDodge);
    }
    if (player.JustStartedSwing()) {
        Play(SoundCue::kSwing);
    }
    // 覚醒乱舞: 始め・打ち上げ・連撃・締めで鳴らし分ける（最後の一撃は連撃の音の代わりに締めの音）
    if (player.JustStartedRampage()) {
        Play(SoundCue::kRampageStart);
    }
    if (player.JustLaunched()) {
        Play(SoundCue::kRampageLaunch);
    }
    if (player.JustRampageFinish()) {
        Play(SoundCue::kRampageFinish);
    } else if (player.JustRampageHit()) {
        Play(SoundCue::kRampageSlash);
    }
}

} // namespace engine::game::gameSounds
