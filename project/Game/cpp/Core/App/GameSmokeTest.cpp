/**
 * @file GameSmokeTest.cpp
 * @brief ゲーム固有の手順、画面の問い合わせ、プレイヤーの状態の管理
 */
#include "GameSmokeTest.h"
#include "GameRules.h"
#include "EnemyEntity.h"
#include "Player.h"
#include "PlayerBridge.h"
#include "StageEditor.h"
#include <limits>
#include "Input.h"
#include "MapScene.h"
#include "WeaponManager.h"
#include "RunData.h"
#include "SaveData.h"
#include "SceneManager.h"
#include "ScoreManager.h"
#include <algorithm>
#include <cmath>

namespace engine::game {
namespace {
constexpr const char* kDefaultScriptPath = "Resources/Config/smoke_test.json";
constexpr const char* kBugHuntScriptPath = "BugHunt/bug_hunt.json"; // バグ探しの手順はBugHuntプロジェクトのフォルダに置く
constexpr uint64_t kChoiceAnswerIntervalFrames = 90; // 選ぶ画面が出ている時に決定を押す間隔（約1.5秒、監視の15秒より十分短く）
constexpr int kKeepAliveHpDivisor = 2; // keepPlayerAliveの時、体力がこの分の1を切ったら全快させる
constexpr int kDefaultMaxVisitsPerStage = 12; // 1つのステージで近くへ移って試す配置物の数の上限の既定値
constexpr float kDefaultVisitOffset = 1.5f; // 配置物からどれだけ左に移るかの既定値
constexpr float kDefaultVisitRaise = 1.0f; // 配置物からどれだけ上に移るかの既定値（落ちて床に立つ）
constexpr float kEnemyReach = 12.0f; // 敵との距離と近くにいる敵の判定に使う半径
constexpr float kNearbyEnemyLimit = 8.0f; // 数える敵の上限
constexpr float kBossBattleRange = 30.0f; // ステージのボスと戦っているとみなす距離
constexpr float kWallReach = 12.0f; // 壁を探す距離
constexpr float kFloorAhead = 1.0f; // 足元から前に調べる距離
constexpr float kFloorDepth = 2.0f; // 足元から床を探す深さ
constexpr float kFootTolerance = 0.15f; // 接地中の床の高さの許容差
constexpr float kHotspotCellSize = 1.0f; // 同じ場所での細かな移動をまとめるマスの幅
constexpr float kHotspotTouch = 0.05f; // 接触の直前も試せたとみなす面までの距離
constexpr float kHotspotObjectReach = 1.5f; // 置物のそばを試せたとみなす距離
constexpr float kNoVerticalTravel = 0.0f; // 上昇中かを区別する境界
constexpr float kFrameTravel = 0.5f; // 速さの基準とする一更新の移動距離
constexpr int kPressFrames = 2; // 一回の入力を押す長さ
constexpr int kReleaseFrames = 2; // 続く入力の前に離す長さ
constexpr int kWalkFrames = 12; // 一回の歩行の長さ

/** @brief 範囲の下端から上端までの割合を返す */
float Fraction(float value, float low, float high) {
    return high > low ? std::clamp((value - low) / (high - low), 0.0f, 1.0f) : 0.0f;
}

/** @brief カメラが使う地形の範囲で位置をそろえる */
Vector3 StagePosition(const StageEditor& editor, const Vector3& position) {
    const auto terrain = editor.GetCameraBoundColliders();
    if (terrain.empty()) {
        return {};
    }
    auto bounds = terrain.front();
    for (const auto& box : terrain) {
        bounds.min.x = (std::min)(bounds.min.x, box.min.x);
        bounds.max.x = (std::max)(bounds.max.x, box.max.x);
        bounds.min.y = (std::min)(bounds.min.y, box.min.y);
        bounds.max.y = (std::max)(bounds.max.y, box.max.y);
    }
    return { Fraction(position.x, bounds.min.x, bounds.max.x), Fraction(position.y, bounds.min.y, bounds.max.y), 0.0f };
}
} // namespace

/** @brief 設定を返す */
SmokeTestConfig GameSmokeTest::GetConfig() const {
    return { kDefaultScriptPath, kBugHuntScriptPath, kGameplaySceneName };
}

/** @brief 現在の画面の名前を返す */
const std::string& GameSmokeTest::GetCurrentSceneName() const {
    return SceneManager::GetInstance()->GetCurrentSceneName();
}

/** @brief 画面の切り替え中かを返す */
bool GameSmokeTest::IsChangingScene() const {
    return SceneManager::GetInstance()->IsChangingScene();
}

/** @brief 選ぶ画面が後ろを暗くする間は画面の明るさの点検を誤って鳴らさないように知らせる */
bool GameSmokeTest::IsBackgroundDimmed() const {
    const WeaponManager* weapons = WeaponManager::GetInstance();
    return weapons->HasPendingBossChoice() || weapons->HasPendingWeapon() || SceneManager::GetInstance()->IsCurrentSceneWaitingForMenuChoice();
}

/** @brief 画面を切り替えた回数を返す */
uint32_t GameSmokeTest::GetSceneSwitchCount() const {
    return SceneManager::GetInstance()->GetSceneSwitchCount();
}

/** @brief 画面の切り替えを頼む */
void GameSmokeTest::ChangeScene(const std::string& scene) {
    SceneManager::GetInstance()->ChangeScene(scene);
}

/** @brief ゲーム固有の設定を読む */
void GameSmokeTest::LoadSettings(const nlohmann::json& script) {
    keepPlayerAlive_ = script.value("keepPlayerAlive", false);
    maxVisitsPerStage_ = (std::max)(0, script.value("maxVisitsPerStage", kDefaultMaxVisitsPerStage));
    visitOffset_ = script.value("visitOffset", kDefaultVisitOffset);
    visitRaise_ = script.value("visitRaise", kDefaultVisitRaise);
    visitSkipKinds_.clear();
    for (const nlohmann::json& kind : script.value("visitSkipKinds", nlohmann::json::array())) {
        if (kind.is_string()) {
            visitSkipKinds_.push_back(kind.get<std::string>());
        }
    }
}

/** @brief 自動テスト開始時の準備をする */
void GameSmokeTest::OnStart() {
    // NEW GAMEやクリアで書き換わるので、テスト中はプレイヤーのセーブとランキングをファイルへ書かない
    SaveDataManager::GetInstance()->SetWritesEnabled(false);
    ScoreManager::GetInstance()->SetWritesEnabled(false);
}

/** @brief 手順終了時に残った要求を片付ける */
void GameSmokeTest::OnStepFinished() {
    // 受け取られないまま手順が終わった頼みは、次のステージへ持ち越さない
    sBossDuelRequested = false;
    sClearShowcase = {};
    // 途中で終わったmenuTourは、次のmenuTourで最初からやり直す
    menuTour_ = {};
    defeatTrial_ = {};
}

/** @brief ゲーム固有の手順なら真を返して完了したかをdoneに入れる */
bool GameSmokeTest::UpdateAction(const SmokeTestStep& step, bool& done) {
    if (step.action == "enterNextStage") {
        done = EnterNextStage();
    } else if (step.action == "enterTutorial") {
        done = EnterTutorial();
    } else if (step.action == "enterFinalBoss") {
        done = EnterFinalBoss(step);
    } else if (step.action == "visitChanged") {
        done = UpdateVisit(step);
    } else if (step.action == "grantBossWeapon") {
        done = GrantBossWeapon(WeaponName(step), step.raw.value("makeMain", false));
    } else if (step.action == "grantWeapon") {
        done = UpdateGrantWeapon(step);
    } else if (step.action == "clearShowcase") {
        done = UpdateClearShowcase(step);
    } else if (step.action == "coverGaps") {
        done = UpdateCoverGaps(step);
    } else if (step.action == "menuTour") {
        done = UpdateMenuTour(step);
    } else if (step.action == "defeatRetry") {
        done = UpdateDefeatRetry(step);
    } else if (step.action == "resetTrainingWeapons" || step.action == "visitTrainingPickup"
        || step.action == "expectWeapon" || step.action == "expectDuplicateWeapon" || step.action == "checkLastFusion") {
        done = CheckTrainingWeapon(step);
    } else {
        return false;
    }
    return true;
}

/** @brief 監視に渡すステージの名前を返す */
std::string GameSmokeTest::GetStageLabel() const {
    return RunData::GetInstance()->IsTutorialActive() ? std::string("チュートリアル")
        : "ステージ " + std::to_string(RunData::GetInstance()->GetPlayFloor() + 1);
}

/** @brief 不具合の記録に添える様子を返す */
std::string GameSmokeTest::GetContextSuffix(const SmokeTestStep& step) const {
    std::string suffix = " " + GetStageLabel();
    if (step.action == "visitChanged" && !visitLabel_.empty()) {
        suffix += " " + visitLabel_;
    }
    return suffix;
}

/** @brief 変更のまとめにゲーム固有の結果を書き足す */
void GameSmokeTest::WriteChangesReport(std::ostream& report) const {
    report << "、近くで試した配置物 " << visitedCount_ << " 個";
}

/** @brief 手順で指定した武器の名前を読む */
std::string GameSmokeTest::WeaponName(const SmokeTestStep& step) {
    return step.raw.value("weapon", std::string());
}

/** @brief 今のランで次に遊ぶステージ（最後のステージの後はラスボス戦）へ直接入る */
bool GameSmokeTest::EnterNextStage() {
    RunData* runData = RunData::GetInstance();
    if (!runData->IsRunActive()) {
        runner_.Fail("enterNextStage: ランが始まっていません（先にタイトルから NEW GAME してください）");
        return false;
    }
    const int stageCount = static_cast<int>(GameRules::GetInstance()->Get().levelPaths.size());
    const int floor = runData->GetFloor();
    if (floor >= stageCount) {
        // 全部のステージを終えた後は、マップと同じくラスボス戦へ入る
        if (!runData->IsFinalBossPending()) {
            runner_.Fail("enterNextStage: 全部のステージを終えていてラスボス戦も残っていません");
            return false;
        }
        SceneManager::GetInstance()->ChangeScene(kGameplaySceneName);
        runner_.MarkStageEntry();
        return true;
    }
    // 前回から変えていないステージは遊ばずに、クリアした扱いで進める
    if (!runner_.GetChanges().IsStageSelected(GameRules::GetInstance()->LevelPathForFloor(floor, std::string()))) {
        SkipFloor(floor);
        return true;
    }
    runner_.SetSkippingStage(false);
    // マップと同じく、最初は通常・途中は強敵・最後はボス扱いのマスとして入る
    const int lastFloor = stageCount - 1;
    const RunData::NodeType node = floor == lastFloor ? RunData::NodeType::kBoss
        : floor == 0                                  ? RunData::NodeType::kCombat
                                                      : RunData::NodeType::kElite;
    runData->SetCurrentNode(node);
    runData->SetPlayFloor(floor);
    SceneManager::GetInstance()->ChangeScene(kGameplaySceneName);
    runner_.MarkStageEntry();
    runner_.AddLog("    ステージ " + std::to_string(floor + 1) + " へ入る");
    return true;
}

/** @brief マップの入口と同じ準備をしてチュートリアルのステージへ直接入る（クリアやポーズで抜けるとマップへ戻る） */
bool GameSmokeTest::EnterTutorial() {
    if (!RunData::GetInstance()->IsRunActive()) {
        runner_.Fail("enterTutorial: ランが始まっていません（先にタイトルから NEW GAME してください）");
        return false;
    }
    // チュートリアルを置いていない設定なら、飛ばして次の手順へ進む
    if (GameRules::GetInstance()->Get().tutorialLevelPath.empty()) {
        runner_.AddLog("    チュートリアルが無いので飛ばす");
        return true;
    }
    // 前回から変えていなければ入らずに、チュートリアルの中の手順を飛ばす
    if (!runner_.GetChanges().IsStageSelected(GameRules::GetInstance()->Get().tutorialLevelPath)) {
        runner_.AddLog("    チュートリアルは前回から変えていないので飛ばす");
        runner_.SetSkippingStage(true);
        return true;
    }
    runner_.SetSkippingStage(false);
    MapScene::BeginTutorial();
    SceneManager::GetInstance()->ChangeScene(kGameplaySceneName);
    runner_.MarkStageEntry();
    runner_.AddLog("    チュートリアルへ入る");
    return true;
}

/** @brief ボスを倒さずにボスの武器を渡す（ボスの枠が埋まっていれば、主軸を選ぶ画面が出る） */
bool GameSmokeTest::GrantBossWeapon(const std::string& weaponName, bool makeMain) {
    WeaponManager* weapons = WeaponManager::GetInstance();
    const auto& list = weapons->GetList();
    if (list.empty()) {
        runner_.Fail("grantBossWeapon: 武器の一覧が空です");
        return false;
    }
    // 名前が無ければ、今のボスの枠の主軸とも相棒とも違う種類を、一覧の順に選ぶ（主軸を選ぶ画面を通すため）
    WeaponType type = list.front().type;
    if (weaponName == kNextWeaponName) {
        // 一覧の順に1つずつ次の種類を渡す（今の主軸と同じならもう1つ先へ、どの武器のボスのコンボも順に試せる）
        const int main = weapons->GetSlotWeaponIndex(WeaponManager::kBossSlot);
        size_t index = grantRotation_++ % list.size();
        if (static_cast<int>(index) == main) {
            index = grantRotation_++ % list.size();
        }
        type = list[index].type;
    } else if (!weaponName.empty()) {
        type = ParseWeaponTypeName(weaponName);
    } else {
        const int main = weapons->GetSlotWeaponIndex(WeaponManager::kBossSlot);
        const int partner = weapons->GetFusedWeaponIndex(WeaponManager::kBossSlot);
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            if (i != main && i != partner) {
                type = list[static_cast<size_t>(i)].type;
                break;
            }
        }
    }
    const WeaponManager::BossAcquireResult result = weapons->AcquireBossWeapon(type);
    // 頼まれていれば、主軸を選ぶ画面を通さずに渡した武器を主軸にする（前の主軸は相棒になる）
    const bool chose = makeMain && weapons->HasPendingBossChoice();
    if (chose) {
        weapons->ChooseBossMain(false);
    }
    runner_.AddLog("    ボスの武器を渡す（" + std::string(WeaponTypeName(type)) + "、結果 " + std::to_string(static_cast<int>(result))
        + (chose ? "、主軸にした）" : "）"));
    return true;
}

/** @brief 武器の交換や主軸を選ぶ画面（とどめの前の主軸選びも含む）が出ていたら、決まった間隔で決定（交換は1つ目の枠）を押して閉じる */
void GameSmokeTest::BeforeAction() {
    const WeaponManager* weapons = WeaponManager::GetInstance();
    // とどめの前の主軸選びは持ち物に待ちが無いので、画面が止まっているかで見る
    const bool bossChoice = weapons->HasPendingBossChoice() || SceneManager::GetInstance()->IsCurrentSceneWaitingForMenuChoice();
    const bool exchange = weapons->HasPendingWeapon();
    if (!bossChoice && !exchange) {
        return;
    }
    // 間隔の最初のフレームに押して、次のフレームに離す（押した瞬間の判定が1回だけ起きる）
    const uint64_t phase = runner_.GetTotalFrames() % kChoiceAnswerIntervalFrames;
    const uint8_t key = exchange ? static_cast<uint8_t>(DIK_1) : static_cast<uint8_t>(DIK_RETURN);
    if (phase <= 1) {
        runner_.InjectKey(key, phase == 0);
    }
}

/** @brief keepPlayerAliveの時、体力が減りすぎたら全快させて最後まで回れるようにする（ダメージ自体は受ける） */
void GameSmokeTest::OnFrame() {
    RecordAgentHotspots();
    RunData* runData = RunData::GetInstance();
    // わざとやられている間に全快させるといつまでもゲームオーバーにならない
    const bool dying = defeatTrial_.started && defeatTrial_.phase == DefeatPhase::kDie;
    if (!keepPlayerAlive_ || dying || !runData->IsRunActive()) {
        return;
    }
    // 大きな一撃で一気に0にならないよう、半分を切った所で戻す
    if (runData->GetHp() * kKeepAliveHpDivisor <= runData->GetMaxHp()) {
        runData->Heal(runData->GetMaxHp());
    }
}

/** @brief 新しく試した場所だけを報酬にするため累計を返す */
size_t GameSmokeTest::GetAgentHotspotCount() const {
    return agentHotspots_.size();
}

/** @brief 判断の合間に通った場所も報酬に含める */
void GameSmokeTest::RecordAgentHotspots() {
    if (GetCurrentSceneName() != kGameplaySceneName || IsChangingScene()) {
        return;
    }
    const auto* editor = StageEditor::GetActive();
    const auto* player = PlayerBridge::GetInstance()->Get();
    if (!editor || !player) {
        return;
    }

    const auto pos = player->GetPosition();
    const auto body = player->GetCollider().aabb;
    const float ahead = pos.x + kFloorAhead * player->GetLastDirX();
    const bool grounded = player->IsOnGround();
    const bool rising = !grounded && player->GetFrameDisplacement().y > kNoVerticalTravel;
    bool wallAir = false;
    bool ceiling = false;
    bool floorAhead = false;
    for (const auto& box : editor->GetTerrainColliders()) {
        if (body.max.z < box.min.z || body.min.z > box.max.z) {
            continue;
        }
        if (grounded) {
            floorAhead = floorAhead || (ahead >= box.min.x && ahead <= box.max.x &&
                box.max.y <= body.min.y + kFootTolerance && box.max.y >= body.min.y - kFloorDepth);
            continue;
        }
        if (box.max.y > body.min.y + kFootTolerance && box.min.y < body.max.y) {
            wallAir = wallAir || (box.max.x <= pos.x && body.min.x - box.max.x <= kHotspotTouch)
                || (box.min.x >= pos.x && box.min.x - body.max.x <= kHotspotTouch);
        }
        ceiling = ceiling || (rising && box.min.x < body.max.x && box.max.x > body.min.x &&
            box.min.y >= body.max.y && box.min.y <= body.max.y + kHotspotTouch);
    }

    const auto& level = editor->GetLevelPath();
    const bool ledge = grounded && !floorAhead;
    if (wallAir || ceiling || ledge) {
        const int cellX = static_cast<int>(std::floor(pos.x / kHotspotCellSize));
        const int cellY = static_cast<int>(std::floor(pos.y / kHotspotCellSize));
        const std::string cell = "@" + level + ":" + std::to_string(cellX) + "," + std::to_string(cellY);
        if (wallAir) {
            agentHotspots_.insert("wall_air" + cell);
        }
        if (ceiling) {
            agentHotspots_.insert("ceiling" + cell);
        }
        if (ledge) {
            agentHotspots_.insert("ledge" + cell);
        }
    }
    editor->ForEachActivePlacement([&](const std::string& name, const Vector3& position) {
        const Vector3 delta = Subtract(position, pos);
        if (Dot(delta, delta) <= kHotspotObjectReach * kHotspotObjectReach) {
            agentHotspots_.insert("object@" + level + ":" + name);
        }
    });
}

/** @brief エージェントに渡す状態の名前を観測と同じ順で返す */
std::vector<std::string> GameSmokeTest::GetAgentStateNames() const {
    return { "横位置", "高さ", "横速度", "縦速度", "接地", "体力割合", "敵との横距離", "敵との縦距離",
        "敵の体力割合", "近くの敵数", "左壁距離", "右壁距離", "前方の床", "武器種類", "武器本数",
        "コンボ段", "覚醒ゲージ", "覚醒中", "ボス戦中" };
}

/** @brief ステージを遊んでいる時だけ戦闘と地形を観測する */
void GameSmokeTest::ObserveAgentState(std::vector<float>& out) const {
    out.clear();
    if (GetCurrentSceneName() != kGameplaySceneName || IsChangingScene()) {
        return;
    }
    const auto* editor = StageEditor::GetActive();
    const auto* player = PlayerBridge::GetInstance()->Get();
    if (!editor || !player) {
        return;
    }
    const auto pos = player->GetPosition();
    const auto stage = StagePosition(*editor, pos);
    const auto travel = player->GetFrameDisplacement();
    float nearest = (std::numeric_limits<float>::max)();
    float enemyX = 0.0f, enemyY = 0.0f, enemyHp = 0.0f, nearby = 0.0f;
    const auto* run = RunData::GetInstance();
    bool boss = run->IsFinalBossPending();
    for (const auto& ref : editor->GetCombatEnemies()) {
        if (!ref.enemy || ref.enemy->IsDefeated()) {
            continue;
        }
        const auto target = ref.enemy->GetPosition();
        const float dx = target.x - pos.x, dy = target.y - pos.y;
        const float dz = target.z - pos.z;
        const float squared = dx * dx + dy * dy + dz * dz;
        boss = boss || (ref.isStageBoss && squared <= kBossBattleRange * kBossBattleRange);
        if (squared <= kEnemyReach * kEnemyReach) {
            ++nearby;
        }
        if (squared < nearest) {
            nearest = squared;
            enemyX = std::clamp(dx / kEnemyReach, -1.0f, 1.0f);
            enemyY = std::clamp(dy / kEnemyReach, -1.0f, 1.0f);
            enemyHp = Fraction(static_cast<float>(ref.enemy->GetHp()), 0.0f, static_cast<float>(ref.enemy->GetMaxHp()));
        }
    }
    float left = kWallReach, right = kWallReach;
    bool floor = false;
    const float ahead = pos.x + kFloorAhead * player->GetLastDirX();
    const auto body = player->GetCollider().aabb;
    for (const auto& box : editor->GetTerrainColliders()) {
        if (body.max.z < box.min.z || body.min.z > box.max.z) {
            continue;
        }
        if (box.max.y > body.min.y + kFootTolerance && box.min.y < body.max.y) {
            if (box.max.x <= pos.x) {
                left = (std::min)(left, (std::max)(0.0f, body.min.x - box.max.x));
            }
            if (box.min.x >= pos.x) {
                right = (std::min)(right, (std::max)(0.0f, box.min.x - body.max.x));
            }
        }
        floor = floor || (ahead >= box.min.x && ahead <= box.max.x &&
            box.max.y <= body.min.y + kFootTolerance && box.max.y >= body.min.y - kFloorDepth);
    }
    const auto* weapons = WeaponManager::GetInstance();
    float count = 0.0f;
    for (int slot = 0; slot <= WeaponManager::kBossSlot; ++slot) {
        if (weapons->GetSlotWeaponIndex(slot) >= 0) {
            ++count;
        }
    }
    out = { stage.x, stage.y, std::clamp(travel.x / kFrameTravel, -1.0f, 1.0f),
        std::clamp(travel.y / kFrameTravel, -1.0f, 1.0f), static_cast<float>(player->IsOnGround()),
        Fraction(static_cast<float>(run->GetHp()), 0.0f, static_cast<float>(run->GetMaxHp())),
        enemyX, enemyY, enemyHp, Fraction(nearby, 0.0f, kNearbyEnemyLimit), left / kWallReach, right / kWallReach,
        static_cast<float>(floor), weapons->HasEquippedWeapon() ? static_cast<float>(weapons->GetCurrent().type) / kWeaponTypeCount : 0.0f,
        count / (WeaponManager::kSlotCount + 1), Fraction(static_cast<float>(player->GetComboStep()), 0.0f, static_cast<float>(player->GetComboMax())),
        player->GetAwakenGauge(), static_cast<float>(player->IsAwakened()), static_cast<float>(boss) };
}

/** @brief ステージの左端から右端までの進み具合を返す */
float GameSmokeTest::GetAgentProgress() const {
    if (GetCurrentSceneName() != kGameplaySceneName || IsChangingScene()) {
        return 0.0f;
    }
    const auto* editor = StageEditor::GetActive();
    const auto* player = PlayerBridge::GetInstance()->Get();
    return editor && player ? StagePosition(*editor, player->GetPosition()).x : 0.0f;
}

/** @brief 同時押しと連続入力を含む操作を返す */
std::vector<SmokeTestAgentAction> GameSmokeTest::GetAgentActions() const {
    return {
        { "左へ歩く", { { "A" } }, kWalkFrames, kReleaseFrames },
        { "右へ歩く", { { "D" } }, kWalkFrames, kReleaseFrames },
        { "ジャンプ", { { "W" } }, kPressFrames, kReleaseFrames },
        { "攻撃", { { "L" } }, kPressFrames, kReleaseFrames },
        { "打ち上げ", { { "S", "L" } }, kPressFrames, kReleaseFrames },
        { "空中攻撃", { { "W" }, { "L" } }, kPressFrames, kReleaseFrames },
        { "回避", { { "I" } }, kPressFrames, kReleaseFrames },
        { "固有技", { { "Space" } }, kPressFrames, kReleaseFrames },
        { "武器を奪う", { { "J" } }, kPressFrames, kReleaseFrames },
        { "持ち替え", { { "2" } }, kPressFrames, kReleaseFrames },
        { "投げ", { { "LShift" } }, kPressFrames, kReleaseFrames },
        { "覚醒", { { "R" } }, kPressFrames, kReleaseFrames },
        { "フィニッシャー", { { "F" } }, kPressFrames, kReleaseFrames }
    };
}

} // namespace engine::game
