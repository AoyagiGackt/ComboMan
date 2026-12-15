/**
 * @file GameSmokeTestDefeat.cpp
 * @brief 自動テストプレイでわざとやられてゲームオーバーからやり直せるかを確かめる手順（defeatRetry）を実装するファイル
 * @note ふだんのバグ探しは体力を全快させて回るのでやられた後の流れはこの手順でしか通らない
 */
#include "GameSmokeTest.h"
#include "GameRules.h"
#include "Input.h"
#include "Player.h"
#include "PlayerBridge.h"
#include "RunData.h"
#include "SceneManager.h"
#include <string>

namespace engine::game {
namespace {
constexpr const char* kIssueKind = "やり直し"; // 報告に出す種類の名前
constexpr const char* kMapSceneName = "MAP"; // マップの画面の名前
constexpr int kReadyFrames = 240; // ステージに入ってから開始の演出が終わるまで待つフレーム数（約4秒）
constexpr int kOnMapFrames = 180; // マップに着いてからステージへ入り直すまで待つフレーム数（約3秒）
constexpr int kDieTimeoutFrames = 1800; // 体力が0になってから選ぶ画面が出るまで待つ上限（約30秒）
constexpr int kChooseTimeoutFrames = 600; // 選ぶ画面で画面が切り替わるのを待つ上限（約10秒）
constexpr int kArriveTimeoutFrames = 3600; // 選んだ先に着くのを待つ上限（約60秒）
constexpr int kMoveTimeoutFrames = 1800; // やり直した後に動けるのを待つ上限（約30秒、開始の演出も含む）
constexpr int kAuditFrames = 80; // 文字のはみ出しを調べる間キーを押さずに待つ長さ（調べ終わる時は描く速さで変わるので、再生でずれないよう毎回同じだけ待つ）
constexpr int kKeyIntervalFrames = 10; // 選ぶ画面でキーを押す間隔
constexpr int kTurnFrames = 60; // 左右のキーを押し替える間隔
constexpr int kTurnsPerRound = 2; // 右と左で1周
constexpr int kAdvanceIntervalFrames = 90; // 開始の演出や操作説明を閉じるために決定を押す間隔
constexpr float kMoveDistance = 0.5f; // 動けたとみなす横の距離

/** @brief ゲームオーバーの選ぶ画面の行と決定した後に着くはずの画面 */
struct DefeatDestination {
    int row = 0; ///< 上から何行目か
    const char* scene = ""; ///< 着くはずの画面
    const char* label = ""; ///< 報告に出す名前
};
// 最後にやり直しを試すとそのままステージの続きの手順へ進める
constexpr DefeatDestination kDestinations[] = {
    { 1, kMapSceneName, "マップに戻る" },
    { 0, "GAMEPLAY", "もう一度挑戦" },
};
} // namespace

/** @brief 段階を替えて数え直す */
void GameSmokeTest::EnterDefeatPhase(DefeatPhase phase) {
    defeatTrial_.phase = phase;
    defeatTrial_.phaseFrames = 0;
    runner_.ReleaseKeys();
    defeatTrial_.heldKey = 0;
}

/** @brief 報告してからステージへ入り直す */
void GameSmokeTest::AbandonDefeatTrial(const std::string& subject, const std::string& detail) {
    SmokeTestRunner::ReportIssue(kIssueKind, subject, detail);
    RunData* runData = RunData::GetInstance();
    runData->Heal(runData->GetMaxHp());
    EnterDefeatPhase(DefeatPhase::kRecover);
    defeatTrial_.switchCount = GetSceneSwitchCount();
    EnterNextStage();
}

/** @brief 決まった間隔で1回ずつキーを押し行へ動かしてから決定する */
bool GameSmokeTest::ChooseDefeatRow(int row) {
    DefeatTrial& trial = defeatTrial_;
    if (GetSceneSwitchCount() != trial.switchCount) {
        return true;
    }
    if (trial.heldKey != 0) {
        runner_.InjectKey(trial.heldKey, false);
        trial.heldKey = 0;
    }
    const MenuTourState state = SceneManager::GetInstance()->GetCurrentMenuTourState();
    if (state.page != kGameOverTourPage) {
        return false;
    }
    // 先に画面の文字を調べてから押す
    if (trial.phaseFrames < kAuditFrames) {
        trial.audited = trial.audited || runner_.AuditLayout(kGameOverTourPage);
        return false;
    }
    if (trial.phaseFrames % kKeyIntervalFrames == 0) {
        trial.heldKey = static_cast<uint8_t>(state.cursor == row ? DIK_RETURN : DIK_DOWN);
        runner_.InjectKey(trial.heldKey, true);
    }
    return false;
}

/** @brief 右と左を交互に押し押した向きへ進んだかを見る */
bool GameSmokeTest::TryMoveAfterRetry() {
    DefeatTrial& trial = defeatTrial_;
    const Player* player = PlayerBridge::GetInstance()->Get();
    if (player == nullptr || GetCurrentSceneName() != kGameplaySceneName || IsChangingScene()) {
        return false;
    }
    const float x = player->GetPosition().x;
    if (trial.phaseFrames % kTurnFrames == 1) {
        trial.originX = x;
    }
    // 開始の演出で勝手に動いただけの時と間違えないよう押した向きと同じ向きへ両方動けたかを見る
    const bool right = (trial.phaseFrames - 1) / kTurnFrames % kTurnsPerRound == 0;
    runner_.InjectKey(static_cast<uint8_t>(DIK_D), right);
    runner_.InjectKey(static_cast<uint8_t>(DIK_A), !right);
    runner_.InjectKey(static_cast<uint8_t>(DIK_RETURN), trial.phaseFrames % kAdvanceIntervalFrames == 0);
    trial.movedRight = trial.movedRight || (right && x - trial.originX >= kMoveDistance);
    trial.movedLeft = trial.movedLeft || (!right && trial.originX - x >= kMoveDistance);
    return trial.movedRight && trial.movedLeft;
}

/** @brief defeatRetryで選んだ先の画面に着くのを待ち、着いたら次の段階へ進む */
void GameSmokeTest::UpdateDefeatArrival() {
    DefeatTrial& trial = defeatTrial_;
    const DefeatDestination& destination = kDestinations[trial.choice];
    if (runner_.IsSettledOn(destination.scene)) {
        if (RunData::GetInstance()->GetHp() <= 0) {
            AbandonDefeatTrial(destination.label, "やり直した先で体力が0のまま");
        } else if (destination.scene == std::string(kMapSceneName)) {
            EnterDefeatPhase(DefeatPhase::kOnMap);
        } else {
            // やり直しで画面が切り替わったので後の手順が同じステージの続きとして動くように覚え直す
            runner_.MarkStageEntry();
            trial.movedRight = false;
            trial.movedLeft = false;
            EnterDefeatPhase(DefeatPhase::kMove);
        }
    } else if (trial.phaseFrames >= kArriveTimeoutFrames) {
        AbandonDefeatTrial(destination.label, "選んだ先の画面に着かない（今の画面は " + GetCurrentSceneName() + "）");
    }
}

/** @brief defeatRetryの手順を1フレーム進める */
bool GameSmokeTest::UpdateDefeatRetry(const SmokeTestStep& step) {
    DefeatTrial& trial = defeatTrial_;
    if (!trial.started) {
        // ステージを飛ばしている時とやられても終わらない設定の時は試せない
        const bool playable = GetCurrentSceneName() == kGameplaySceneName && !IsChangingScene()
            && GameRules::GetInstance()->Get().gameOverOnHpZero && RunData::GetInstance()->IsRunActive();
        if (!playable || (defeatTrialDone_ && step.raw.value("once", false))) {
            return true;
        }
        trial = {};
        trial.started = true;
        defeatTrialDone_ = true;
        runner_.AddLog("    わざとやられてゲームオーバーの行き先を順に試す");
    }
    ++trial.phaseFrames;
    const DefeatDestination& destination = kDestinations[trial.choice];
    RunData* runData = RunData::GetInstance();
    switch (trial.phase) {
    case DefeatPhase::kReady:
        if (trial.phaseFrames >= kReadyFrames && runner_.IsSettledOn(kGameplaySceneName)) {
            EnterDefeatPhase(DefeatPhase::kDie);
        }
        break;
    case DefeatPhase::kDie:
        if (SceneManager::GetInstance()->GetCurrentMenuTourState().page == kGameOverTourPage) {
            trial.switchCount = GetSceneSwitchCount();
            trial.audited = false;
            EnterDefeatPhase(DefeatPhase::kChoose);
        } else if (trial.phaseFrames >= kDieTimeoutFrames) {
            AbandonDefeatTrial("ゲームオーバー", "体力が0になってもゲームオーバーの選ぶ画面が出ない");
        } else {
            runData->TakeDamage(runData->GetMaxHp());
        }
        break;
    case DefeatPhase::kChoose:
        if (ChooseDefeatRow(destination.row)) {
            EnterDefeatPhase(DefeatPhase::kArrive);
        } else if (trial.phaseFrames >= kChooseTimeoutFrames) {
            AbandonDefeatTrial(destination.label, "ゲームオーバーの選ぶ画面で決定しても画面が切り替わらない");
        }
        break;
    case DefeatPhase::kArrive:
        UpdateDefeatArrival();
        break;
    case DefeatPhase::kOnMap:
        // 切り替えを頼んだ直後はまだマップなので頼むのは1回だけにする
        if (trial.phaseFrames == kOnMapFrames) {
            EnterNextStage();
        } else if (trial.phaseFrames > kOnMapFrames && runner_.IsSettledOn(kGameplaySceneName)) {
            ++trial.choice;
            EnterDefeatPhase(DefeatPhase::kReady);
        } else if (trial.phaseFrames >= kArriveTimeoutFrames) {
            AbandonDefeatTrial(destination.label, "マップに戻った後にステージへ入り直せない");
        }
        break;
    case DefeatPhase::kMove:
        if (TryMoveAfterRetry()) {
            runner_.AddLog("    やられた後のマップへ戻るとやり直しを確かめた");
            defeatTrial_ = {};
            return true;
        }
        if (trial.phaseFrames >= kMoveTimeoutFrames) {
            AbandonDefeatTrial(destination.label, "やり直した後に左右へ動けない");
        }
        break;
    case DefeatPhase::kRecover:
        if (GetSceneSwitchCount() != trial.switchCount && runner_.IsSettledOn(kGameplaySceneName)) {
            defeatTrial_ = {};
            return true;
        }
        if (trial.phaseFrames >= kArriveTimeoutFrames) {
            runner_.Fail("defeatRetry: おかしな所の後にステージへ入り直せませんでした（今の画面は " + GetCurrentSceneName() + "）");
        }
        break;
    }
    return false;
}

} // namespace engine::game
