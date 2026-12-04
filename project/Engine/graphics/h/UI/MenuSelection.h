/**
 * @file MenuSelection.h
 * @brief メニューの項目の並びと、有効な項目の間で選択を動かす仕組みを定義するファイル
 */
#pragma once
#include "UIButton.h"
#include <cstddef>
#include <vector>

namespace engine::graphics {

/** @brief 項目を選んだ後の操作結果 */
enum class MenuDecision { kNone, kConfirm, kBack };

/** @brief 表示順に項目を保持し有効な項目の間で選択を動かす */
class MenuSelection {
public:
    /** @brief 項目を入れ替え最初の有効な項目を選ぶ */
    void SetItems(const std::vector<UIButton>& items);
    /** @brief 上下の入力を順に反映し選択位置が変わったか返す */
    bool Move(bool up, bool down);
    /** @brief 同時入力では戻る操作を優先し有効な項目だけ決定を受け付ける */
    MenuDecision Decide(bool confirm, bool back) const;
    /** @brief 表示順の先頭を 0 とする選択位置を返す、項目が空でも初期位置は 0 */
    int GetSelectedIndex() const {
        return cursor_;
    }
    /** @brief 選択できない項目も含めた表示項目数を返す */
    std::size_t Count() const {
        return items_.size();
    }
    /** @brief 登録済み項目の有効状態を返す、添字は項目数未満の有効な位置を渡す */
    bool IsEnabled(std::size_t index) const {
        return items_[index].enabled;
    }

private:
    /** @brief 指定方向で次に選べる項目を探す */
    void Step(int direction);
    std::vector<UIButton> items_;
    int cursor_ = 0;
};

} // namespace engine::graphics
