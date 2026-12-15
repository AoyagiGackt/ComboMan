/**
 * @file GameSounds.h
 * @brief 操作や演出に合わせて鳴らす効果音を、名前付きの場面から引いて鳴らすファイル
 * @note どの場面でどの音を鳴らすか（パスと音量）はResources/Config/sounds.jsonで決める
 */
#pragma once
#include <string>
#include <vector>

namespace engine::game {

class Player;

/** @brief 効果音を鳴らす場面 */
enum class SoundCue {
    kDodge, ///< 回避した
    kSwing, ///< 近接攻撃を振った（段ごと）
    kFinisherBeat, ///< フィニッシャーの斬撃を1本入れた
    kFinisherRelease, ///< フィニッシャーの溜めた斬撃を解き放った
    kGlassShatter, ///< 画面がガラスのように割れた
    kExplosion, ///< 爆風を伴う物が爆発した
    kRubble, ///< 壁などが崩れた
    kRampageStart, ///< 覚醒乱舞を始めた（相手へ突進し始めた）
    kRampageLaunch, ///< 覚醒乱舞で相手を打ち上げた
    kRampageSlash, ///< 覚醒乱舞の空中連撃を1回入れた
    kRampageFinish, ///< 覚醒乱舞の最後の一撃を入れた
    kCount
};

namespace gameSounds {

/** @brief 効果音の割り当てを読み直す */
void Reload();

/** @brief sounds.jsonに書いた音を全部読み込んでおく（ステージの読み込み中に呼ぶ、読み込み済みの音は読み直さない） */
void PreloadAll();

/** @brief sounds.jsonに書いた音のパスを全部返す（空の物は除く） */
std::vector<std::string> CollectPaths();

/** @brief 場面に割り当てた効果音を鳴らす（パスが空なら何もしない） */
void Play(SoundCue cue);

/**
 * @brief sounds.jsonの 名前_styleの音を鳴らす（無いか空なら 名前 の音、それも空なら何もしない）
 * @note 武器ごとに当たった時の音を変える時に使う（styleはweapons.jsonのhitStyle）
 */
void PlayStyled(const std::string& name, const std::string& style);

/**
 * @brief プレイヤーのこのフレームの行動（回避・攻撃の振り）に合わせて鳴らす
 * @note プレイヤーを更新したフレームだけ呼ぶ（ヒットストップ中は行動の印が残るので、毎フレーム呼ぶと鳴り続ける）
 */
void PlayPlayerActions(const Player& player);

} // namespace gameSounds
} // namespace engine::game
