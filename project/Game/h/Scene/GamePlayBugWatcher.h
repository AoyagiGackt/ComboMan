/**
 * @file GamePlayBugWatcher.h
 * @brief 自動テストプレイの間だけ、遊んでいる様子から不具合を探してSmokeTestRunnerへ知らせる監視を定義するファイル
 */
#pragma once
#include "Collision.h"
#include "GamePlaySceneTypes.h"
#include "Vector3.h"
#include <string>
#include <vector>

namespace engine::graphics {
class Camera;
}

namespace engine::game {

class AllyBoss;
class EnemyEntity;
class Player;
class StageEditor;
namespace stageEditor {
struct CombatEnemyRef;
}

/**
 * @brief 監視が1回調べるのに使う、シーンの今の様子（すべて借りもの）
 */
struct BugWatchContext {
    const Player* player = nullptr; ///< プレイヤー
    const EnemyEntity* boss = nullptr; ///< ステージボス（いなければnullptr）
    const AllyBoss* ally = nullptr; ///< 味方のボス
    const StageEditor* editor = nullptr; ///< 地形・敵・扉の条件を持つエディタ
    bool executionActive = false; ///< ボスへのとどめの演出の最中か
    bool finalBossMode = false; ///< ラスボス戦の最中か
    const engine::graphics::Camera* camera = nullptr; ///< 画面の外に出ていないかを調べるカメラ（無ければ調べない）
    bool weaponChoiceOpen = false; ///< 武器を選ぶ画面（入れ替え・合体の主軸、とどめの前も含む）でゲームを止めているか
};

/**
 * @brief 自動テストプレイの監視
 * @note 見つけても止めずに記録だけする、一瞬だけの様子（吹き飛んで壁をかすめた等）は数えず、続いた時だけ知らせる
 *       自動テストプレイでない時は何もしない
 */
class GamePlayBugWatcher {
public:
    /**
     * @brief 決めた間隔ごとに、プレイヤー・武器・味方・敵・扉の条件を調べる（毎フレーム呼ぶ）
     * @param context シーンの今の様子
     */
    void Run(const BugWatchContext& context);
    /**
     * @brief 床抜けを直前の様子と一緒に知らせる（自動テストプレイの時だけ）
     * @param position 落ちていた位置
     * @param lastSafeGround 最後に立っていた床
     */
    void ReportPlayerFall(const Vector3& position, const Vector3& lastSafeGround) const;
    /** @brief 最初の押し戻しで配置の重なりが消える前に調べる */
    void CheckPlacementOnLoad(const StageEditor& editor) const;
    /** @brief ステージを読み直した時に、前のステージの様子を忘れる */
    void ResetForLevel();

private:
    /** @brief プレイヤーの今の様子を直前の記録に足す */
    void RecordPlayerTrail(const BugWatchContext& context, const Vector3& position);
    /** @brief 直前の様子の記録を報告に添える1行の文にする */
    std::string FormatPlayerTrail() const;
    /** @brief 前に調べた時から今までに壁や閉じた扉をすり抜けていないか調べる（前の位置を覚え直す前に呼ぶ） */
    void CheckWallPassThrough(const BugWatchContext& context, const Vector3& position);
    /** @brief 先へ進む操作を続けているのに右へ進めなくなっていないか調べる */
    void CheckProgress(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed);
    /** @brief プレイヤーの位置・体力・先へ進めるかを調べる */
    void CheckPlayer(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed);
    /** @brief 武器の持ち方に不具合が無いか調べる */
    void CheckWeapons();
    /** @brief 味方のボスに不具合が無いか調べる（離れすぎたまま・落ちたまま・体力が範囲の外） */
    void CheckAlly(const BugWatchContext& context, float elapsed);
    /** @brief 生きている敵が届かない所にいないか・生き返っていないかを調べる */
    void CheckEnemies(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed);
    /** @brief ボス以外の生きている敵が、置いてある爆弾にめり込んだままでないか調べる */
    void CheckEnemiesInBombs(const BugWatchContext& context, float elapsed);
    /** @brief 敵グループの全滅を待つ条件（扉など）が、倒し切ったのに成立しない所を探す */
    void CheckEnemyGroupConditions(const BugWatchContext& context, const AABB& stageBounds, bool hasBounds, const std::vector<AABB>& terrain, float elapsed);

    /** @brief 見た目の不具合を探す（武器が手から浮く・地形にめり込む・見た目と当たりのずれ・画面の外） */
    void CheckVisuals(const BugWatchContext& context, const std::vector<AABB>& terrain, float elapsed);
    /** @brief 敵1体の見た目（体・手に持った武器・落とした武器）に不具合が無いか調べる */
    void CheckEnemyVisual(const stageEditor::CombatEnemyRef& ref, const std::vector<AABB>& terrain, float elapsed);
    /** @brief プレイヤーが投げた武器が地形の中に入っていないか調べる */
    void CheckThrownWeapons(const BugWatchContext& context, const std::vector<AABB>& terrain, float elapsed);
    /** @brief プレイヤーが画面の外へ出たままになっていないか調べる */
    void CheckPlayerOnScreen(const BugWatchContext& context, float elapsed);

    /** @brief 新しく足した仕組みの残りもの（演出の姿勢・きりもみ・空中の攻撃の着地待ち・選ぶ画面・効果音の素材）を調べる */
    void CheckRecentFeatures(const BugWatchContext& context, float elapsed);
    /** @brief プレイヤーの姿勢に演出や技の残りものが無いか調べる */
    void CheckPlayerPoseLeftovers(const BugWatchContext& context, float elapsed);
    /** @brief sounds.jsonの効果音・enemy_bodies.jsonの体の素材とアニメの名前・fonts.jsonのフォントがそろっているか、最初に1回だけ調べる */
    void CheckAssetFilesOnce();
    /** @brief 素材の点検を済ませたか、監視はステージごとに作り直されるのでアプリ全体で1つ持つ */
    static inline bool sAssetFilesChecked = false;
    /** @brief sounds.jsonに書いた効果音の素材がそろっているか調べる */
    void CheckSoundFiles();
    /** @brief enemy_bodies.jsonに書いたモデル・画像・形のファイルと、アニメの名前がそろっているか調べる */
    void CheckEnemyBodyFiles();
    /** @brief fonts.jsonに書いたフォントのファイルがあり、アプリに登録できるか調べる */
    void CheckFontFiles();
    /** @brief 異常な状態がthreshold秒続いたか（相手ごとにkeyで数える） */
    bool Sustained(const std::string& key, bool active, float elapsed, float threshold);

    int combatFrames_ {}; ///< 戦闘を止めた時間を異常の継続時間に加えないために使う
    int choiceFrames_ {}; ///< 監視の合間に選択画面を閉じた場合も待ち時間を区切るために使う
    std::vector<std::pair<std::string, float>> previousSuspectSeconds_; ///< 同じ相手の異常が連続した時だけ時間を引き継ぐために使う
    gamePlayScene::BugWatchState state_; ///< フレームをまたいで覚えておく様子
};

} // namespace engine::game
