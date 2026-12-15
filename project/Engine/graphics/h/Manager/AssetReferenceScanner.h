/**
 * @file AssetReferenceScanner.h
 * @brief 設定ファイルに書かれた素材が、ディスクとpakに揃っているかを調べるクラスのファイル
 */
#pragma once
#include <stop_token>

namespace engine {
class AssetPack;
class DirectXCommon;
}

namespace engine::graphics {
class ModelCommon;

/**
 * @brief 素材を参照する設定をたどり、ディスクとパックの不足を調べる
 * @note pakには全シーンを1回Initした時に読んだ素材しか入らないので、途中で初めて読む素材が漏れる
 *       ResourcesのJSONに書かれた素材を全部集め、pakを作る最後に足りない物を読み込んで足す
 */
class AssetReferenceScanner {
public:
    /**
     * @brief 開発用の素材フォルダに実在しない参照を警告する
     * @param stop 途中でやめる合図（別のスレッドで動かしてゲームの終了時に待たせないために使う）
     */
    static void CheckDisk(const std::stop_token& stop = {});
    /** @brief 未収録のモデルと画像を読み込み、残った参照を報告する */
    static void CompleteCook(AssetPack& pack, DirectXCommon* device, ModelCommon* modelCommon);
};
} // namespace engine::graphics
