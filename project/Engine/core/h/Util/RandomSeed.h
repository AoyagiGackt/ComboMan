/**
 * @file RandomSeed.h
 * @brief 乱数の種をまとめて配る仕組みを定義するファイル
 */
#pragma once
#include <atomic>
#include <cstdint>

namespace engine {

/**
 * @brief 乱数を使う物すべてに種を配る窓口
 * @note 目的は自動テストで見つけた不具合をもう一度起こせるようにすること、各所が std::random_device を直接使うと
 *       同じ操作をしても毎回ちがう動きになるので、種の出どころをここ1つにまとめている
 *       ふだんは毎回ちがう種を配り、元の種を決めると、同じ順に作られた乱数は毎回同じ種を受け取る
 *       前提として元の種は乱数を作る物より先に（起動の最初に）決める、途中で決めると決める前に作った物だけずれる
 */
class RandomSeed {
public:
    /**
     * @brief 元の種を決める（これ以降に配る種がすべて決まる、0 なら毎回ちがう種に戻す）
     * @param base 元の種
     * @note 配った数も数え直すので、同じ種で起動し直せば最初の乱数から同じになる
     */
    static void SetBase(uint32_t base);
    /** @brief 元の種が決まっているか（自動テストの再現中かどうかの判断に使う） */
    static bool IsFixed();
    /** @brief 決めた元の種（決まっていなければ 0、報告に書いて後で同じ種で起動し直すのに使う） */
    static uint32_t GetBase();
    /**
     * @brief 乱数1つぶんの種を返す
     * @return 元の種が決まっていれば、元の種と呼ばれた順番から決まる種、決まっていなければ毎回ちがう種
     * @note 複数のスレッドから呼んでもよいが、呼ばれる順番が変わると種の割り当ても変わる
     */
    static uint32_t Next();

private:
    /** @brief 種の状態の置き場（1つだけ） */
    static RandomSeed& Instance();

    std::atomic<uint32_t> base_ { 0 }; ///< 元の種（0 なら決まっていない）
    std::atomic<uint64_t> counter_ { 0 }; ///< 配った種の数（元の種と合わせて次の種を決める）
};

} // namespace engine
