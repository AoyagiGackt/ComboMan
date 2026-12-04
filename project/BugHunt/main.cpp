/** @file main.cpp
 * @brief バグ探しの起動役（ゲームを --bug-hunt で立ち上げ、終わるまで待って、見つけた不具合を一覧にして出す）
 * @note 共通の進行と監視はエンジンが、ステージや武器の操作と検査はゲームが受け持つ
 *       このプロジェクトは起動と結果の読み取りだけを受け持つ、手順の表は同じフォルダの bug_hunt.json
 *       使い方: BugHunt をスタートアッププロジェクトにして実行する（先に Game をビルドしておく）
 *       --exe <名前> で同じフォルダの起動先を選べる、省略すると Game.exe を使う
 *       引数に --realtime を付けると、人が見られるふだんの速さで遊ぶ、--runs N で N 回続けて回す（付けなければ起動した時に聞く）
 *       Q または Ctrl+C で中断する、終了コードは 0 が異常なし、1 が問題あり、2 が停止や起動失敗、4 が中断
 *       通常は前回の記録から変わった所を回し、--all を付けると全部回す、記録が無い時は全部回す
 *       不具合が見つかると smoke_test/replay_～.json に再生ファイルが書かれる、--replay <ファイル> を付けて実行するか、
 *       回し終えた後に聞かれた時に y と答えると、同じ動きを見つけた所の少し手前までは速回しで、そこからふつうの速さで見られる
 *       AI と比べる時は --agent qtable（表の Q 学習）か --agent network（ニューラルネット）を付けると、手順の表の自由に遊ぶ区間を AI に任せる
 *       起動した時に c と答えるか --compare を付けると、今の手順・表・ネットを同じ種の組で順番に回し、最後に比べた表を出して AiPlaytest に compare_～.md を書く
 *       2回以上回す時と比べる時は、ゲームを4つまで同時に一番速い速さで回す（--lanes N で数を変えられる、--lanes 1 なら1回ずつ）
 *       --seed N を付けると1回目を種 N、2回目からを N+1… で回す（手法を変えても同じ種の組で比べられる）、結果はダウンロードの AiPlaytest の runs.csv に1回1行で足す
 */
#include "BugHuntRunner.h"

/** @brief 起動時の窓を覚え、設定を読んでバグ探しを実行する */
int wmain(int argc, wchar_t* argv[]) {
    const HWND consoleWindow = GetForegroundWindow();
    bugHunt::BugHuntOptions options;
    const int status = options.Read(argc, argv);
    if (status != bugHunt::kExitPassed) {
        return status;
    }
    bugHunt::BugHuntReport report;
    bugHunt::BugHuntRunner runner(consoleWindow, options, report);
    return runner.Run();
}
