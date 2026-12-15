/**
 * @file EnemyBodyTuning.h
 * @brief 人型の敵の体（モデル・貼る画像・大きさ・アニメ）を、持っている武器とステージのボスかどうかで選ぶ表（Resources/Config/enemy_bodies.json）
 */
#pragma once
#include "Animation.h"
#include "Skeleton.h"
#include "Weapon.h"
#include <map>
#include <string>

namespace engine::graphics {
class ModelCommon;
}

namespace engine::game {

/** @brief 人型の敵の体1つぶん（モデルとアニメ） */
struct EnemyBodyDef {
    std::string id; ///< 表の中の名前
    std::string directory; ///< モデルのフォルダ
    std::string file; ///< モデルのファイル名（.gltf）
    std::string texture; ///< 貼る画像
    std::string shape; ///< 休みの姿勢の形（.obj、斬った時の破片に使う）
    float scale = 1.0f; ///< 騎士の模型を1とした大きさの倍率
    float weaponScale = 1.0f; ///< 手に持たせる武器の大きさの倍率（体の模型ごとに手の大きさが違うので、体に対して小さく見える時に上げる）
    bool knightMotions = false; ///< ボスの技の動きのアニメの名前を、そのまま騎士の名前で探すか（falseならmotionAnimationsで読み替える）
    std::string idle; ///< 待機のアニメ
    std::string run; ///< 走りのアニメ
    std::string attack; ///< 攻撃のアニメ
    /** @brief モデルのパス（フォルダ／ファイル名） */
    std::string ModelPath() const {
        return directory + "/" + file;
    }
};

namespace enemyBody {

/**
 * @brief 武器とボスかどうかから使う体を選ぶ（表に無ければ騎士の模型）
 * @param weapon 持っている武器
 * @param stageBoss ステージのボスか（ボスはbossの欄を使う）
 */
const EnemyBodyDef& Choose(WeaponType weapon, bool stageBoss);

/** @brief 表の体を名前で探す（無ければnullptr） */
const EnemyBodyDef* Find(const std::string& id);

/**
 * @brief 体のアニメを名前で読み込む（一度読んだものは使い回す、無い名前は空のアニメ）
 * @note 読み込むたびにモデルを解析し直すと重いので、敵どうしで使い回す
 */
const engine::graphics::Animation& LoadAnimation(const EnemyBodyDef& body, const std::string& name);

/**
 * @brief ボスの技の動きが指定した騎士のアニメの名前を、その体のアニメで探す（無ければnullptr）
 * @param body 敵の体
 * @param knightName 騎士の模型のアニメの名前
 */
const engine::graphics::Animation* FindMotionAnimation(const EnemyBodyDef& body, const std::string& knightName);

/** @brief 体の骨の並びを読み込む（一度読んだものは使い回す） */
engine::graphics::Skeleton CreateSkeleton(const EnemyBodyDef& body);

/** @brief 技の動きで使う読み替え先のアニメを全部読んでおく（途中で初めて読むとpakだけの配布版で読めない） */
void PreloadMotionAnimations(const EnemyBodyDef& body);

/**
 * @brief 表の武器とボスが使う体を、モデル・骨の並び・アニメまで全部読んでおく（一度読んだ体は飛ばす）
 * @param modelCommon モデルを作る共通設定
 * @note 体は初めて出てきた時に読むと1体で0.7秒ほど止まるので、ステージを読み込む間に済ませておく
 */
void PreloadAll(engine::graphics::ModelCommon* modelCommon);

/** @brief 表を読み直す（次に生成する敵から効く） */
void Reload();

} // namespace enemyBody
} // namespace engine::game
