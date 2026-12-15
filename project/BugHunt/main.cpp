/** @file main.cpp
 * @brief バグ探しの起動役（ゲームを--bug-huntで立ち上げ、終わるまで待って、見つけた不具合を一覧にして出す）
 * @note 共通の進行と監視はエンジンが、ステージや武器の操作と検査はゲームが受け持つ
 *       このプロジェクトは起動と結果の読み取りだけを受け持つ、手順の表は同じフォルダのbug_hunt.json
 *       使い方: BugHuntをスタートアッププロジェクトにして実行する（先にGameをビルドしておく）
 *       --exe <名前>で同じフォルダの起動先を選べる、省略するとGame.exeを使う
 *       ゲームの作業フォルダはexeの場所から上へたどってResourcesがあるフォルダを探す、見つからない時は--project <フォルダ>で渡す
 *       引数に--realtimeを付けると、人が見られるふだんの速さで遊ぶ、--runs NでN回続けて回す（付けなければ起動した時に聞く）
 *       QまたはCtrl+Cで中断する、終了コードは0が異常なし、1が問題あり、2が停止や起動失敗、4が中断
 *       通常は前回の記録から変わった所を回して--allを付けると全部回す、記録が無い時は全部回す
 *       不具合が見つかるとsmoke_test/replay_～.jsonに再生ファイルが書かれる、--replay <ファイル>を付けて実行するか、
 *       回し終えた後に聞かれた時にyと答えると、同じ動きを見つけた所の少し手前までは速回しで、そこからふつうの速さで見られる
 *       AIと比べる時は--agent qtable（表のQ学習）か--agent network（ニューラルネット）を付けると、手順の表の自由に遊ぶ区間をAIに任せる
 *       起動した時にcと答えるか--compareを付けると、今の手順・表・ネットを同じ種の組で順番に回して最後に比べた表を出してAiPlaytestにcompare_～.mdを書く
 *       2回以上回す時と比べる時は、ゲームを4つまで同時に一番速い速さで回す（--lanes Nで数を変えられる、--lanes 1なら1回ずつ）
 *       --seed Nを付けると1回目を種N、2回目からをN+1… で回す（手法を変えても同じ種の組で比べられる）、結果はダウンロードのAiPlaytestのruns.csvに1回1行で足す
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
