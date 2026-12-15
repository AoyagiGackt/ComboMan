/**
 * @file InputBuffer.h
 * @brief 入力バッファ（Nフレーム分の入力履歴を保持するシングルトン）
 *
 * 【概要】
 *   格闘ゲームや素早い操作が必要なアクションゲームでよく使われる仕組み
 *   Nフレーム以内にボタンが押されていたかを判定できるため、
 *   操作の猶予（バッファリング）やコマンド入力の検出に使える
 *
 * 【使い方】
 *   // 毎フレーム（Input::Update()の後、MyGame::Update()などで）
 *   InputBuffer::GetInstance()->Update(input_);
 *
 *   // 10フレーム以内にジャンプキーが押されていたか（接地直前の入力受け付け）
 *   if (isGrounded_ && InputBuffer::GetInstance()->WasKeyPressed(DIK_SPACE, 10)) {
 *       Jump();
 *   }
 *
 *   // 8フレーム以内にAボタンが押されていたか（コントローラー）
 *   if (InputBuffer::GetInstance()->WasButtonPressed(XINPUT_GAMEPAD_A, 8)) {
 *       Attack();
 *   }
 */
#pragma once
#include "Input.h"
#include <array>
#include <cstdint>
namespace engine::game {
using engine::Input;

/**
 * @brief 直近kHistorySizeフレーム分のキー/ボタン入力履歴をリングバッファで保持するシングルトン
 * @details Nフレーム以内に押されていたかを判定することで、入力の先行受付やコマンド判定の猶予を実現する
 */
class InputBuffer {
public:
    /** @brief 保持する最大フレーム数（60フレーム = 約1秒分） */
    static constexpr int kHistorySize = 60;

    /** @brief シングルトンインスタンスを取得する */
    static InputBuffer* GetInstance();

    /**
     * @brief 毎フレーム入力状態を記録する
     * @param input Inputクラスのポインタ（Input::Update()の後に呼ぶこと）
     */
    void Update(Input* input);

    /**
     * @brief 指定キーが直近Nフレーム以内に押されていたかを判定する
     * @param keyCode      DIK_xxx定数（例: DIK_SPACE）
     * @param withinFrames 何フレーム以内を調べるか（1〜kHistorySize）
     * @return 指定フレーム以内に一度でも押されていればtrue
     */
    bool WasKeyPressed(BYTE keyCode, int withinFrames) const;

    /**
     * @brief 指定ボタンが直近Nフレーム以内に押されていたかを判定する
     * @param button       XINPUT_GAMEPAD_xxx定数（例: XINPUT_GAMEPAD_A）
     * @param withinFrames 何フレーム以内を調べるか（1〜kHistorySize）
     * @return 指定フレーム以内に一度でも押されていればtrue
     */
    bool WasButtonPressed(WORD button, int withinFrames) const;

private:
    /** @brief 入力履歴が空のバッファを生成する */
    InputBuffer() = default;

    /** @brief 1フレーム分の入力状態スナップショット */
    struct FrameState {
        BYTE keys[Input::kKeyCount] = { }; ///< キーボード全キーの押下状態（1=押してる, 0=押してない）
        WORD buttons = 0; ///< コントローラーボタンのビットフラグ
        bool valid = false; ///< このスロットに有効なデータが入っているか
    };

    /** @brief リングバッファ形式の入力履歴（古いフレームを上書きしながら使う） */
    std::array<FrameState, kHistorySize> history_ = { };
    int head_ = 0; ///< 最新フレームが格納されているインデックス
    int count_ = 0; ///< バッファ内の有効フレーム数（最大kHistorySize）
};

} // namespace engine::game
