/**
 * @file GameSmokeTestMenuTour.cpp
 * @brief 自動テストプレイで、メニューの行・タブ・マスを1つずつ選んで文字のはみ出しを調べる手順（menuTour）を実装するファイル
 * @note メニューの様子は今の画面のGetMenuTourStateから読むので、メニューに行を足しても手順の表を書き足さなくてよい
 */
#include "GameSmokeTest.h"
#include "Input.h"
#include "SceneManager.h"
#include "TestCoverage.h"

namespace engine::game {
namespace {
constexpr int kSettleFrames = 4; // キーを離してから画面を調べるまで待つフレーム数（選んだ行の見た目が変わり終わるまで）
constexpr int kAuditTimeoutFrames = 30; // 文字を1つも描かない画面で止まらないよう、調べ終わるのを待つ上限のフレーム数
constexpr int kMaxTourFrames = 18000; // 手順全体の上限のフレーム数（約5分、キーが効かずに回り続けないように）
constexpr const char* kCoverageCategory = "menu_page"; // 網羅の記録に載せる、見たメニューの画面の種類の名前
constexpr int kReactFrames = 60; // 押したキーの結果を待つ上限のフレーム数（約1秒、開く動きの途中を間違えないように）
constexpr const char* kRouteIssue = "メニューの行き先"; // 報告に出す種類の名前
constexpr uint8_t kPauseKey = DIK_P; // ポーズを開くキー（input_bindings.jsonのPauseと同じ）
constexpr uint8_t kDownKey = DIK_DOWN; // 下の行へ
constexpr uint8_t kRightKey = DIK_RIGHT; // 右のマス・次のタブへ
constexpr uint8_t kConfirmKey = DIK_RETURN; // 決定（行を開く・図鑑のページを切り替える）
constexpr uint8_t kBackKey = DIK_BACK; // 戻る（ページを閉じる・ポーズを閉じる）
constexpr uint8_t kNoKey = 0; // 押すキーが無い（見終わった）
} // namespace

/** @brief menuTourの手順を1フレーム進める */
bool GameSmokeTest::UpdateMenuTour(const SmokeTestStep& step) {
    MenuTourProgress& tour = menuTour_;
    // onceの手順は、ステージのポーズを一度見回したら後のステージでは飛ばす（中身は毎回同じなので）
    if (!tour.started && step.raw.value("once", false) && menuTourDoneInStage_) {
        return true;
    }
    if (!tour.started) {
        tour = {};
        tour.started = true;
        runner_.AddLog("    メニューを順に開いて文字のはみ出しを調べる");
    }
    const auto finish = [this](const std::string& reason) {
        runner_.AddLog("    メニューの見回りを終える（" + reason + "、調べた画面 " + std::to_string(menuTour_.pages) + "）");
        menuTour_ = {};
        return true;
    };
    if (++tour.frames > kMaxTourFrames) {
        SmokeTestRunner::ReportIssue(kRouteIssue, tour.current.empty() ? GetCurrentSceneName() : tour.current,
            "メニューを見て回るのに時間がかかりすぎた（同じ所を回り続けているか、キーが効いていない）");
        return finish("時間切れ");
    }
    // 押したキーは次のフレームに離して画面が落ち着くまで待つ（押した瞬間の判定が1回だけ起きる）
    if (tour.heldKey != kNoKey) {
        runner_.InjectKey(tour.heldKey, false);
        tour.heldKey = kNoKey;
        tour.settleFrames = kSettleFrames;
        return false;
    }
    if (tour.settleFrames > 0) {
        --tour.settleFrames;
        return false;
    }
    const MenuTourState state = SceneManager::GetInstance()->GetCurrentMenuTourState();
    if (WaitForMenuTour(state)) {
        return false;
    }
    if (state.kind == MenuTourKind::kNone) {
        // ステージではポーズを開いてから回る（1回だけ、閉じた後にまた開かないように）
        if (!tour.pauseRequested && GetCurrentSceneName() == kGameplaySceneName) {
            tour.pauseRequested = true;
            menuTourDoneInStage_ = true;
            tour.heldKey = kPauseKey;
            tour.before = state;
            tour.expect = MenuTourExpect::kAppear;
            runner_.InjectKey(kPauseKey, true);
            return false;
        }
        // ステージでポーズが出ない時は上で報告しているのでほかの画面の分だけ報告する
        if (tour.pages == 0 && !tour.pauseRequested) {
            SmokeTestRunner::ReportIssue(kRouteIssue, GetCurrentSceneName(), "メニューがあるはずの画面でメニューが出ていない");
        }
        return finish(tour.pages > 0 ? "見終わった" : "メニューが出ていない");
    }
    // 今の画面を描き終えて文字とパネルを調べるまで、次のキーを押さない
    if (!runner_.AuditLayout(MenuTourLabel(state)) && ++tour.auditFrames < kAuditTimeoutFrames) {
        return false;
    }
    tour.auditFrames = 0;
    ++tour.pages;
    testCoverage::Cover(kCoverageCategory, state.page);
    if (state.page != tour.current) {
        tour.current = state.page;
        tour.moves = 0;
        tour.tabsDone = 0;
        tour.navigation = 0;
    }
    const uint8_t key = NextMenuTourKey(state);
    if (key == kNoKey) {
        return finish("見終わった");
    }
    tour.heldKey = key;
    tour.before = state;
    tour.expect = ExpectAfter(state, key);
    tour.expectFrames = 0;
    runner_.InjectKey(key, true);
    return false;
}

/** @brief 押すキーからその後に起きるはずのことを決める */
GameSmokeTest::MenuTourExpect GameSmokeTest::ExpectAfter(const MenuTourState& state, uint8_t key) {
    if (key == kBackKey) {
        return state.kind == MenuTourKind::kMenu && state.root ? MenuTourExpect::kClose : MenuTourExpect::kReturn;
    }
    if (state.kind == MenuTourKind::kMenu) {
        // 選べない行があるとカーソルが動かないこともあるので行の移動は確かめない
        return key == kConfirmKey ? MenuTourExpect::kOpen : MenuTourExpect::kNone;
    }
    return MenuTourExpect::kMove;
}

/** @brief 起きるはずのことが起きるまで待ち起きなければ報告して先へ進む */
bool GameSmokeTest::WaitForMenuTour(const MenuTourState& state) {
    MenuTourProgress& tour = menuTour_;
    const bool open = state.kind != MenuTourKind::kNone;
    const bool pageChanged = open && state.page != tour.before.page;
    const std::string parent = tour.parents.empty() ? std::string() : tour.parents.back();
    bool reached = true;
    std::string problem;
    switch (tour.expect) {
    case MenuTourExpect::kNone:
        return false;
    case MenuTourExpect::kAppear:
        reached = open;
        problem = "開くキーを押してもメニューが出ない";
        break;
    case MenuTourExpect::kOpen:
        reached = pageChanged;
        problem = "決定しても別のページが開かない";
        break;
    case MenuTourExpect::kReturn:
        reached = parent.empty() ? pageChanged : open && state.page == parent;
        problem = parent.empty() ? std::string("戻るを押しても前のページへ戻らない") : "戻るを押しても " + parent + " へ戻らない";
        break;
    case MenuTourExpect::kClose:
        reached = !open;
        problem = "戻るを押してもメニューが閉じない";
        break;
    case MenuTourExpect::kMove:
        reached = pageChanged || state.cursor != tour.before.cursor || state.tab != tour.before.tab;
        problem = "キーを押してもカーソルもタブも動かない";
        break;
    }
    if (!reached && ++tour.expectFrames < kReactFrames) {
        return true;
    }
    if (!reached) {
        const std::string place = tour.before.kind == MenuTourKind::kNone ? GetCurrentSceneName() : MenuTourLabel(tour.before);
        SmokeTestRunner::ReportIssue(kRouteIssue, place, problem + "（今は " + (open ? MenuTourLabel(state) : std::string("メニューが出ていない")) + "）");
    }
    // 違うページへ出た時はどこから来たかの記録も当てにならないので捨てる
    if (tour.expect == MenuTourExpect::kOpen && reached) {
        tour.parents.push_back(tour.before.page);
    } else if (tour.expect == MenuTourExpect::kReturn) {
        if (reached && !tour.parents.empty()) {
            tour.parents.pop_back();
        } else {
            tour.parents.clear();
        }
    }
    tour.expect = MenuTourExpect::kNone;
    tour.expectFrames = 0;
    return false;
}

/** @brief 今のメニューの様子から次に押すキーを決める */
uint8_t GameSmokeTest::NextMenuTourKey(const MenuTourState& state) {
    MenuTourProgress& tour = menuTour_;
    switch (state.kind) {
    case MenuTourKind::kText:
        return kBackKey;
    case MenuTourKind::kList:
    case MenuTourKind::kGrid: {
        // 最初の行・マスは開いた時に調べたので、残りの数だけ動かす（端から端へ回り込むので、どこから始めても全部通る）
        const bool grid = state.kind == MenuTourKind::kGrid;
        const int cells = grid ? state.count * state.count : state.count;
        if (tour.moves < cells - 1) {
            const int move = tour.moves++;
            if (!grid) {
                return kDownKey;
            }
            // 表は1行ぶん右へ進んだら下の行へ移る（列はそのまま、次の行も右へ回れば全部の列を通る）
            return (move + 1) % state.count == 0 ? kDownKey : kRightKey;
        }
        if (++tour.tabsDone < state.tabCount) {
            tour.moves = 0;
            return grid ? kConfirmKey : kRightKey;
        }
        return kBackKey;
    }
    case MenuTourKind::kMenu: {
        if (!tour.swept.contains(state.page)) {
            if (tour.moves < state.count - 1) {
                ++tour.moves;
                return kDownKey;
            }
            tour.swept.insert(state.page);
        }
        // 開いてよい行へカーソルを動かして決定する（無効で選べない行は、1周しても届かなければ飛ばす）
        for (const int row : state.openRows) {
            const std::string rowKey = state.page + "#" + std::to_string(row);
            if (tour.opened.contains(rowKey)) {
                continue;
            }
            if (state.cursor != row && tour.navigation++ <= state.count) {
                return kDownKey;
            }
            tour.opened.insert(rowKey);
            tour.navigation = 0;
            if (state.cursor == row) {
                return kConfirmKey;
            }
        }
        if (!state.root || state.closeWithBack) {
            return kBackKey;
        }
        // 閉じられないメニューは、次の手順が決定を押した時に一番上の行を選ぶよう、カーソルを戻してから終える
        if (state.cursor != 0 && tour.navigation++ <= state.count) {
            return kDownKey;
        }
        return kNoKey;
    }
    case MenuTourKind::kNone:
        break;
    }
    return kNoKey;
}

/** @brief 今の画面を報告に出す時の名前 */
std::string GameSmokeTest::MenuTourLabel(const MenuTourState& state) {
    std::string label = state.page;
    if (state.kind == MenuTourKind::kList) {
        label += " タブ" + std::to_string(state.tab + 1) + " 行" + std::to_string(state.cursor + 1);
    } else if (state.kind == MenuTourKind::kMenu) {
        label += " 行" + std::to_string(state.cursor + 1);
    } else if (state.kind == MenuTourKind::kGrid && state.count > 0) {
        label += " ページ" + std::to_string(state.tab + 1) + " " + std::to_string(state.cursor / state.count + 1) + "-"
            + std::to_string(state.cursor % state.count + 1);
    }
    return label;
}

} // namespace engine::game
