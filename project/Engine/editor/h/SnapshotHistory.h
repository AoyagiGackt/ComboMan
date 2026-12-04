/**
 * @file SnapshotHistory.h
 * @brief エディタのUndoとRedoに使用するスナップショット履歴を管理するファイル
 */
#pragma once
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace engine::editor {

/**
 * @brief 編集前の状態を保持しドラッグ中の複数の変更を1回の取り消し操作にまとめる
 * @tparam Snapshot 復元に必要な編集状態を保持する型
 */
template <class Snapshot>
class EditorHistory {
public:
    /** @brief 履歴を残す数の既定値 */
    static constexpr std::size_t kDefaultMaxHistory = 50;

    /** @brief 最大履歴数を指定して初期化する */
    explicit EditorHistory(std::size_t maxHistory = kDefaultMaxHistory)
        : maxHistory_(maxHistory) {
    }

    /** @brief Undo、Redo、編集中の一時状態をすべて破棄する */
    void Clear() {
        undo_.clear();
        redo_.clear();
        pending_.reset();
        pendingChanged_ = false;
    }

    /** @brief 新しい編集の直前の状態を保存し分岐前のやり直し履歴を破棄する */
    void Record(Snapshot snapshot) {
        PushBounded(undo_, std::move(snapshot));
        redo_.clear();
    }

    /** @brief ドラッグなど連続操作の変更前状態を一度だけ保持する */
    void Begin(Snapshot snapshot) {
        if (pending_) {
            return;
        }
        pending_ = std::move(snapshot);
        pendingChanged_ = false;
    }

    /** @brief 開始した連続操作で値が変更されたことを記録する */
    void MarkChanged() {
        if (pending_) {
            pendingChanged_ = true;
        }
    }

    /** @brief 変更が記録された場合だけ開始時の状態を履歴に積み、一連の操作を閉じる */
    void Commit() {
        if (pending_ && pendingChanged_) {
            Record(std::move(*pending_));
        }
        pending_.reset();
        pendingChanged_ = false;
    }

    /** @brief 確定済みの変更前状態が1件以上あるかを返す */
    bool CanUndo() const {
        return !undo_.empty();
    }

    /** @brief 取り消しで退避した状態を再適用できるかを返す */
    bool CanRedo() const {
        return !redo_.empty();
    }

    /** @brief 連続操作の変更前状態を保持中か返す */
    bool IsCapturing() const {
        return pending_.has_value();
    }

    /** @brief 現在状態をRedoへ積み直前の状態を返す */
    std::optional<Snapshot> Undo(Snapshot current) {
        return Transfer(undo_, redo_, std::move(current));
    }

    /** @brief 現在状態をUndoへ積み取り消した状態を返す */
    std::optional<Snapshot> Redo(Snapshot current) {
        return Transfer(redo_, undo_, std::move(current));
    }

private:
    /** @brief 移動元から直前の状態を取り出し、現在状態を反対側の履歴へ所有権移動する */
    std::optional<Snapshot> Transfer(std::vector<Snapshot>& source,
        std::vector<Snapshot>& destination, Snapshot current) {
        if (source.empty()) {
            return std::nullopt;
        }
        PushBounded(destination, std::move(current));
        Snapshot result = std::move(source.back());
        source.pop_back();
        return result;
    }

    /** @brief 最大履歴数を超えないよう古い状態を捨てて追加する */
    void PushBounded(std::vector<Snapshot>& destination, Snapshot snapshot) {
        destination.push_back(std::move(snapshot));
        if (destination.size() > maxHistory_) {
            destination.erase(destination.begin());
        }
    }

    std::size_t maxHistory_;
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    std::optional<Snapshot> pending_;
    bool pendingChanged_ = false;
};

} // namespace engine::editor
