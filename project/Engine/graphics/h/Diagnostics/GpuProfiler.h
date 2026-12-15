/**
 * @file GpuProfiler.h
 * @brief GPUの処理時間を名前付きの区間ごとに測る処理（GpuProfiler）の宣言
 */
#pragma once
#include <cstdint>
#include <d3d12.h>
#include <string>
#include <vector>
#include <wrl/client.h>
namespace engine {
class DirectXCommon;
}

namespace engine::graphics {

/**
 * @brief どのシーンでもGPUのどこに時間がかかったかを調べられるよう毎フレームの区間を測るシングルトン
 * @note フレームの始まりと終わりはDirectXCommonが知らせるので使う側はScopedGpuSectionを置くだけでよい
 *       GPUは数フレーム遅れて動くため結果は測った数フレーム後に届く
 */
class GpuProfiler {
public:
    /** @brief 測り始められなかった区間の番号 */
    static constexpr int kInvalidSection = -1;

    /** @brief 測った区間1つ */
    struct Section {
        std::string name; ///< 区間の名前
        int depth = 0; ///< 入れ子の深さ（0がフレーム全体）
        float ms = 0.0f; ///< かかった時間（ミリ秒）
    };

    /** @brief 共有インスタンスを返す */
    static GpuProfiler* GetInstance();

    /** @brief 時刻を書き込むGPU資源を作る（デバイスとキューができた後に1回呼ぶ） */
    void Initialize(DirectXCommon* dxCommon);
    /** @brief GPU資源を手放す（GPUの完了を待った後に呼ぶ） */
    void Finalize();

    /**
     * @brief 前に同じ番号で測った結果を受け取り新しいフレームを測り始める
     * @param frameIndex バックバッファの番号（GPUが前回の分を終えたことを確かめてから呼ぶ）
     */
    void BeginFrame(UINT frameIndex);
    /** @brief フレーム全体を測り終えて結果を読める場所へ写す命令を積む（コマンドリストを閉じる前に呼ぶ） */
    void EndFrame();

    /**
     * @brief 区間を測り始める
     * @return 区間の番号（フレームの外や並列の記録の中や数の上限ではkInvalidSection）
     */
    int BeginSection(const std::string& name);
    /** @brief BeginSectionが返した区間を測り終える（kInvalidSectionなら何もしない） */
    void EndSection(int index);

    /** @brief 最後に届いた結果の区間の一覧（先頭がフレーム全体、入れ子の順） */
    const std::vector<Section>& GetSections() const {
        return results_;
    }
    /** @brief 今測っているフレームの通し番号 */
    uint64_t GetFrameNumber() const {
        return frameNumber_;
    }
    /** @brief 最後に届いた結果のフレームの通し番号（まだ無ければ0） */
    uint64_t GetResultFrameNumber() const {
        return resultFrameNumber_;
    }

    /** @brief 今開いているImGuiのウィンドウに計測の内訳を並べる（Updateの段階から呼ぶ） */
    void DrawImGuiContents() const;

private:
    /** @brief バックバッファ1枚ぶんの計測 */
    struct FrameSlot {
        Microsoft::WRL::ComPtr<ID3D12QueryHeap> queryHeap; ///< GPUが時刻を書き込む場所
        Microsoft::WRL::ComPtr<ID3D12Resource> readback; ///< 時刻をCPUから読む場所
        std::vector<Section> sections; ///< 測った区間
        uint64_t frameNumber = 0; ///< 測ったフレームの通し番号
        bool resolved = false; ///< 結果を写す命令を積んだか
    };

    /** @brief 区間を1つも測っていない状態で作る */
    GpuProfiler() = default;
    /** @brief GPUが書き終えた時刻を区間ごとの時間に直す */
    void ReadResults(FrameSlot& slot);

    DirectXCommon* dxCommon_ = nullptr; ///< 命令を積む先（所有しない）
    std::vector<FrameSlot> slots_; ///< バックバッファの数だけ持つ計測
    size_t current_ = 0; ///< 今測っているslots_の番号
    int depth_ = 0; ///< 今の入れ子の深さ
    bool recording_ = false; ///< フレームを測っている途中か
    uint64_t gpuFrequency_ = 0; ///< GPUの時刻が1秒に進む数
    uint64_t frameNumber_ = 0; ///< 今測っているフレームの通し番号
    uint64_t resultFrameNumber_ = 0; ///< results_のフレームの通し番号
    std::vector<Section> results_; ///< 最後に届いた結果
};

/** @brief 作ってから消えるまでに積んだ描画の命令のGPU時間を測る */
class ScopedGpuSection {
public:
    /** @brief 測り始める */
    explicit ScopedGpuSection(const std::string& name)
        : index_(GpuProfiler::GetInstance()->BeginSection(name)) {
    }
    /** @brief 測り終える */
    ~ScopedGpuSection() {
        GpuProfiler::GetInstance()->EndSection(index_);
    }
    ScopedGpuSection(const ScopedGpuSection&) = delete;
    ScopedGpuSection& operator=(const ScopedGpuSection&) = delete;

private:
    int index_; ///< 測っている区間の番号
};

} // namespace engine::graphics
