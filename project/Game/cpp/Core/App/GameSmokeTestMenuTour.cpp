/**
 * @file GameSmokeTestMenuTour.cpp
 * @brief 自動テストプレイで、メニューの行・タブ・マスを1つずつ選んで文字のはみ出しを調べる手順（menuTour）を実装するファイル
 * @note メニューの様子は今の画面の GetMenuTourState から読むので、メニューに行を足しても手順の表を書き足さなくてよい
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
constexpr uint8_t kPauseKey = DIK_P; // ポーズを開くキー（input_bindings.json の Pause と同じ）
constexpr uint8_t kDownKey = DIK_DOWN; // 下の行へ
constexpr uint8_t kRightKey = DIK_RIGHT; // 右のマス・次のタブへ
constexpr uint8_t kConfirmKey = DIK_RETURN; // 決定（行を開く・図鑑のページを切り替える）
constexpr uint8_t kBackKey = DIK_BACK; // 戻る（ページを閉じる・ポーズを閉じる）
constexpr uint8_t kNoKey = 0; // 押すキーが無い（見終わった）
} // namespace

/** @brief menuTour の手順を1フレーム進める */
bool GameSmokeTest::UpdateMenuTour(const SmokeTestStep& step) {
    MenuTourProgress& tour = menuTour_;
    // once の手順は、ステージのポーズを一度見回したら後のステージでは飛ばす（中身は毎回同じなので）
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
        return finish("時間切れ");
    }
    // 押したキーは次のフレームに離し、画面が落ち着くまで待つ（押した瞬間の判定が1回だけ起きる）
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
    if (state.kind == MenuTourKind::kNone) {
        // ステージではポーズを開いてから回る（1回だけ、閉じた後にまた開かないように）
        if (!tour.pauseRequested && GetCurrentSceneName() == kGameplaySceneName) {
            tour.pauseRequested = true;
            menuTourDoneInStage_ = true;
            tour.heldKey = kPauseKey;
            runner_.InjectKey(kPauseKey, true);
            return false;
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
    runner_.InjectKey(key, true);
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
