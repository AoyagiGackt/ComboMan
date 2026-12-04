/**
 * @file MenuTourState.h
 * @brief 自動テストプレイがメニューを順に開いて文字のはみ出しを調べる時に、画面から読み出す今のメニューの様子
 */
#pragma once
#include <string>
#include <vector>

namespace engine::game {

/** @brief 自動テストが見て回るメニューの画面の種類（種類ごとに押すキーが変わる） */
enum class MenuTourKind {
    kNone, ///< メニューが出ていない
    kMenu, ///< 上下で行を選ぶメニュー（決定で開いてよい行は openRows）
    kText, ///< 選ぶ物の無いページ（戻るで閉じる）
    kList, ///< 上下で行・左右でタブを選ぶ一覧（コマンド表）
    kGrid, ///< 上下左右でマスを選ぶ表（決定でページを切り替える、合体図鑑）
};

/** @brief 自動テストが見て回るメニューの今の様子 */
struct MenuTourState {
    MenuTourKind kind = MenuTourKind::kNone; ///< 今出ている画面の種類
    std::string page; ///< 画面の名前（報告と、見終わった画面の区別に使う）
    int cursor = 0; ///< 選んでいる行（kGrid は行×count＋列）
    int count = 0; ///< 行の数（kGrid は1辺のマスの数）
    int tab = 0; ///< kList のタブ・kGrid のページの番号
    int tabCount = 1; ///< タブ・ページの数
    std::vector<int> openRows; ///< kMenu で決定して開いてよい行（開いた先から戻るとこのメニューへ戻ってくる行だけ）
    bool root = false; ///< これより上へ戻れない一番上のメニューか
    bool closeWithBack = false; ///< 一番上のメニューを戻るで閉じられるか（ポーズは閉じる、タイトルは閉じない）
};

} // namespace engine::game
