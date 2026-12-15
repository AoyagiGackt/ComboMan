/**
 * @file BackgroundLoader.cpp
 * @brief 別のスレッドでの読み込みを実装するファイル
 */
#include "BackgroundLoader.h"
#include <algorithm>
#include <utility>
#include <Windows.h>
#include <objbase.h>

namespace engine {
namespace {
/** @brief 読み込みに使うスレッドの上限（描画とゲームの更新の分を残す） */
constexpr unsigned int kMaxThreads = 4;
/** @brief CPUのコア数をこれで割った数までスレッドを使う */
constexpr unsigned int kCoreDivisor = 2;
} // namespace

/** @brief 残りの仕事をやめてスレッドが終わるのを待つ */
BackgroundLoader::~BackgroundLoader() {
    Stop();
}

/** @brief 前の仕事をやめて新しい仕事を始める */
void BackgroundLoader::Begin(std::vector<Job> jobs) {
    Stop();
    if (jobs.empty()) {
        return;
    }
    jobs_ = std::move(jobs);
    const unsigned int usable = std::clamp(std::thread::hardware_concurrency() / kCoreDivisor, 1u, kMaxThreads);
    const size_t count = (std::min)(static_cast<size_t>(usable), jobs_.size());
    threads_.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        threads_.emplace_back([this](const std::stop_token& stop) { Run(stop); });
    }
}

/** @brief 残りの仕事をやめて動いている分が終わるのを待つ */
void BackgroundLoader::Stop() {
    for (std::jthread& thread : threads_) {
        thread.request_stop();
    }
    threads_.clear();
    jobs_.clear();
    next_ = 0;
    finished_ = 0;
}

/** @brief 終わった割合 */
float BackgroundLoader::Progress() const {
    if (jobs_.empty()) {
        return 1.0f;
    }
    return static_cast<float>(finished_.load(std::memory_order_acquire)) / static_cast<float>(jobs_.size());
}

/** @brief スレッドの中身、番号を1つずつ取って仕事を進める */
void BackgroundLoader::Run(const std::stop_token& stop) {
    // 音や画像の読み込みはCOMを使い、初期化はスレッドごとに要る
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (!stop.stop_requested()) {
        const size_t index = next_.fetch_add(1);
        if (index >= jobs_.size()) {
            break;
        }
        jobs_[index]();
        finished_.fetch_add(1, std::memory_order_release);
    }
    if (SUCCEEDED(comResult)) {
        CoUninitialize();
    }
}

} // namespace engine
