/** @file BugHuntOptions.h
 * @brief バグ探しの起動設定とコンソール入力
 */
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace bugHunt {
inline constexpr const wchar_t* kRealtimeFlag = L"--realtime"; ///< 人が見られるふだんの速さで回す
inline constexpr const wchar_t* kAllFlag = L"--all"; ///< 前回の記録に関係なく全部回す
inline constexpr uint32_t kNoSeed = 0; ///< 種を決めずに手順の表どおりにする印
inline constexpr const wchar_t* kReplayFlag = L"--replay"; ///< 再生ファイルから同じ動きをもう一度見る（続けてファイルの場所を書く）
inline constexpr int kExitInterrupted = 4; ///< 人が途中で止めた
inline constexpr int kExitPassed = 0; ///< 不具合なしで最後まで回った
inline constexpr int kExitIssuesFound = 1; ///< 最後まで回ったが不具合が見つかった
inline constexpr int kExitFailed = 2; ///< 途中で止まった・落ちた・起動できなかった

inline constexpr int kFirstRun = 1; ///< 最初の回の番号
inline constexpr int kDefaultSpeed = 0; ///< ゲームの設定で速さを決める印

/** @brief コマンドラインと対話で決める実行設定 */
struct BugHuntOptions {
    std::filesystem::path gameExe; ///< 起動するゲーム
    std::filesystem::path projectDirectory; ///< ゲームの作業フォルダ
    std::optional<std::wstring> method; ///< 記録に使う手法名
    std::optional<std::wstring> directory; ///< 指定された記録の保存先
    std::optional<std::wstring> agent; ///< 指定された学び方
    std::wstring replayPath; ///< 直接再生するファイル
    bool realtime{}; ///< ふだんの速さで回すか
    bool compare{}; ///< 手法を比べるか
    bool all{}; ///< 全部のステージを回すか
    int runCount{}; ///< 手法ごとの回数
    int lanes{}; ///< 同時に回すゲームの数
    uint32_t seed = kNoSeed; ///< 最初の回の種

    /** @brief 引数と対話の入力を読み、起動できる設定なら成功を返す */
    int Read(int argc, wchar_t* argv[]);
};

/** @brief 結果を読めるようにコンソールで Enter を待つ */
void WaitForEnterIfInteractive();
/** @brief 見つけた所を再生するか聞く */
bool AskReplay();
/** @brief 表示用に場所を UTF-8 の文字にする */
std::string ToUtf8(const std::filesystem::path& path);
} // namespace bugHunt
