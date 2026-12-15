/**
 * @file BackgroundLoader.h
 * @brief 読み込みの仕事を別のスレッドで進め終わった割合を知らせる仕組み
 */
#pragma once
#include <atomic>
#include <cstddef>
#include <functional>
#include <stop_token>
#include <thread>
#include <vector>

namespace engine {

/**
 * @brief 渡された仕事を数本のスレッドで順に片付ける
 * @note 描画で使うWorkerPoolは全部終わるまで呼んだ側を待たせるので画面を動かしながら読む用に分けている
 */
class BackgroundLoader {
public:
    using Job = std::function<void()>;

    /** @brief 何も読んでいない状態で作る */
    BackgroundLoader() = default;
    /** @brief 残りの仕事をやめてスレッドが終わるのを待つ */
    ~BackgroundLoader();
    BackgroundLoader(const BackgroundLoader&) = delete;
    BackgroundLoader& operator=(const BackgroundLoader&) = delete;

    /** @brief 前の仕事をやめて新しい仕事を始める（仕事は別のスレッドから同時に呼ばれる） */
    void Begin(std::vector<Job> jobs);
    /** @brief 残りの仕事をやめて動いている分が終わるのを待つ */
    void Stop();
    /** @brief 全部の仕事が終わったか（仕事が無い時もtrue） */
    bool IsFinished() const {
        return finished_.load(std::memory_order_acquire) >= jobs_.size();
    }
    /** @brief 終わった割合（0〜1、仕事が無い時は1） */
    float Progress() const;

private:
    /** @brief スレッドの中身、番号を1つずつ取って仕事を進める */
    void Run(const std::stop_token& stop);

    std::vector<Job> jobs_; ///< 今の仕事（スレッドが動いている間は変えない）
    std::atomic<size_t> next_ = 0; ///< 次に取る仕事の番号
    std::atomic<size_t> finished_ = 0; ///< 終わった仕事の数
    std::vector<std::jthread> threads_; ///< 仕事をするスレッド
};

} // namespace engine
