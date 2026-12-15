/**
 * @file ScenePreloader.cpp
 * @brief 次の画面の素材の先読み（ScenePreloader）の実装
 */
#include "ScenePreloader.h"
#include "AssetPack.h"
#include "AudioBridge.h"
#include "EngineContext.h"
#include "GameSounds.h"
#include "JsonHelper.h"
#include "RunData.h"
#include "SmokeTestRunner.h"
#include <filesystem>
#include <utility>
#include <vector>

namespace engine::game {
namespace {
/** @brief 本編の画面の名前（効果音を全部読む） */
constexpr const char* kPlayScene = "GAMEPLAY";
/** @brief ステージを選ぶ画面の名前 */
constexpr const char* kMapScene = "MAP";

/** @brief 一覧を引く鍵を作る（ステージごとに読む物が違う画面は番号も付ける） */
std::string MakeListKey(const std::string& sceneName) {
    if (sceneName != kPlayScene && sceneName != kMapScene) {
        return sceneName;
    }
    return sceneName + ":" + std::to_string(RunData::GetInstance()->GetPlayFloor());
}

/** @brief 先読みしてよいか（自動テストは同じ操作を同じフレームで再現するので、待ち時間の変わる先読みをしない） */
bool CanPreload() {
    return !engine::SmokeTestRunner::IsActive();
}
} // namespace

/** @brief 次の画面の素材を裏で読み始める */
void ScenePreloader::Begin(const std::string& sceneName) {
    if (!CanPreload()) {
        return;
    }
    std::vector<engine::BackgroundLoader::Job> jobs;
    engine::AssetPack* pack = engine::Services().assetPack;
    if (pack->GetMode() == engine::AssetPack::Mode::kUse) {
        LoadListsOnce();
        for (const std::string& key : lists_[MakeListKey(sceneName)]) {
            if (pack->IsWorthPreloading(key)) {
                jobs.push_back([pack, key] { pack->Preload(key); });
            }
        }
    }
    if (sceneName == kPlayScene) {
        for (std::string& path : gameSounds::CollectPaths()) {
            jobs.push_back([path = std::move(path)] { AudioBridge::GetInstance()->Preload(path); });
        }
    }
    loader_.Begin(std::move(jobs));
}

/** @brief 画面の初期化の直前に呼び読む素材の記録を始める */
void ScenePreloader::BeginSceneInit(const std::string& sceneName) {
    engine::AssetPack* pack = engine::Services().assetPack;
    if (!CanPreload() || pack->GetMode() != engine::AssetPack::Mode::kUse) {
        return;
    }
    recordingKey_ = MakeListKey(sceneName);
    pack->BeginReadLog();
}

/** @brief 画面の初期化の直後に呼び記録した素材を次回のために保存する */
void ScenePreloader::EndSceneInit() {
    loader_.Stop();
    if (recordingKey_.empty()) {
        return;
    }
    engine::AssetPack* pack = engine::Services().assetPack;
    pack->DropPreloaded();
    LoadListsOnce();
    std::set<std::string>& list = lists_[std::exchange(recordingKey_, {})];
    const size_t before = list.size();
    for (std::string& key : pack->TakeReadLog()) {
        list.insert(std::move(key));
    }
    // 前に開いた時と同じ物しか読んでいなければ書き直さない
    if (list.size() != before) {
        SaveLists();
    }
}

/** @brief 裏の読み込みをやめて後片付けする */
void ScenePreloader::Stop() {
    loader_.Stop();
    engine::Services().assetPack->DropPreloaded();
}

/** @brief 覚えている一覧をファイルから読む（1回だけ） */
void ScenePreloader::LoadListsOnce() {
    if (std::exchange(isListLoaded_, true)) {
        return;
    }
    const char* path = engine::AssetPack::kPreloadListPath;
    std::error_code error;
    if (!std::filesystem::exists(path, error) && !engine::Services().assetPack->Contains(std::string("raw:") + path)) {
        return; // 初めて遊ぶ時は一覧がまだ無い
    }
    const nlohmann::json root = engine::JsonHelper::Load(path);
    if (!root.is_object()) {
        return;
    }
    for (auto it = root.begin(); it != root.end(); ++it) {
        if (!it.value().is_array()) {
            continue;
        }
        for (const auto& key : it.value()) {
            if (key.is_string()) {
                lists_[it.key()].insert(key.get<std::string>());
            }
        }
    }
}

/** @brief 一覧をファイルへ書き出す */
void ScenePreloader::SaveLists() const {
    nlohmann::json root = nlohmann::json::object();
    for (const auto& [key, list] : lists_) {
        if (!list.empty()) {
            root[key] = list;
        }
    }
    engine::JsonHelper::Save(engine::AssetPack::kPreloadListPath, root);
}

} // namespace engine::game
