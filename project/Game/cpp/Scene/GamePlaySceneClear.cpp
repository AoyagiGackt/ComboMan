/**
 * @file GamePlaySceneClear.cpp
 * @brief GamePlaySceneのうち、クリアの決め演出の開始・クリア後の結果の反映・次の画面への切り替えを受け持つ部分
 * @note 分割ファイル、クラスはGamePlaySceneのまま、クリアまわりの定義だけをここに置く
 */
#include "GamePlayScene.h"
#include "StyleMeter.h"
#include "ResultBackdrop.h"
#include "ClearFinish.h"
#include "BossExecution.h"
#include "GameAudio.h"
#include "CrashBreadcrumbs.h"
#include "GameConstants.h"
#include "GameRules.h"
#include "GameSmokeTest.h"
#include "KickedBombPool.h"
#include "PlaytestLog.h"
#include "RunData.h"
#include "SaveData.h"
#include "SceneFlow.h"
#include "StageEditor.h"
#include "Weapon.h"
#include <cmath>

namespace engine::game {
namespace {
constexpr int kNoPickups = 0; // 収集物の個数の初期値（置かれていないレベルはこのまま）
constexpr int kNoPickupBonus = 0; // 全回収していない時のボーナス
constexpr const char* kBombFinishProfile = "Bomb"; // 爆弾のとどめで使うclear_finish.jsonのweaponsの名前
}

/** @brief クリアの決め演出を始める（爆弾のとどめなら爆発、近接武器ならその武器の割れ方、どちらでもなければ既定の斬線） */
void GamePlayScene::StartClearFinish() {
    const std::string profile = ClearFinishProfileName();
    CrashBreadcrumbs::Add("game", "クリアの決め演出を開始（" + (profile.empty() ? std::string("既定") : profile) + "）");
    // とどめの途中で確認用ボタンからクリアした時も、演出を閉じて技の姿勢から戻す
    bossExecution_->End();
    SetWeaponEnemyWeaponsHidden(false);
    // ラン中は結果画面を決めた秒数だけ見せ、サンドボックスは割れ落ちたらすぐクリア画面へ
    ClearFinish::Setup setup;
    setup.profile = profile;
    setup.resultSeconds = IsSandboxClear() ? 0.0f : GameRules::GetInstance()->Get().resultDisplaySeconds;
    clearFinish_->Start(setup, { &glassShatter_, pm_, &cameraShaker_, &rng_ });
    // 結果画面の背景は取ったランクの色で塗る（ラン外のクリアはランクが無いので既定の色）
    resultBackdrop_->Start(IsSandboxClear() ? ResultBackdrop::NeutralColor() : StyleMeter::ColorForRank(RunData::CalcRank(peakStyle_)));
    // 決めから割れて集まり直すまでは無音にして結果画面が出た所でクリアの曲を流す
    audio_->StopBGM();
    GetStageEditor().SetGameplayHeld(true);
}

/** @brief クリアの決め方を選ぶ名前（爆弾のとどめはBomb、近接武器で倒したらその武器の種別名、どちらでもなければ空） */
std::string GamePlayScene::ClearFinishProfileName() const {
    // 自動テストで倒し方を決めて見せる時はそれを使う
    if (!clearPreviewProfile_.empty()) {
        return clearPreviewProfile_;
    }
    if (bossFinishedByBomb_) {
        return kBombFinishProfile;
    }
    if (bossHitByMelee_) {
        return WeaponTypeName(bossLastMeleeWeapon_);
    }
    return {};
}

/** @brief クリア後の処理を進める（クリアしていなければfalse） */
bool GamePlayScene::UpdateClearState() {
    // クリアしていなければ何もせず、通常の更新を続けさせる
    if (!clearTriggered_) {
        return false;
    }
    // 世界を止めたまま決め演出だけを進める（HUDの文字は出さないので、文字コマンドの破棄だけ行う）
    fontRenderer_.Reset();
    GetStageEditor().SetGameplayHeld(true);
    auto* rd = RunData::GetInstance();
    const GameRulesData& rules = GameRules::GetInstance()->Get();
    const bool runResult = !IsSandboxClear();
    // ラン中は結果（ランク・スコア）を最初の1回だけ求める（確認用の再生では反映しない）
    if (runResult && !showResult_) {
        showResult_ = true;
        RecordRunClear(!glassShatterDebugTest_);
    }
    // 決め → 画面が割れ落ちる → 結果画面、を見せ終えたら次へ（ラン中は次のフロアか最終クリア、確認用はフロアを進めずにマップ、サンドボックスはクリア画面）
    clearFinish_->Update();
    // 自動テストのclearShowcaseの最中なら決めた時刻の画面を保存する（ふだんは何もしない）
    GameSmokeTest::CaptureClearShowcase(clearFinish_->IsStriking(), dxCommon_->GetScreenCapture());
    // 転がっている途中の爆弾はゲームの更新を通らないので、止めたままカメラに合わせて描き直す（古い行列のまま描くと大きく崩れて見える）
    kickedBombs_->RefreshTransforms();
    resultBackdrop_->Update(gameConstants::kFrameDeltaTime);
    if (clearFinish_->ConsumeResultShown()) {
        audio_->PlaySceneBGM(bgmKey::kGameClear, false);
    }
    if (!clearFinish_->ConsumeFinished()) {
        return true;
    }
    if (!runResult) {
        rd->SetFinalBossPending(false);
        SceneFlow::GetInstance()->Transition(kSceneName, "sandbox_clear", "CLEAR");
    } else if (glassShatterDebugTest_ || rd->IsTutorialActive()) {
        SceneFlow::GetInstance()->Transition(kSceneName, "next", "MAP");
    } else if (IsFinalBossMode()) {
        // ラスボスを倒したらエンディングへ
        rd->SetFinalBossPending(false);
        SceneFlow::GetInstance()->Transition(kSceneName, "clear", "CLEAR");
    } else if (rd->GetFloor() >= rules.finalFloor) {
        // 最後のステージをクリアしたら続けてラスボス戦へ
        rd->SetFinalBossPending(true);
        SceneFlow::GetInstance()->Transition(kSceneName, "final_boss", "GAMEPLAY");
    } else {
        SceneFlow::GetInstance()->Transition(kSceneName, "next", "MAP");
    }
    return true;
}

/** @brief ラン外（エディタのテストプレイなど）のクリアか、結果画面はCLEAR! だけにして、終わったらクリア画面へ */
bool GamePlayScene::IsSandboxClear() const {
    return !RunData::GetInstance()->IsRunActive();
}

/** @brief ラン中のクリアの結果（ランク・スコア）を求め、applyなら進行とセーブにも反映する */
void GamePlayScene::RecordRunClear(bool apply) {
    // 結果画面に出す値は確認用の再生でも求める
    lastScore_ = GameRules::GetInstance()->ScoreForRank(RunData::CalcRank(peakStyle_));
    lastPickupCollected_ = kNoPickups;
    lastPickupTotal_ = kNoPickups;
    GetStageEditor().GetPickupCounts(lastPickupCollected_, lastPickupTotal_);
    lastPickupBonus_ = lastPickupTotal_ > kNoPickups && lastPickupCollected_ >= lastPickupTotal_
        ? GameRules::GetInstance()->Get().allPickupsBonus : kNoPickupBonus;
    lastScore_ += lastPickupBonus_;
    if (!apply) {
        return;
    }
    auto* rd = RunData::GetInstance();
    // チュートリアルは練習なので、スコア・戦績・進行度・セーブのどれにも数えない
    if (rd->IsTutorialActive()) {
        return;
    }
    rd->AddScore(lastScore_);
    // ラスボス戦はステージの戦績に数えず、進行度も進めない（スコアだけ足す）
    if (IsFinalBossMode()) {
        PlaytestLog::GetInstance()->RecordRunResult(true, rd->GetPlayFloor(), floorElapsedSeconds_,
            peakStyle_, styleRankHud_->GetBestChain(), player_->GetPosition());
        return;
    }
    rd->RecordStage({ rd->GetPlayFloor(),
        static_cast<int32_t>(std::lround(peakStyle_ * RunData::kStylePermilleScale)),
        static_cast<int32_t>(std::lround(floorElapsedSeconds_)),
        lastScore_ });
    PlaytestLog::GetInstance()->RecordRunResult(true, rd->GetPlayFloor(), floorElapsedSeconds_,
        peakStyle_, styleRankHud_->GetBestChain(), player_->GetPosition());
    // クリア済みのステージを遊び直した時は、報酬だけ受け取って進行度と解放演出はそのまま
    if (!rd->IsReplayingClearedStage()) {
        rd->AdvanceFloor();
        CrashBreadcrumbs::Add("game", "フロアを進めた（次は " + std::to_string(rd->GetFloor()) + "）");
    }
    // フロアクリア毎に自動セーブ（最終フロア到達時はコンティニュー不要なので破棄）
    if (rd->GetFloor() >= GameRules::GetInstance()->Get().finalFloor) {
        SaveDataManager::GetInstance()->ClearContinue();
    } else {
        SaveDataManager::GetInstance()->SaveContinue(*rd);
    }
}

/** @brief クリアの決め演出を確認用に始める（剣の演出を見せる、結果画面は見せるが、ランの進行やセーブには反映せず、終わったらマップへ戻る） */
void GamePlayScene::TriggerGlassShatterTest() {
    StartDebugClear(true);
}

/** @brief デバッグ用にその場でクリアする（普通にクリアした時と同じく、進行度を進めてマップで解放演出を見せる） */
void GamePlayScene::TriggerDebugClear() {
    StartDebugClear(false);
}

/** @brief ボスを倒さずにクリアの決め演出を始める（剣の演出を見せる、previewOnlyなら進行とセーブに反映しない） */
void GamePlayScene::StartDebugClear(bool previewOnly) {
    CrashBreadcrumbs::Add("game", previewOnly ? "デバッグ: クリア演出の確認" : "デバッグ: すぐクリア");
    if (clearTriggered_) {
        return;
    }
    bossFinishedByBomb_ = false;
    glassShatterDebugTest_ = previewOnly;
    clearTriggered_ = true;
    StartClearFinish();
}

} // namespace engine::game
