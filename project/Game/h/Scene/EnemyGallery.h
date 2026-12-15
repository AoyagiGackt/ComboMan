/**
 * @file EnemyGallery.h
 * @brief トレーニングの奥にある敵の見本のエリア（ポータルの行き来・敵の名前・ボスの技の動きの見本、調整値はResources/Config/enemy_gallery.json）
 */
#pragma once
#include "BossMotion.h"
#include "CollisionConfig.h"
#include "GamePlaySceneTypes.h"
#include "WarpCrystalPortal.h"
#include <cstdint>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace engine {
class Audio;
class Input;
}

namespace engine::graphics {
class Camera;
class ParticleManager;
class Model;
class ModelCommon;
class Object3d;
}

namespace engine::game {
class EnemyEntity;
class FontRenderer;
class Player;
class StageEditor;
struct MonsterTraitData;

/**
 * @brief トレーニングと敵の見本のエリアを行き来させ、見本の敵に名前を出してボスには技の動きを順に演じさせる
 * @note 敵そのものはトレーニングのレベル（training.jsonのgallery_で始まる配置物）に置き、ふだんの敵と同じくステージエディタが動かす、
 *       トレーニングでは敵の攻撃もプレイヤーの攻撃も当たらないので、近づくと本編と同じ動きで寄ってきて空振りする
 *       ボスは本編では戦いの進行役が技を選ぶので、ここでは技を決まった順に流して動きだけを見せる
 */
class EnemyGallery {
public:
    /** @brief エリアの入口と出口のポータルを、トレーニングのポータルの並びへ足す（光り方はトレーニングのポータルと同じになる） */
    void Initialize(engine::graphics::ModelCommon* modelCommon, std::vector<WarpCrystalPortal>& portals);

    /**
     * @brief ポータルでの行き来と、ボスの技の動きを1フレーム進める（ステージエディタが敵を動かす前に呼ぶ）
     * @param player 行き来させるプレイヤー
     * @param input  決めるボタンを読む
     * @param audio  行き来した時の音
     * @param stage  見本の敵を探すステージ
     * @param particles 本編と同じ演出を出す粒の管理
     * @param dt     経過秒数
     */
    void Update(Player& player, engine::Input* input, engine::Audio* audio, StageEditor& stage,
        engine::graphics::ParticleManager* particles, float dt);

    /** @brief プレイヤーのいる側（トレーニングか見本のエリア）の地形だけを返す（カメラがもう片方の何も無い所まで映さないように） */
    std::vector<AABB> AreaSolids(const std::vector<AABB>& solids, float playerX) const;

    /** @brief 画面に映っている見本の敵の名前と、近くにいるポータルの案内を積む */
    void QueueText(FontRenderer& font, const engine::graphics::Camera& camera, const engine::Input& input, StageEditor& stage, float playerX) const;

private:
    /** @brief ボス1体ぶんの、技を順に演じている様子 */
    struct BossDemo {
        BossMotionPlayer motion; ///< 技の動きの再生役
        std::vector<std::string> moves; ///< 演じる技の並び（構え・ふだんの技・咆哮・ひるみ）
        size_t moveIndex = 0; ///< 今演じている技
        BossMotionStage stage = BossMotionStage::kAction; ///< 今の区切り
        float timer = 0.0f; ///< 今の区切りの経過秒数
    };

    /** @brief 決めるボタンでポータルを通す */
    void UpdatePortals(Player& player, engine::Input* input, engine::Audio* audio);
    /** @brief ふつうの敵とモンスターに、本編と同じ予告・攻撃・着地の演出と、モンスターの個性の動き（跳ねる・急降下など）をさせる */
    void UpdateEnemies(const Player& player, StageEditor& stage, engine::graphics::ParticleManager* particles, float dt);
    /** @brief 個性の動きの身構えを進める（時間が来たら演出を出し急降下だけ次の段階へ移す） */
    void UpdateTraitTelegraph(EnemyEntity& enemy, gamePlayScene::MonsterTraitState& state, const MonsterTraitData& data, const Vector3& playerPos,
        engine::graphics::ParticleManager* particles, float dt);
    /** @brief モンスター1体の個性の動きを進める（待つ、身構える、動く、当たりは出さない） */
    void UpdateTrait(EnemyEntity& enemy, gamePlayScene::MonsterTraitState& state, const MonsterTraitData& data, const Vector3& playerPos,
        engine::graphics::ParticleManager* particles, float dt);
    /** @brief ボスの技を1フレーム進めて体へ掛ける */
    void UpdateBosses(const Player& player, StageEditor& stage, float dt);
    /** @brief 区切りの長さ（その技に動きが無い区切りは0で飛ばす） */
    float StageSeconds(const std::string& boss, const std::string& move, BossMotionStage stage) const;
    /** @brief 区切りを1つ進め、技の終わりなら次の技へ移る */
    void AdvanceStage(const std::string& boss, BossDemo& demo) const;
    /** @brief 技の名前を画面に出す名前へ直す（表に無ければそのまま） */
    std::wstring MoveLabel(const std::string& move) const;

    std::map<uint64_t, BossDemo> bossDemos_; ///< 見本のボスごとの様子（敵の識別番号ごと）
    std::map<uint64_t, gamePlayScene::MonsterTraitState> traits_; ///< モンスターごとの個性の動きの様子（敵の識別番号ごと）
    std::mt19937 rng_ { std::random_device {}() }; ///< 演出のばらつき
};

} // namespace engine::game
