/**
 * @file EnemyBodyTuning.cpp
 * @brief 人型の敵の体を選ぶ表の読み込みと、体ごとのアニメ・骨の並びの使い回し
 */
#include "EnemyBodyTuning.h"
#include "EngineContext.h"
#include "JsonFieldTable.h"
#include "JsonHelper.h"
#include "Logger.h"
#include "ModelCommon.h"
#include "ModelManager.h"
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace engine::game::enemyBody {
namespace {
constexpr const char* kPath = "Resources/Config/enemy_bodies.json";
constexpr const char* kKnightId = "knight"; // 表が読めない時や、名前の無い体を指した時に使う体
constexpr const char* kKnightDirectory = "Resources/Knight/glTF"; // 騎士の模型のフォルダ
constexpr const char* kKnightFile = "KnightCharacter.gltf"; // 騎士の模型
constexpr const char* kKnightTexture = "Resources/Knight/OBJ/KnightCharacterPalette.png"; // 騎士に貼る画像
constexpr const char* kKnightShape = "Resources/Knight/OBJ/KnightCharacter.obj"; // 騎士の休みの姿勢の形
constexpr const char* kKnightIdle = "Idle_swordRight"; // 騎士の待機のアニメ
constexpr const char* kKnightRun = "Run_swordRight"; // 騎士の走りのアニメ
constexpr const char* kKnightAttack = "Run_swordAttack"; // 騎士の攻撃のアニメ

/** @brief 読み込んだ表 */
struct BodyTable {
    std::unordered_map<std::string, EnemyBodyDef> bodies; ///< 体の名前 → 体
    std::unordered_map<std::string, EnemyBodyDef> weapons; ///< 武器の名前 → アニメを武器に合わせた体
    EnemyBodyDef boss; ///< ステージのボスの体（idが空なら武器の体をそのまま使う）
    std::unordered_map<std::string, std::string> motionAnimations; ///< 騎士のアニメの名前 → 騎士でない体のアニメの名前
};

/** @brief 表が読めない時の騎士の模型 */
EnemyBodyDef KnightFallback() {
    EnemyBodyDef body;
    body.id = kKnightId;
    body.directory = kKnightDirectory;
    body.file = kKnightFile;
    body.texture = kKnightTexture;
    body.shape = kKnightShape;
    body.knightMotions = true;
    body.idle = kKnightIdle;
    body.run = kKnightRun;
    body.attack = kKnightAttack;
    return body;
}

/** @brief 体の欄の項目 */
constexpr JsonField<EnemyBodyDef> kBodyFields[] = {
    { nullptr, "directory", &EnemyBodyDef::directory },
    { nullptr, "file", &EnemyBodyDef::file },
    { nullptr, "texture", &EnemyBodyDef::texture },
    { nullptr, "shape", &EnemyBodyDef::shape },
    { nullptr, "scale", &EnemyBodyDef::scale },
    { nullptr, "weaponScale", &EnemyBodyDef::weaponScale },
    { nullptr, "knightMotions", &EnemyBodyDef::knightMotions },
    { nullptr, "idle", &EnemyBodyDef::idle },
    { nullptr, "run", &EnemyBodyDef::run },
    { nullptr, "attack", &EnemyBodyDef::attack },
};

/** @brief 体の欄を読む（書いていない所はbaseのまま） */
EnemyBodyDef ReadBody(const nlohmann::json& entry, EnemyBodyDef base) {
    ReadJsonFields(entry, kBodyFields, base);
    return base;
}

/** @brief 武器やボスの欄を読む（bodyで体を選び、アニメだけ上書きできる） */
EnemyBodyDef ReadUse(const nlohmann::json& entry, const BodyTable& table) {
    const std::string bodyId = entry.value("body", std::string(kKnightId));
    const auto found = table.bodies.find(bodyId);
    if (found == table.bodies.end()) {
        Logger::LogWarning(std::string("enemy_bodies.json: 体 ") + bodyId + " がありません、騎士にします");
        return KnightFallback();
    }
    return ReadBody(entry, found->second);
}

/** @brief ファイルから表を読む */
BodyTable LoadTable() {
    BodyTable table;
    table.bodies[kKnightId] = KnightFallback();
    const nlohmann::json root = JsonHelper::Load(kPath);
    if (!root.is_object()) {
        Logger::LogWarning(std::string(kPath) + " が読めません、敵の体はすべて騎士にします");
        return table;
    }
    if (root.contains("bodies") && root["bodies"].is_object()) {
        for (const auto& [id, entry] : root["bodies"].items()) {
            EnemyBodyDef body = ReadBody(entry, EnemyBodyDef {});
            body.id = id;
            table.bodies[id] = body;
        }
    }
    if (root.contains("weapons") && root["weapons"].is_object()) {
        for (const auto& [weapon, entry] : root["weapons"].items()) {
            table.weapons[weapon] = ReadUse(entry, table);
        }
    }
    if (root.contains("boss") && root["boss"].is_object()) {
        table.boss = ReadUse(root["boss"], table);
    }
    if (root.contains("motionAnimations") && root["motionAnimations"].is_object()) {
        for (const auto& [knightName, bodyName] : root["motionAnimations"].items()) {
            if (bodyName.is_string()) {
                table.motionAnimations[knightName] = bodyName.get<std::string>();
            }
        }
    }
    return table;
}

/** @brief 読み込み済みの表（初回と読み直しの時に読む） */
BodyTable& Table() {
    static BodyTable sTable = LoadTable();
    return sTable;
}

/** @brief 読み込んだアニメ（モデルのパス｜名前 → アニメ、敵どうしで使い回す） */
std::unordered_map<std::string, engine::graphics::Animation>& AnimationCache() {
    static std::unordered_map<std::string, engine::graphics::Animation> sCache;
    return sCache;
}
} // namespace

/** @brief 武器とボスかどうかから使う体を選ぶ（表に無ければ騎士の模型） */
const EnemyBodyDef& Choose(WeaponType weapon, bool stageBoss) {
    const BodyTable& table = Table();
    if (stageBoss && !table.boss.directory.empty()) {
        return table.boss;
    }
    const auto found = table.weapons.find(WeaponTypeName(weapon));
    if (found != table.weapons.end()) {
        return found->second;
    }
    return table.bodies.at(kKnightId);
}

/** @brief 名前の体の設定を返す（表に無ければnullptr） */
const EnemyBodyDef* Find(const std::string& id) {
    const BodyTable& table = Table();
    const auto found = table.bodies.find(id);
    return found != table.bodies.end() ? &found->second : nullptr;
}

/** @brief 体のアニメを名前で読み込む（一度読んだものは使い回す） */
const engine::graphics::Animation& LoadAnimation(const EnemyBodyDef& body, const std::string& name) {
    const std::string key = body.ModelPath() + "|" + name;
    auto& cache = AnimationCache();
    const auto found = cache.find(key);
    if (found != cache.end()) {
        return found->second;
    }
    return cache.emplace(key, engine::graphics::LoadAnimationFile(body.directory, body.file, name)).first->second;
}

/** @brief ボスの技の動きが指定した騎士のアニメの名前を、その体のアニメで探す（無ければnullptr） */
const engine::graphics::Animation* FindMotionAnimation(const EnemyBodyDef& body, const std::string& knightName) {
    if (body.knightMotions) {
        return nullptr;
    }
    const auto& map = Table().motionAnimations;
    const auto found = map.find(knightName);
    if (found == map.end()) {
        return nullptr;
    }
    return &LoadAnimation(body, found->second);
}

/** @brief 体の骨の並びを読み込む（一度読んだものは使い回す） */
engine::graphics::Skeleton CreateSkeleton(const EnemyBodyDef& body) {
    static std::unordered_map<std::string, engine::graphics::Node> sHierarchies;
    const std::string key = body.ModelPath();
    auto found = sHierarchies.find(key);
    if (found == sHierarchies.end()) {
        found = sHierarchies.emplace(key, engine::graphics::LoadNodeHierarchyFromFile(body.directory, body.file)).first;
    }
    return engine::graphics::Skeleton::Create(found->second);
}

/** @brief 技の動きで使う読み替え先のアニメを全部読んでおく */
void PreloadMotionAnimations(const EnemyBodyDef& body) {
    if (body.knightMotions) {
        return;
    }
    for (const auto& [knightName, bodyName] : Table().motionAnimations) {
        LoadAnimation(body, bodyName);
    }
}

/** @brief 体1つぶんのモデル・骨の並び・アニメを読んでおく */
void PreloadBody(engine::graphics::ModelCommon* modelCommon, const EnemyBodyDef& body) {
    engine::Services().models->GetOrLoad(modelCommon, body.shape, body.texture);
    engine::Services().models->GetOrLoadSkinned(modelCommon->GetDxCommon(), body.ModelPath(), body.texture);
    CreateSkeleton(body);
    LoadAnimation(body, body.idle);
    LoadAnimation(body, body.run);
    LoadAnimation(body, body.attack);
    PreloadMotionAnimations(body);
}

/** @brief 表の武器とボスが使う体を、モデル・骨の並び・アニメまで全部読んでおく（一度読んだ体は飛ばす） */
void PreloadAll(engine::graphics::ModelCommon* modelCommon) {
    if (!modelCommon) {
        return;
    }
    // 武器ごとの欄はアニメだけ違う同じ体もあるので、体とアニメの組で覚える
    static std::unordered_set<std::string> sLoaded;
    std::vector<const EnemyBodyDef*> uses;
    for (const auto& [weapon, body] : Table().weapons) {
        uses.push_back(&body);
    }
    if (!Table().boss.directory.empty()) {
        uses.push_back(&Table().boss);
    }
    for (const EnemyBodyDef* body : uses) {
        // 騎士の模型の技のアニメは敵の側で読むので、ここでは騎士でない体だけ読む
        if (body->knightMotions) {
            continue;
        }
        const std::string key = body->ModelPath() + "|" + body->idle + "|" + body->run + "|" + body->attack;
        if (!sLoaded.insert(key).second) {
            continue;
        }
        PreloadBody(modelCommon, *body);
    }
}

/** @brief 表を読み直す（次に生成する敵から効く） */
void Reload() {
    Table() = LoadTable();
}

} // namespace engine::game::enemyBody
