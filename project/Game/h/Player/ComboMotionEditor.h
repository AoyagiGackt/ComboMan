/**
 * @file ComboMotionEditor.h
 * @brief コンボの段ごとの加算モーションを、時間軸のスクラブとボーン回転のキーで編集するパネルを定義するファイル
 */
#pragma once
#include "ComboMotion.h"
#include "EditorHistory.h"
#include <map>
#include <optional>
#include <utility>
#include <vector>
#include <string>

namespace engine {
class Input;
} // namespace engine

namespace engine::game {

class Player;
struct MeleeAttackDef;
enum class WeaponType;

/**
 * @brief 加算モーションのエディタ（F7）
 * @note プレビュー中はゲームの更新を止め、選んだ段を指定時刻の姿勢で見せる
 *       角度を動かすとその時刻にキーが打たれ、すぐ見た目に反映される
 *       データはComboMotionLibrary（Resources/Config/combo_motion.json）に保存する
 */
class ComboMotionEditor {
public:
    /**
     * @brief F7で開閉して開いていればパネルを描いてプレビューを進める（Updateフェーズから呼ぶこと）
     * @param input      開閉キーの入力
     * @param player     プレビューと編集の対象
     * @param weaponType 今装備している武器（段の一覧に使う）
     * @return プレビュー中でゲームの更新を止めるべきならtrue
     */
    bool Update(engine::Input* input, Player& player, WeaponType weaponType);

    /** @brief 開いていれば閉じてプレビューを終える（シーン終了時に呼ぶ） */
    void Close(Player& player);

private:
#ifdef USE_IMGUI
    /** @brief パネルの中身を描いて編集する（選ばれている段を返す） */
    const MeleeAttackDef* DrawPanelContents(Player& player, WeaponType weaponType);
#endif
    /** @brief 段の一覧を描き、選ばれている段を返す（無ければnullptr） */
    const MeleeAttackDef* DrawStepList(WeaponType weaponType);
    /** @brief 時間軸（スクラブ・再生・ヒット/キャンセル位置・キーの印）を描く */
    void DrawTimeline(const MeleeAttackDef& attack, MotionClip& clip);
    /** @brief 時間軸の帯の操作（時刻のスクラブと、選んだボーンのキーのドラッグ移動）を処理する */
    void UpdateTimelineDrag(MotionClip& clip, float mouseX, float originX, float width);
    /** @brief 今の段の編集履歴を返す */
    EditorHistory<MotionClip>& CurrentHistory();
    /** @brief 元に戻す・やり直すのボタンとショートカットを処理する */
    void DrawClipHistoryControls(MotionClip& clip);
    /** @brief ウィンドウにフォーカスがある時の再生と時刻送りのキーを処理する */
    void HandlePlaybackKeys();
    /** @brief 全クリップをファイルへ保存し結果を表示する */
    void SaveClips();
    /** @brief ボーンの一覧を描く */
    void DrawBoneList(const Player& player, const MotionClip& clip);
#ifdef USE_IMGUI
    /** @brief キーの一覧を枠の中に出す（押すとその時刻へ移る） */
    void DrawKeyList(const MotionTrack& track);
#endif
    /** @brief 選んだボーンのキーを編集する */
    void DrawKeyEditor(MotionClip& clip);
    /** @brief 保存・読み直しなどのファイル操作を描く */
    void DrawFileControls();

    /** @brief 姿勢の複製操作を描く */
    void DrawPoseControls(MotionClip& clip, bool canEdit);
    /** @brief 姿勢と段の操作を描く */
    void DrawMotionControls(MotionClip& clip);
    /** @brief 全トラックの現在の姿勢を保存する */
    void CopyPose(const MotionClip& clip);
    /** @brief 保存した姿勢を現在の時刻に貼り付ける */
    void PastePose(MotionClip& clip);
    /** @brief 現在の姿勢を左右反転する */
    void MirrorPose(MotionClip& clip);
    /** @brief 段全体を左右反転する */
    void MirrorClip(MotionClip& clip);
    /** @brief 前後のキーへ時刻を移動する */
    void MoveToKey(const MotionClip& clip, bool forward);

    std::vector<std::pair<std::string, Vector3>> copiedPose_; ///< コピーした全ボーンの姿勢
    std::optional<Vector3> copiedBone_; ///< コピーした選択ボーンの姿勢
    std::optional<MotionClip> copiedClip_; ///< コピーした段の動き
    std::string copiedAttackId_; ///< コピー元の段の技ID
    bool open_ = false;
    bool previewing_ = true; ///< ゲームを止めて段の姿勢を見せるか
    bool wasPreviewing_ = false; ///< 前フレームにプレビューしていたか（終わった瞬間に姿勢を戻すため）
    bool playing_ = false; ///< 時間軸を自動で進めるか
    bool showFingers_ = false; ///< ボーン一覧に指の骨を出すか
    float time_ = 0.0f; ///< 段の経過割合
    static constexpr float kDefaultPlaySpeed = 0.5f; ///< 自動再生の速さの初期値（段の長さの倍の時間をかけて見せる）
    float playSpeed_ = kDefaultPlaySpeed; ///< 自動再生の速さ（実際の段の長さに対する倍率）
    std::string selectedAttackId_; ///< 選んでいる段の技ID
    std::string selectedBone_; ///< 選んでいるボーン名
    std::string status_; ///< 保存結果などの表示
    std::map<std::pair<std::string, std::string>, MotionClip> unsavedBases_; ///< 変更した段の編集前の動き
    std::string selectedStepLabel_;
    std::string copiedStepLabel_;
    static constexpr int kNoDraggedKey = -1; ///< 時間軸のキーを掴んでいない時の値
    int draggedKey_ = kNoDraggedKey; ///< 時間軸で掴んでいるキーの番号
    static constexpr size_t kBoneFilterSize = 64;
    char boneFilter_[kBoneFilterSize] = { }; ///< ボーン一覧の絞り込み
    std::map<std::string, EditorHistory<MotionClip>> histories_; ///< 段（技ID）ごとの編集履歴
};

} // namespace engine::game
