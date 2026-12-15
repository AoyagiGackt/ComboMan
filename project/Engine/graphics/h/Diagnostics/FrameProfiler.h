/**
 * @file FrameProfiler.h
 * @brief CPUのフレーム時間とFPSを測る処理（FrameProfiler）
 */
#pragma once
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>
namespace engine::graphics {

/** @brief 1フレームの中で時間を測る段階（どこで時間がかかったかを調べるため） */
enum class FramePhase {
    kUpdate, ///< 更新
    kDraw, ///< 描画（GPU待ちと画面へ出す時間も含む）
    kGpuWait, ///< 描画の始めに、前に同じ画面を使った時のGPUの処理が終わるのを待った時間
    kPresent, ///< 描き終えた画面を出す時間
    kCount,
};

// フレームタイムとFPSをトラッキングするシングルトン
// BeginFrame() / EndFrame()を毎フレーム呼ぶだけで使える
class FrameProfiler {
public:
    /** @brief 初回の呼び出しで共有インスタンスを生成し以降は同じポインタを返す */
    static FrameProfiler* GetInstance() {
        static FrameProfiler sInst;
        return &sInst;
    }

    /** @brief フレームの計測を始める */
    void BeginFrame() {
        // 前のフレームの段階ごとの時間を残して今のフレームの分を数え直す
        lastPhaseMs_ = phaseMs_;
        phaseMs_ = { };
        std::swap(lastSections_, sections_);
        sections_.clear();
        // フレーム開始時刻を記録する
        QueryPerformanceCounter(&frameStart_);
    }

    /** @brief 名前を付けて測った更新の区間1つ */
    struct CpuSection {
        std::string name; ///< 区間の名前
        float ms = 0.0f; ///< かかった時間（ミリ秒）
    };
    /** @brief 今のフレームの区間に時間を足す（メインのスレッドから呼ぶ、同じ名前を何度測っても足し合わせる） */
    void AddSectionMs(const char* name, float ms) {
        const auto found = std::find_if(sections_.begin(), sections_.end(), [name](const CpuSection& section) {
            return section.name == name;
        });
        if (found != sections_.end()) {
            found->ms += ms;
            return;
        }
        sections_.push_back({ name, ms });
    }
    /** @brief 今のフレームで測った区間の一覧 */
    const std::vector<CpuSection>& GetSections() const {
        return sections_;
    }
    /** @brief 前のフレームで測った区間の一覧 */
    const std::vector<CpuSection>& GetLastSections() const {
        return lastSections_;
    }
    /** @brief 今のフレームでその段階にかかった時間（ミリ秒） */
    float GetPhaseMs(FramePhase phase) const {
        return phaseMs_[static_cast<size_t>(phase)];
    }
    /** @brief 最後に終えた1フレームの時間（平均していないミリ秒） */
    float GetLastFrameMs() const {
        return lastFrameMs_;
    }

    /** @brief 今のフレームの段階に時間を足す（同じ段階を何度測っても足し合わせる） */
    void AddPhaseMs(FramePhase phase, float ms) {
        phaseMs_[static_cast<size_t>(phase)] += ms;
    }
    /** @brief 前のフレームでその段階にかかった時間（ミリ秒） */
    float GetLastPhaseMs(FramePhase phase) const {
        return lastPhaseMs_[static_cast<size_t>(phase)];
    }
    /** @brief 今のフレームが始まってからの時間（ミリ秒） */
    float GetMsSinceFrameStart() const {
        return MsSince(frameStart_);
    }
    /** @brief 時刻startからの時間（ミリ秒） */
    static float MsSince(const LARGE_INTEGER& start) {
        LARGE_INTEGER now, freq;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        return float(now.QuadPart - start.QuadPart) / float(freq.QuadPart) * kMillisecondsPerSecond;
    }

    /** @brief フレームの計測を終えFPSと処理時間を更新する */
    void EndFrame() {
        LARGE_INTEGER now, freq;
        // フレーム終了時刻とパフォーマンスカウンタの周波数を取得して経過時間(ms)を算出する
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        float ms = float(now.QuadPart - frameStart_.QuadPart) / float(freq.QuadPart) * kMillisecondsPerSecond;

        lastFrameMs_ = ms;
        samples_[sampleIdx_] = ms;
        sampleIdx_ = (sampleIdx_ + 1) % kSamples;

        float sum = 0.0f;
        for (float s : samples_) {
            sum += s;
        }
        avgMs_ = sum / kSamples;
        fps_ = avgMs_ > 0.0f ? kMillisecondsPerSecond / avgMs_ : 0.0f;
    }

    /** @brief 直近のフレーム時間の平均から算出した毎秒フレーム数を返す */
    float GetFPS() const {
        return fps_;
    }
    /** @brief 記録したフレーム時間の移動平均をミリ秒で返す */
    float GetMs() const {
        return avgMs_;
    }

private:
    static constexpr float kMillisecondsPerSecond = 1000.0f;
    /** @brief 計測前のフレーム統計を生成する */
    FrameProfiler() = default;
    static constexpr int kSamples = 60;
    std::array<float, kSamples> samples_ = { };
    int sampleIdx_ = 0;
    float avgMs_ = 0.0f;
    float fps_ = 0.0f;
    LARGE_INTEGER frameStart_ = { };
    static constexpr size_t kPhaseCount = static_cast<size_t>(FramePhase::kCount);
    std::array<float, kPhaseCount> phaseMs_ = { }; ///< 今のフレームの段階ごとの時間
    std::array<float, kPhaseCount> lastPhaseMs_ = { }; ///< 前のフレームの段階ごとの時間
    std::vector<CpuSection> sections_; ///< 今のフレームの区間ごとの時間
    std::vector<CpuSection> lastSections_; ///< 前のフレームの区間ごとの時間
    float lastFrameMs_ = 0.0f; ///< 最後に終えた1フレームの時間
};

/** @brief 作ってから消えるまでの時間を、今のフレームの段階に足す */
class ScopedFramePhase {
public:
    /** @brief 測り始める */
    explicit ScopedFramePhase(FramePhase phase) : phase_(phase) {
        QueryPerformanceCounter(&start_);
    }
    /** @brief 測り終えて足す */
    ~ScopedFramePhase() {
        FrameProfiler::GetInstance()->AddPhaseMs(phase_, FrameProfiler::MsSince(start_));
    }
    ScopedFramePhase(const ScopedFramePhase&) = delete;
    ScopedFramePhase& operator=(const ScopedFramePhase&) = delete;

private:
    FramePhase phase_;
    LARGE_INTEGER start_ = { };
};

/** @brief 作ってから消えるまでのCPUの時間を名前付きの区間に足す */
class ScopedCpuSection {
public:
    /** @brief 測り始める（nameは文字列リテラルを渡す） */
    explicit ScopedCpuSection(const char* name)
        : name_(name) {
        QueryPerformanceCounter(&start_);
    }
    /** @brief 測り終えて足す */
    ~ScopedCpuSection() {
        FrameProfiler::GetInstance()->AddSectionMs(name_, FrameProfiler::MsSince(start_));
    }
    ScopedCpuSection(const ScopedCpuSection&) = delete;
    ScopedCpuSection& operator=(const ScopedCpuSection&) = delete;

private:
    const char* name_; ///< 区間の名前
    LARGE_INTEGER start_ = { }; ///< 測り始めた時刻
};

} // namespace engine::graphics
