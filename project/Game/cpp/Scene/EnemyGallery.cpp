/**
 * @file EnemyGallery.cpp
 * @brief トレーニングの奥にある敵の見本のエリアの実装
 */
#include "EnemyGallery.h"
#include "Audio.h"
#include "BossBattleDirector.h"
#include "Camera.h"
#include "EnemyEffectLibrary.h"
#include "EnemyEntity.h"
#include "FontRenderer.h"
#include "GameActions.h"
#include "GameConstants.h"
#include "HitEffectLibrary.h"
#include "Input.h"
#include "JsonFieldTable.h"
#include "MonsterTraitTuning.h"
#include "Object3d.h"
#include "Player.h"
#include "SceneShared.h"
#include "StageEditor.h"
#include "StringUtility.h"
#include "UiTheme.h"
#include "Weapon.h"
#include <algorithm>
#include <cmath>

namespace engine::game {
namespace {

/** @brief 見本のエリアの調整値 */
struct GalleryTuning {
    float entryPortalX = 3.0f; ///< トレーニング側の、見本のエリアへ行くポータルの横位置
    float entryArrivalX = 5.5f; ///< 見本のエリアから戻った時に立つ横位置（ポータルから少し離して続けて通らないように）
    float returnPortalX = 43.0f; ///< 見本のエリア側の、トレーニングへ戻るポータルの横位置
    float returnArrivalX = 46.0f; ///< 見本のエリアへ来た時に立つ横位置
    float splitX = 34.0f; ///< これより左がトレーニング、右が見本のエリア（カメラが映す地形を分ける）
    float groundY = 0.4f; ///< ポータルとプレイヤーを立たせる高さ
    float portalProximity = 2.0f; ///< ポータルにこれより近いと通れる
    float labelHeight = 2.2f; ///< ふつうの敵の名前を足元からどれだけ上に出すか
    float bossLabelHeight = 4.2f; ///< ボスの名前を足元からどれだけ上に出すか（体が大きいので高め）
    float portalLabelHeight = 3.0f; ///< ポータルの案内を出す高さ
    float labelScale = 1.0f; ///< 名前の文字の大きさ
    float poseSeconds = 2.0f; ///< 構え・咆哮・ひるみを見せる長さ
    float windupSeconds = 0.9f; ///< 技の身構えを見せる長さ
    float actionSeconds = 1.0f; ///< 技の動いている間を見せる長さ
    float recoverSeconds = 0.9f; ///< 技の後の隙を見せる長さ
    std::map<std::string, std::wstring> moveLabels; ///< 技の名前から画面に出す名前
    std::map<std::string, std::wstring> enemyLabels; ///< 配置物の名前から画面に出す名前（モンスターや回復役のように武器の名前では呼べない敵）
};

constexpr const char* kPath = "Resources/Config/enemy_gallery.json";
constexpr const char* kMoveLabelsKey = "moveLabels";
constexpr const char* kEnemyLabelsKey = "enemyLabels";
constexpr JsonField<GalleryTuning> kFields[] = {
    { nullptr, "entryPortalX", &GalleryTuning::entryPortalX },
    { nullptr, "entryArrivalX", &GalleryTuning::entryArrivalX },
    { nullptr, "returnPortalX", &GalleryTuning::returnPortalX },
    { nullptr, "returnArrivalX", &GalleryTuning::returnArrivalX },
    { nullptr, "splitX", &GalleryTuning::splitX },
    { nullptr, "groundY", &GalleryTuning::groundY },
    { nullptr, "portalProximity", &GalleryTuning::portalProximity },
    { nullptr, "labelHeight", &GalleryTuning::labelHeight },
    { nullptr, "bossLabelHeight", &GalleryTuning::bossLabelHeight },
    { nullptr, "portalLabelHeight", &GalleryTuning::portalLabelHeight },
    { nullptr, "labelScale", &GalleryTuning::labelScale },
    { nullptr, "poseSeconds", &GalleryTuning::poseSeconds },
    { nullptr, "windupSeconds", &GalleryTuning::windupSeconds },
    { nullptr, "actionSeconds", &GalleryTuning::actionSeconds },
    { nullptr, "recoverSeconds", &GalleryTuning::recoverSeconds },
};

// 構え・咆哮・ひるみは区切りが1つだけの動きなので、技と分けて扱う
constexpr const char* kStanceMove = "stance";
constexpr const char* kRoarMove = "roar";
constexpr const char* kStaggerMove = "stagger";

constexpr Vector4 kPortalColor = { 0.4f, 1.0f, 0.6f, 0.8f }; // 作る時の色（光り方はトレーニングのポータルと同じ処理が毎フレーム塗り直す）
constexpr float kLabelMargin = 80.0f; // 画面の端からこれだけ外までは名前を出す（端で急に消えないように）
constexpr float kHalf = 0.5f; // 文字の幅の半分だけ左へずらして真ん中にそろえる
constexpr float kSecondLineGap = 26.0f; // 2行目（ボスの技の名前）を1行目からどれだけ下げるか
constexpr const wchar_t* kEnemySuffix = L"の敵"; // ふつうの敵の名前の後ろに付ける
constexpr const wchar_t* kBossSuffix = L"のボス"; // ボスの名前の後ろに付ける
constexpr const wchar_t* kToGallery = L"[ {Interact} ] 敵の見本へ";
constexpr const wchar_t* kToTraining = L"[ {Interact} ] トレーニングへ戻る";
constexpr float kFirstActionDelay = 1.0f; // 近づいてから最初の個性の動きまでの最短の秒数（本編と同じ）
constexpr float kWarningPulseSeconds = 0.15f; // 身構えている間に輪を出す間隔（本編と同じ）
constexpr float kSwoopTargetHeight = 0.4f; // 急降下でプレイヤーの足元からこの高さを狙う（本編と同じ）

/** @brief JSONの名前の表を、画面に出す文字の表として読む（無い・形が違う時は空のまま） */
std::map<std::string, std::wstring> ReadLabels(const nlohmann::json& root, const char* key) {
    std::map<std::string, std::wstring> labels;
    if (!root.is_object() || !root.contains(key) || !root[key].is_object()) {
        return labels;
    }
    for (const auto& [name, label] : root[key].items()) {
        if (label.is_string()) {
            labels[name] = StringUtility::ConvertString(label.get<std::string>());
        }
    }
    return labels;
}

/** @brief 初回に読んだ調整値を返す */
const GalleryTuning& Tuning() {
    static const GalleryTuning kTuning = [] {
        const nlohmann::json root = JsonHelper::Load(kPath);
        GalleryTuning tuning = ReadJsonFields(root, kFields);
        tuning.moveLabels = ReadLabels(root, kMoveLabelsKey);
        tuning.enemyLabels = ReadLabels(root, kEnemyLabelsKey);
        return tuning;
    }();
    return kTuning;
}

/** @brief 武器の画面に出す名前 */
std::wstring WeaponLabel(WeaponType type) {
    for (const NamedWeaponType& entry : kWeaponTypeNames) {
        if (entry.type == type) {
            return entry.label;
        }
    }
    return {};
}

/** @brief ワールドの点の上に、真ん中にそろえた影付きの文字を積む（画面の外なら積まない、withPlateなら後ろに板を敷く） */
void QueueCenteredLabel(FontRenderer& font, const engine::graphics::Camera& camera, float worldX, float worldY,
    const std::wstring& text, float yOffset, const Vector4& color, bool withPlate = false) {
    const Vector3& cam = camera.GetTranslate();
    float sx = 0.0f;
    float sy = 0.0f;
    sceneShared::WorldToScreen(worldX, worldY, cam.x, cam.y, sx, sy);
    if (sx < -kLabelMargin || sx > gameConstants::kScreenWidth + kLabelMargin) {
        return;
    }
    const float scale = Tuning().labelScale;
    if (withPlate) {
        uiDraw::Label(font, text, sx, sy + yOffset, scale, color, uiDraw::Align::kCenter);
        return;
    }
    const float width = FontRenderer::MeasureStringW(text, scale).x;
    uiDraw::ShadowText(font, text, sx - width * kHalf, sy + yOffset, scale, color);
}

} // namespace

/** @brief エリアの入口と出口のポータルを、トレーニングのポータルの並びへ足す（光り方はトレーニングのポータルと同じになる） */
void EnemyGallery::Initialize(engine::graphics::ModelCommon* modelCommon, std::vector<WarpCrystalPortal>& portals) {
    const GalleryTuning& tune = Tuning();
    portals.emplace_back().Initialize(modelCommon, { tune.entryPortalX, tune.groundY, 0.0f }, kPortalColor);
    portals.emplace_back().Initialize(modelCommon, { tune.returnPortalX, tune.groundY, 0.0f }, kPortalColor);
}

/** @brief 行き来とふつうの敵とボスの見本を順に1フレーム進める */
void EnemyGallery::Update(Player& player, engine::Input* input, engine::Audio* audio, StageEditor& stage,
    engine::graphics::ParticleManager* particles, float dt) {
    UpdatePortals(player, input, audio);
    UpdateEnemies(player, stage, particles, dt);
    UpdateBosses(player, stage, dt);
}

/** @brief 見本の敵に本編と同じ予告と攻撃の演出を出させる（当たりは出さない） */
void EnemyGallery::UpdateEnemies(const Player& player, StageEditor& stage, engine::graphics::ParticleManager* particles, float dt) {
    if (particles == nullptr) {
        return;
    }
    const Vector3& playerPos = player.GetPosition();
    const HitEffectPlayer fx(particles, nullptr, &rng_);
    const auto& visuals = HitEffectLibrary::GetInstance()->SceneParticles();
    for (const CombatEnemyRef& ref : stage.GetCombatEnemies()) {
        if (ref.isStageBoss || ref.enemy == nullptr) {
            continue;
        }
        EnemyEntity& enemy = *ref.enemy;
        gamePlayScene::MonsterTraitState& state = traits_[ref.instanceId];
        if (enemy.IsDefeated()) {
            if (state.phase != gamePlayScene::MonsterTraitState::Phase::kIdle) {
                enemy.SetScripted(false);
            }
            state = {};
            continue;
        }
        const Vector3 epos = enemy.GetPosition();
        // 予備動作に入った瞬間の足元の輪と頭上の印
        if (enemy.JustStartedTelegraph()) {
            fx.Ring("enemy_telegraph", epos);
            fx.Particle("enemy_telegraph_mark", epos);
        }
        // 振った瞬間の軌跡と、種類ごとの粒（当たりは出さない）
        if (enemy.JustFiredAttack() && enemy.IsMeleeAttacker()) {
            const float dirX = sceneShared::SignOf(playerPos.x - epos.x);
            const Vector3 swingCenter = { epos.x + dirX * enemy.GetMeleeReach() * kHalf, epos.y + visuals.swingCenterHeight, 0.0f };
            fx.Slash("enemy_swing", swingCenter, dirX);
            EnemyEffectLibrary::EmitAttack({ particles, &rng_ }, EnemyEffectLibrary::KindOf(enemy), swingCenter, dirX);
            if (enemy.IsMonster()) {
                const MonsterTraitData& trait = MonsterTraitTuning::Get(enemy.GetMonsterKind());
                fx.SparksIfNamed(trait.attackSparks, swingCenter);
                fx.RingIfNamed(trait.attackRing, swingCenter);
                fx.SparksIfNamed(trait.attackDrops, swingCenter);
            }
        }
        if (!enemy.IsMonster()) {
            continue;
        }
        const MonsterTraitData& data = MonsterTraitTuning::Get(enemy.GetMonsterKind());
        if (enemy.JustLanded()) {
            fx.SparksIfNamed(data.landSparks, epos);
            fx.RingIfNamed(data.landRing, epos);
        }
        if (data.trait != MonsterTrait::kNone) {
            UpdateTrait(enemy, state, data, playerPos, particles, dt);
        }
    }
}

/** @brief 個性の動きの身構えを進める（時間が来たら演出を出し急降下だけ次の段階へ移す） */
void EnemyGallery::UpdateTraitTelegraph(EnemyEntity& enemy, gamePlayScene::MonsterTraitState& state, const MonsterTraitData& data, const Vector3& playerPos,
    engine::graphics::ParticleManager* particles, float dt) {
    const Vector3 epos = enemy.GetPosition();
    const HitEffectPlayer fx(particles, nullptr, &rng_);
    const bool reeling = enemy.IsInHitstun() || enemy.IsLaunched() || !enemy.IsVisible();
    if (reeling) {
        state.phase = gamePlayScene::MonsterTraitState::Phase::kIdle;
        state.timer = data.interval;
        return;
    }
    state.pulse -= dt;
    if (state.pulse <= 0.0f) {
        state.pulse = kWarningPulseSeconds;
        fx.Ring(data.warningRing, epos);
    }
    state.timer -= dt;
    if (state.timer > 0.0f) {
        return;
    }
    // 火を吐く・骨を投げるは口元の粒だけ出す（見本では弾を飛ばさない）
    const Vector3 mouth = { epos.x, epos.y + data.launchHeight, epos.z };
    fx.Sparks(data.actSparks, mouth);
    EnemyEffectLibrary::EmitAttack({ particles, &rng_ }, EnemyEffectLibrary::KindOf(enemy), mouth, sceneShared::SignOf(playerPos.x - epos.x));
    state.phase = gamePlayScene::MonsterTraitState::Phase::kIdle;
    state.timer = data.interval;
    if (data.trait == MonsterTrait::kSwoop) {
        state.from = epos;
        state.to = { playerPos.x, playerPos.y + kSwoopTargetHeight, epos.z };
        state.elapsed = 0.0f;
        state.phase = gamePlayScene::MonsterTraitState::Phase::kSwoopDown;
        enemy.SetScripted(true);
        enemy.SetScriptedFacing(state.to.x - state.from.x);
    }
}

namespace {
/** @brief 急降下して元の高さへ戻る動きを進める（のけぞったら途中でやめる） */
void UpdateSwoop(EnemyEntity& enemy, gamePlayScene::MonsterTraitState& state, const MonsterTraitData& data, float dt) {
    if (enemy.IsInHitstun()) {
        enemy.SetScripted(false);
        state.phase = gamePlayScene::MonsterTraitState::Phase::kIdle;
        state.timer = data.interval;
        return;
    }
    state.elapsed += dt;
    const bool down = state.phase == gamePlayScene::MonsterTraitState::Phase::kSwoopDown;
    const float seconds = down ? data.swoopSeconds : data.returnSeconds;
    const float t = seconds > 0.0f ? std::clamp(state.elapsed / seconds, 0.0f, 1.0f) : 1.0f;
    // 降りる時は加速し戻る時は減速する
    enemy.SetPosition(down ? Lerp(state.from, state.to, t * t) : Lerp(state.to, state.from, 1.0f - (1.0f - t) * (1.0f - t)));
    if (t < 1.0f) {
        return;
    }
    if (down) {
        state.phase = gamePlayScene::MonsterTraitState::Phase::kSwoopUp;
        state.elapsed = 0.0f;
        return;
    }
    enemy.SetScripted(false);
    state.phase = gamePlayScene::MonsterTraitState::Phase::kIdle;
    state.timer = data.interval;
}
} // namespace

/** @brief モンスター1体の個性の動きを段階ごとに進める */
void EnemyGallery::UpdateTrait(EnemyEntity& enemy, gamePlayScene::MonsterTraitState& state, const MonsterTraitData& data, const Vector3& playerPos,
    engine::graphics::ParticleManager* particles, float dt) {
    // 本編の個性の動き（GamePlayScene::UpdateMonsterTrait）と同じ流れ、見本では弾と当たりは出さず動きと演出だけを見せる
    const Vector3 epos = enemy.GetPosition();
    const HitEffectPlayer fx(particles, nullptr, &rng_);
    const bool reeling = enemy.IsInHitstun() || enemy.IsLaunched() || !enemy.IsVisible();
    switch (state.phase) {
    case gamePlayScene::MonsterTraitState::Phase::kIdle: {
        if (DistanceSquaredXY(playerPos, epos) > data.range * data.range) {
            state.timer = (std::max)(state.timer, kFirstActionDelay);
            return;
        }
        state.timer -= dt;
        if (state.timer > 0.0f || reeling || enemy.IsScripted()) {
            return;
        }
        if (data.trait == MonsterTrait::kHop) {
            enemy.Hop(sceneShared::SignOf(playerPos.x - epos.x), data.hopX, data.hopY);
            fx.SparksIfNamed(data.actSparks, epos);
            EnemyEffectLibrary::EmitAttack({ particles, &rng_ }, EnemyEffectLibrary::KindOf(enemy), epos, sceneShared::SignOf(playerPos.x - epos.x));
            state.timer = data.interval;
            return;
        }
        state.phase = gamePlayScene::MonsterTraitState::Phase::kTelegraph;
        state.timer = data.telegraphSeconds;
        state.pulse = 0.0f;
        enemy.FaceTowardX(playerPos.x);
        return;
    }
    case gamePlayScene::MonsterTraitState::Phase::kTelegraph:
        UpdateTraitTelegraph(enemy, state, data, playerPos, particles, dt);
        return;
    case gamePlayScene::MonsterTraitState::Phase::kSwoopDown:
    case gamePlayScene::MonsterTraitState::Phase::kSwoopUp:
        UpdateSwoop(enemy, state, data, dt);
        return;
    }
}

/** @brief 近くのポータルで決めるボタンが押されたら反対側のエリアへ移す */
void EnemyGallery::UpdatePortals(Player& player, engine::Input* input, engine::Audio* audio) {
    if (!input->TriggerAction(GameAction::kInteract)) {
        return;
    }
    const GalleryTuning& tune = Tuning();
    const float x = player.GetPosition().x;
    float arrivalX = 0.0f;
    if (std::abs(x - tune.entryPortalX) < tune.portalProximity) {
        arrivalX = tune.returnArrivalX;
    } else if (std::abs(x - tune.returnPortalX) < tune.portalProximity) {
        arrivalX = tune.entryArrivalX;
    } else {
        return;
    }
    if (audio) {
        audio->PlayMenuSelect();
    }
    player.SetPosition({ arrivalX, tune.groundY, 0.0f });
}

/** @brief 見本のボスに技を順に演じさせ今の姿勢を体へ掛ける */
void EnemyGallery::UpdateBosses(const Player& player, StageEditor& stage, float dt) {
    const float playerX = player.GetPosition().x;
    for (const CombatEnemyRef& ref : stage.GetCombatEnemies()) {
        if (!ref.isStageBoss || ref.enemy == nullptr) {
            continue;
        }
        const std::string boss = WeaponTypeName(ref.weaponType);
        auto [found, inserted] = bossDemos_.try_emplace(ref.instanceId);
        BossDemo& demo = found->second;
        if (inserted) {
            // 構え、ふだんの技、咆哮、ひるみの順に見せる（本編の第2段階の技はふだんの技の並べ替えなので省く）
            demo.moves.push_back(kStanceMove);
            const auto& profiles = BossBattleTuningStore::Get().profiles;
            if (const auto profile = profiles.find(boss); profile != profiles.end()) {
                demo.moves.insert(demo.moves.end(), profile->second.attacks.begin(), profile->second.attacks.end());
            }
            demo.moves.push_back(kRoarMove);
            demo.moves.push_back(kStaggerMove);
            demo.stage = BossMotionStage::kWindup;
            AdvanceStage(boss, demo);
        }
        demo.timer += dt;
        if (demo.timer >= StageSeconds(boss, demo.moves[demo.moveIndex], demo.stage)) {
            AdvanceStage(boss, demo);
        }
        BossMotionCue cue;
        cue.move = demo.moves[demo.moveIndex];
        cue.stage = demo.stage;
        const float seconds = StageSeconds(boss, cue.move, cue.stage);
        cue.progress = seconds > 0.0f ? (std::min)(demo.timer / seconds, 1.0f) : 1.0f;
        // 技は台本どおりに流して見ている人の方を向かせる（本編の進行役が選ぶ代わり）
        EnemyEntity& enemy = *ref.enemy;
        enemy.SetScripted(true);
        enemy.SetScriptedFacing(playerX >= enemy.GetPosition().x ? 1.0f : -1.0f);
        enemy.SetMotionFrame(demo.motion.Update(boss, cue, dt));
    }
}

/** @brief 技の区切りの長さを返す（動きが無い区切りは0） */
float EnemyGallery::StageSeconds(const std::string& boss, const std::string& move, BossMotionStage stage) const {
    const GalleryTuning& tune = Tuning();
    const bool singleStage = move == kStanceMove || move == kRoarMove || move == kStaggerMove;
    if (singleStage) {
        return stage == BossMotionStage::kAction ? tune.poseSeconds : 0.0f;
    }
    // 投げや叩きつけのように身構えの次がすぐ隙になる技は、動いている間の動きを持たないので飛ばす
    if (BossMotionLibrary::Get().Find(boss, move).Clip(stage).IsEmpty()) {
        return 0.0f;
    }
    switch (stage) {
    case BossMotionStage::kWindup:
        return tune.windupSeconds;
    case BossMotionStage::kAction:
        return tune.actionSeconds;
    case BossMotionStage::kRecover:
        return tune.recoverSeconds;
    }
    return 0.0f;
}

/** @brief 次の区切りへ進め技の終わりなら次の技へ移す */
void EnemyGallery::AdvanceStage(const std::string& boss, BossDemo& demo) const {
    // 長さ0の区切りは飛ばして全部の区切りが空でも止まらないよう、技を一巡したら打ち切る
    const size_t limit = demo.moves.size() * 3;
    for (size_t step = 0; step < limit; ++step) {
        demo.timer = 0.0f;
        if (demo.stage == BossMotionStage::kWindup) {
            demo.stage = BossMotionStage::kAction;
        } else if (demo.stage == BossMotionStage::kAction) {
            demo.stage = BossMotionStage::kRecover;
        } else {
            demo.stage = BossMotionStage::kWindup;
            demo.moveIndex = (demo.moveIndex + 1) % demo.moves.size();
        }
        if (StageSeconds(boss, demo.moves[demo.moveIndex], demo.stage) > 0.0f) {
            return;
        }
    }
}

/** @brief 技の名前を画面に出す名前へ直す（表に無ければそのまま） */
std::wstring EnemyGallery::MoveLabel(const std::string& move) const {
    const auto& labels = Tuning().moveLabels;
    const auto found = labels.find(move);
    return found != labels.end() ? found->second : StringUtility::ConvertString(move);
}

/** @brief カメラが離れたもう片方のエリアまで映さないようプレイヤーのいる側の地形だけを返す */
std::vector<AABB> EnemyGallery::AreaSolids(const std::vector<AABB>& solids, float playerX) const {
    const float split = Tuning().splitX;
    const bool inGallery = playerX >= split;
    std::vector<AABB> result;
    for (const AABB& box : solids) {
        const float centerX = (box.min.x + box.max.x) * kHalf;
        if ((centerX >= split) == inGallery) {
            result.push_back(box);
        }
    }
    return result;
}

/** @brief 画面に映っている見本の敵の名前と近くのポータルの案内を積む */
void EnemyGallery::QueueText(FontRenderer& font, const engine::graphics::Camera& camera, const engine::Input& input,
    StageEditor& stage, float playerX) const {
    const GalleryTuning& tune = Tuning();
    const UiTheme& theme = Theme();
    // ポータルの案内は近くにいる時だけ
    if (std::abs(playerX - tune.entryPortalX) < tune.portalProximity) {
        QueueCenteredLabel(font, camera, tune.entryPortalX, tune.groundY + tune.portalLabelHeight, input.ExpandPrompts(kToGallery), 0.0f, theme.accent, true);
    }
    if (std::abs(playerX - tune.returnPortalX) < tune.portalProximity) {
        QueueCenteredLabel(font, camera, tune.returnPortalX, tune.groundY + tune.portalLabelHeight, input.ExpandPrompts(kToTraining), 0.0f, theme.accent, true);
    }
    if (playerX < tune.splitX) {
        return;
    }
    for (const CombatEnemyRef& ref : stage.GetCombatEnemies()) {
        if (ref.enemy == nullptr) {
            continue;
        }
        const Vector3 position = ref.enemy->GetPosition();
        const std::wstring weapon = WeaponLabel(ref.weaponType);
        if (!ref.isStageBoss) {
            // 表に名前があればそれを使い、無ければ持っている武器で呼ぶ
            const auto named = tune.enemyLabels.find(ref.name);
            const std::wstring label = named != tune.enemyLabels.end() ? named->second : weapon + kEnemySuffix;
            QueueCenteredLabel(font, camera, position.x, position.y + tune.labelHeight, label, 0.0f, theme.info);
            continue;
        }
        const float labelY = position.y + tune.bossLabelHeight;
        QueueCenteredLabel(font, camera, position.x, labelY, weapon + kBossSuffix, 0.0f, theme.info);
        if (const auto demo = bossDemos_.find(ref.instanceId); demo != bossDemos_.end()) {
            QueueCenteredLabel(font, camera, position.x, labelY, MoveLabel(demo->second.moves[demo->second.moveIndex]), kSecondLineGap, theme.accent);
        }
    }
}

} // namespace engine::game
