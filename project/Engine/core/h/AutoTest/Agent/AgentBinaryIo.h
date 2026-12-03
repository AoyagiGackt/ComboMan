/**
 * @file AgentBinaryIo.h
 * @brief AI プレイテストの学んだ中身をファイルへ書き読みする小さな道具
 * @note 同じ PC で書いて読む前提なので、数はメモリの並びのまま書く
 */
#pragma once
#include <cstdint>
#include <istream>
#include <ostream>
#include <type_traits>
#include <vector>

namespace engine::playtestAgent {

/** @brief 数1つを書く */
template <typename T>
void WriteValue(std::ostream& out, const T& value) {
    static_assert(std::is_trivially_copyable_v<T>, "そのまま書ける型だけ");
    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
}

/** @brief 数1つを読む（読めなければ false） */
template <typename T>
bool ReadValue(std::istream& in, T& value) {
    static_assert(std::is_trivially_copyable_v<T>, "そのまま読める型だけ");
    in.read(reinterpret_cast<char*>(&value), sizeof(T));
    return static_cast<bool>(in);
}

/** @brief 数の並びを長さと一緒に書く */
inline void WriteFloats(std::ostream& out, const std::vector<float>& values) {
    WriteValue(out, static_cast<uint64_t>(values.size()));
    if (!values.empty()) {
        out.write(reinterpret_cast<const char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(float)));
    }
}

/**
 * @brief 数の並びを読む
 * @param expected 期待する長さ（違えば false、0 なら長さを見ない）
 */
inline bool ReadFloats(std::istream& in, std::vector<float>& values, size_t expected) {
    uint64_t size = 0;
    if (!ReadValue(in, size) || (expected != 0 && size != expected)) {
        return false;
    }
    values.resize(static_cast<size_t>(size));
    if (!values.empty()) {
        in.read(reinterpret_cast<char*>(values.data()), static_cast<std::streamsize>(values.size() * sizeof(float)));
    }
    return static_cast<bool>(in);
}

} // namespace engine::playtestAgent
