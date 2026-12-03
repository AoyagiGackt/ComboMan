/**
 * @file ComboMotion.cpp
 * @brief ComboMotionのキー補間、クリップの編集操作、JSONの読み書き、ポーズレイヤーへの受け渡しを実装するファイル
 */
#include "ComboMotion.h"
#include "GameConstants.h"
#include "JsonHelper.h"
#include "Skeleton.h"
#include <algorithm>
#include <cmath>
#include <exception>
using engine::graphics::PoseLayerRotation;
using engine::graphics::PoseLayerTranslation;
using engine::graphics::Skeleton;

namespace engine::game {
namespace {

constexpr const char* kMotionPath = "Resources/Config/combo_motion.json";
constexpr int kSchemaVersion = 1;
constexpr size_t kVector3Size = 3;
constexpr float kMinKeySpan = 1.0e-4f; // 同じ時刻に重なったキーで0除算しないための下限

/** @brief 度で表したオイラー角を正規化したクォータニオンへ変換する */
Quaternion EulerDegToQuaternion(const Vector3& eulerDeg) {
    return MakeRotateXYZQuaternion({ eulerDeg.x * gameConstants::kDegToRad,
        eulerDeg.y * gameConstants::kDegToRad, eulerDeg.z * gameConstants::kDegToRad });
}

/** @brief 時刻を挟む2つのキーと、その間の割合を求める（範囲外は端のキー同士で割合0） */
template<class Key>
void FindSegment(const std::vector<Key>& keys, float time, float minSpan, const Key*& outA, const Key*& outB, float& outT) {
    if (time <= keys.front().time) {
        outA = outB = &keys.front();
        outT = 0.0f;
        return;
    }
    if (time >= keys.back().time) {
        outA = outB = &keys.back();
        outT = 0.0f;
        return;
    }
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        if (time <= keys[i + 1].time) {
            outA = &keys[i];
            outB = &keys[i + 1];
            const float span = (std::max)(keys[i + 1].time - keys[i].time, minSpan);
            outT = (time - keys[i].time) / span;
            return;
        }
    }
    outA = outB = &keys.back();
    outT = 0.0f;
}

/** @brief キー列の指定成分を線形補間し、空なら零ベクトルを返す */
template<class Key>
Vector3 EvaluateVector(const std::vector<Key>& keys, float time, Vector3 Key::*value, float minSpan) {
    if (keys.empty()) {
        return {};
    }
    const Key* a = nullptr;
    const Key* b = nullptr;
    float t = 0.0f;
    FindSegment(keys, time, minSpan, a, b, t);
    return Lerp(a->*value, b->*value, t);
}

/** @brief キーを時刻順に並べる */
template<class Key>
void SortByTime(std::vector<Key>& keys) {
    std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) {
        return a.time < b.time;
    });
}

/** @brief Vector3 を3要素のJSON配列へ変換する */
nlohmann::json ToJson(const Vector3& v) {
    return nlohmann::json::array({ v.x, v.y, v.z });
}

/** @brief 有限の数値なら取り出す */
bool FiniteNumberFromJson(const nlohmann::json& j, float& out) {
    if (!j.is_number()) {
        return false;
    }
    out = j.get<float>();
    return std::isfinite(out);
}

/** @brief 3要素のJSON配列から Vector3 を読む（形が違えば false） */
bool Vector3FromJson(const nlohmann::json& j, Vector3& out) {
    if (!j.is_array() || j.size() != kVector3Size) {
        return false;
    }
    return FiniteNumberFromJson(j[0], out.x) && FiniteNumberFromJson(j[1], out.y) && FiniteNumberFromJson(j[2], out.z);
}

/** @brief 指定の配列から時刻とベクトルを読み、読めたキーを時刻順に並べる */
template<class Key>
void ReadKeys(const nlohmann::json& track, const char* arrayName, const char* valueName,
    Vector3 Key::*value, std::vector<Key>& keys) {
    const auto array = track.find(arrayName);
    if (array == track.end() || !array->is_array()) {
        return;
    }
    for (const auto& item : *array) {
        const auto time = item.find("t");
        const auto vector = item.find(valueName);
        Key key;
        if (time != item.end() && vector != item.end() && FiniteNumberFromJson(*time, key.time)
            && Vector3FromJson(*vector, key.*value)) {
            key.time = std::clamp(key.time, 0.0f, 1.0f);
            keys.push_back(key);
        }
    }
    SortByTime(keys);
}

/** @brief キー列を時刻とベクトルの配列に変換する */
template<class Key>
nlohmann::json WriteKeys(const std::vector<Key>& keys, const char* valueName, Vector3 Key::*value) {
    auto array = nlohmann::json::array();
    for (const Key& key : keys) {
        array.push_back({ { "t", key.time }, { valueName, ToJson(key.*value) } });
    }
    return array;
}

/** @brief トラック1本を読む（ボーン名が無ければfalse、読めないキーは飛ばす） */
bool ReadTrack(const nlohmann::json& trackJson, MotionTrack& out) {
    if (!trackJson.is_object() || !trackJson.contains("bone") || !trackJson["bone"].is_string()) {
        return false;
    }
    out.bone = trackJson["bone"].get<std::string>();
    if (out.bone.empty()) {
        return false;
    }
    ReadKeys(trackJson, "keys", "euler", &MotionKey::eulerDeg, out.keys);
    ReadKeys(trackJson, "posKeys", "pos", &MotionPosKey::offset, out.posKeys);
    return true;
}

/** @brief クリップ1つを読む（オブジェクトでなければfalse、読めないトラックは飛ばす） */
bool ReadClip(const nlohmann::json& clipJson, MotionClip& out) {
    if (!clipJson.is_object()) {
        return false;
    }
    if (clipJson.contains("tracks") && clipJson["tracks"].is_array()) {
        for (const nlohmann::json& trackJson : clipJson["tracks"]) {
            MotionTrack track;
            if (ReadTrack(trackJson, track)) {
                out.tracks.push_back(std::move(track));
            }
        }
    }
    return true;
}

/** @brief 同じ骨の差分があれば合成し、無ければ末尾に追加する */
template<class Entry, class Value, class Combine>
void MergeJoint(std::vector<Entry>& out, size_t firstIndex, int32_t jointIndex, Value Entry::*member,
    const Value& value, const Combine& combine) {
    const auto existing = std::find_if(out.begin() + static_cast<std::ptrdiff_t>(firstIndex), out.end(),
        [jointIndex](const Entry& entry) { return entry.jointIndex == jointIndex; });
    if (existing == out.end()) {
        out.push_back({ jointIndex, value });
    } else {
        auto& current = (*existing).*member;
        current = combine(current, value);
    }
}

/** @brief 位置キーを持つトラックの差分に効き具合を掛けて骨ごとに足す */
void AppendTranslations(const MotionClip& clip, float time, float weight, const Skeleton& skeleton,
    size_t firstIndex, std::vector<PoseLayerTranslation>& out) {
    for (const MotionTrack& track : clip.tracks) {
        if (track.posKeys.empty()) {
            continue;
        }
        if (const auto index = skeleton.FindJointIndex(track.bone)) {
            MergeJoint(out, firstIndex, *index, &PoseLayerTranslation::offset, track.EvaluateOffset(time) * weight,
                [](const Vector3& a, const Vector3& b) { return a + b; });
        }
    }
}

} // namespace

// ══════════════════════════════════════════════════════
// トラック
// ══════════════════════════════════════════════════════

/** @brief 指定時刻の差分回転を、エディタと同じ角度補間で求めてクォータニオンで返す */
Quaternion MotionTrack::Evaluate(float time) const {
    // 再生もエディタの表示値と同じ角度の補間にそろえる
    // （球面補間にすると、新しいキーの初期値と再生中の姿勢が食い違って、キーを打った瞬間に姿勢が跳ぶ）
    return Normalize(EulerDegToQuaternion(EvaluateEuler(time)));
}

/** @brief 指定時刻の差分角度を返す（エディタで新しいキーの初期値に使う） */
Vector3 MotionTrack::EvaluateEuler(float time) const {
    return EvaluateVector(keys, time, &MotionKey::eulerDeg, kMinKeySpan);
}

/** @brief 指定時刻の親空間での位置の差分を返す */
Vector3 MotionTrack::EvaluateOffset(float time) const {
    return EvaluateVector(posKeys, time, &MotionPosKey::offset, kMinKeySpan);
}

/** @brief 指定時刻のキーを追加または上書きする */
void MotionTrack::SetKey(float time, const Vector3& eulerDeg, float snap) {
    if (MotionKey* existing = FindKey(time, snap)) {
        existing->eulerDeg = eulerDeg;
        return;
    }
    const float clamped = std::clamp(time, 0.0f, 1.0f);
    keys.push_back({ clamped, eulerDeg });
    SortKeys();
}

/** @brief 指定時刻に近いキーを返す（無ければnullptr） */
MotionKey* MotionTrack::FindKey(float time, float snap) {
    for (MotionKey& key : keys) {
        if (std::abs(key.time - time) <= snap) {
            return &key;
        }
    }
    return nullptr;
}

/** @brief 指定時刻に近いキーを消す */
void MotionTrack::RemoveKey(float time, float snap) {
    std::erase_if(keys, [time, snap](const MotionKey& key) {
        return std::abs(key.time - time) <= snap;
    });
}

/** @brief キーを時刻順に並べ直す（時刻を直接書き換えた後に呼ぶ） */
void MotionTrack::SortKeys() {
    SortByTime(keys);
}

// ══════════════════════════════════════════════════════
// クリップ
// ══════════════════════════════════════════════════════

/** @brief 指定ボーンのトラックを返す（無ければ nullptr） */
MotionTrack* MotionClip::FindTrack(const std::string& bone) {
    for (MotionTrack& track : tracks) {
        if (track.bone == bone) {
            return &track;
        }
    }
    return nullptr;
}

/** @brief 指定ボーンのトラックを返す（無ければnullptr、読み取り専用） */
const MotionTrack* MotionClip::FindTrack(const std::string& bone) const {
    for (const MotionTrack& track : tracks) {
        if (track.bone == bone) {
            return &track;
        }
    }
    return nullptr;
}

/** @brief トラックを返す（無ければ始端・終端が無回転のキーを持つトラックを作る） */
MotionTrack& MotionClip::EnsureTrack(const std::string& bone) {
    if (MotionTrack* existing = FindTrack(bone)) {
        return *existing;
    }
    // 始端と終端を無回転にしておき、段の切り替わりで姿勢が跳ばないようにする
    MotionTrack track;
    track.bone = bone;
    track.keys = { { 0.0f, { } }, { 1.0f, { } } };
    tracks.push_back(std::move(track));
    return tracks.back();
}

/** @brief トラックの生成とキー設定を1つの編集操作として適用する */
void MotionClip::SetBoneKey(const std::string& bone, float time, const Vector3& eulerDeg, float snap) {
    EnsureTrack(bone).SetKey(time, eulerDeg, snap);
}

/** @brief 指定ボーンのトラックをキーごと消す */
void MotionClip::RemoveTrack(const std::string& bone) {
    std::erase_if(tracks, [&bone](const MotionTrack& track) {
        return track.bone == bone;
    });
}

// ══════════════════════════════════════════════════════
// 保管庫
// ══════════════════════════════════════════════════════

/** @brief 共有のモーション保管庫を返す（初回に JSON を読み込む） */
ComboMotionLibrary* ComboMotionLibrary::GetInstance() {
    static ComboMotionLibrary sInstance;
    return &sInstance;
}

/** @brief 生成時に JSON を読み込む */
ComboMotionLibrary::ComboMotionLibrary() {
    Load();
}

/** @brief JSONを読み直す */
bool ComboMotionLibrary::Load() {
    const nlohmann::json j = JsonHelper::Load(kMotionPath);
    if (!j.is_object() || !j.contains("rigs") || !j["rigs"].is_object()) {
        return false;
    }
    // 手で書き換えた JSON の型違いで落ちないよう、型を確かめながら読み、読めない要素は飛ばす
    // （それでも想定外の例外が出たら今のデータを残して失敗を返す）
    try {
        std::map<std::string, std::map<std::string, MotionClip>> loaded;
        const nlohmann::json& rigs = j["rigs"];
        for (auto rigIt = rigs.begin(); rigIt != rigs.end(); ++rigIt) {
            const nlohmann::json& attacks = rigIt.value();
            if (!attacks.is_object()) {
                continue;
            }
            for (auto attackIt = attacks.begin(); attackIt != attacks.end(); ++attackIt) {
                MotionClip clip;
                if (!ReadClip(attackIt.value(), clip)) {
                    continue;
                }
                loaded[rigIt.key()][attackIt.key()] = std::move(clip);
            }
        }
        clips_ = std::move(loaded);
        return true;
    } catch (const nlohmann::json::exception&) {
        return false;
    }
}

/** @brief JSONへ書き出す */
bool ComboMotionLibrary::Save() const {
    nlohmann::json rigs = nlohmann::json::object();
    for (const auto& [rigId, attacks] : clips_) {
        nlohmann::json attacksJson = nlohmann::json::object();
        for (const auto& [attackId, clip] : attacks) {
            // トラックの無いクリップは保存しない（エディタで選んだだけの段でファイルを汚さない）
            nlohmann::json tracks = nlohmann::json::array();
            for (const MotionTrack& track : clip.tracks) {
                nlohmann::json item = { { "bone", track.bone }, { "keys", WriteKeys(track.keys, "euler", &MotionKey::eulerDeg) } };
                if (!track.posKeys.empty()) {
                    item["posKeys"] = WriteKeys(track.posKeys, "pos", &MotionPosKey::offset);
                }
                tracks.push_back(std::move(item));
            }
            if (!tracks.empty()) {
                attacksJson[attackId] = { { "tracks", tracks } };
            }
        }
        if (!attacksJson.empty()) {
            rigs[rigId] = attacksJson;
        }
    }
    const nlohmann::json root = { { "schemaVersion", kSchemaVersion }, { "rigs", rigs } };
    // 書き込みと置換の結果をそのまま呼び出し元へ伝える
    return JsonHelper::Save(kMotionPath, root);
}

/** @brief クリップを返す（無ければnullptr） */
const MotionClip* ComboMotionLibrary::Find(const std::string& rigId, const std::string& attackId) const {
    const auto rig = clips_.find(rigId);
    if (rig == clips_.end()) {
        return nullptr;
    }
    const auto clip = rig->second.find(attackId);
    return (clip != rig->second.end()) ? &clip->second : nullptr;
}

/** @brief 編集用コピーを変更し、変更済みデータを同じ保管場所へ戻す */
void ComboMotionLibrary::EditClip(const std::string& rigId, const std::string& attackId,
    const std::function<void(MotionClip&)>& edit) {
    MotionClip clip = clips_[rigId][attackId];
    edit(clip);
    clips_[rigId][attackId] = std::move(clip);
}

// ══════════════════════════════════════════════════════
// ポーズレイヤー
// ══════════════════════════════════════════════════════

/** @brief 設定中のクリップの各トラックを今の時刻で評価し、リグにあるボーンの差分回転を集める */
void ComboMotionLayer::Collect(const Skeleton& skeleton, std::vector<PoseLayerRotation>& out) const {
    lastTrackCount_ = 0;
    lastAppliedCount_ = 0;
    // 構えを先に入れ、技の差分は同じ骨なら構えの後ろへ掛け合わせる
    // （同じ骨を2回書くと、次のフレームで元の回転へ戻す時に途中の値へ戻ってしまうため1つにまとめる）
    const size_t firstIndex = out.size();
    if (stance_ != nullptr && stanceWeight_ > 0.0f) {
        AppendClip(*stance_, 0.0f, stanceWeight_, skeleton, firstIndex, out);
    }
    if (clip_ == nullptr) {
        return;
    }
    lastTrackCount_ = static_cast<int>(clip_->tracks.size());
    lastAppliedCount_ = AppendClip(*clip_, time_, 1.0f, skeleton, firstIndex, out);
}

/** @brief クリップの各トラックを評価して差分回転の一覧へ足し、実際に掛けたトラック数を返す */
int ComboMotionLayer::AppendClip(const MotionClip& clip, float time, float weight, const Skeleton& skeleton,
    size_t firstIndex, std::vector<PoseLayerRotation>& out) {
    constexpr Quaternion kIdentity = { 0.0f, 0.0f, 0.0f, 1.0f };
    int applied = 0;
    for (const MotionTrack& track : clip.tracks) {
        const auto jointIndex = skeleton.FindJointIndex(track.bone);
        if (!jointIndex) {
            continue; // このリグに無いボーンは無視する（別リグ向けのデータを誤って読んでも崩れない）
        }
        if (track.keys.empty()) {
            // 位置だけを適用するトラックも確認表示に含める
            if (!track.posKeys.empty()) {
                ++applied;
            }
            continue;
        }
        // 効き具合が1未満なら、回転なしからその割合だけ寄せる
        Quaternion delta = track.Evaluate(time);
        if (weight < 1.0f) {
            delta = Slerp(kIdentity, delta, weight);
        }
        MergeJoint(out, firstIndex, *jointIndex, &PoseLayerRotation::delta, delta,
            [](const Quaternion& a, const Quaternion& b) { return Normalize(Multiply(a, b)); });
        ++applied;
    }
    return applied;
}

/** @brief 構えと技の位置の差分を順に評価して同じ骨の分を足す */
void ComboMotionLayer::CollectTranslations(const Skeleton& skeleton, std::vector<PoseLayerTranslation>& out) const {
    const size_t firstIndex = out.size();
    if (stance_ != nullptr && stanceWeight_ > 0.0f) {
        AppendTranslations(*stance_, 0.0f, stanceWeight_, skeleton, firstIndex, out);
    }
    if (clip_ != nullptr) {
        AppendTranslations(*clip_, time_, 1.0f, skeleton, firstIndex, out);
    }
}

} // namespace engine::game
