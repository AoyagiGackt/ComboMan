/**
 * @file ImGuiControlPanel.h
 * @brief 開発・デバッグ用のImGuiコントロールパネル
 */
#pragma once
#include "MakeAffine.h"
#include "Object3dCommon.h"
#include <functional>
#include <vector>
namespace engine::graphics {

class ImageFilter;

/** @brief ImGuiパネルで設定するデバッグ用ポイントライト */
struct EditorPointLight {
    bool enabled = true;
    Vector3 position = { 0.f, 2.f, 0.f };
    float radius = 10.f;
    Vector4 color = { 1.f, 1.f, 1.f, 1.f };
    float intensity = 2.f;
};

/** @brief 開発中に照明や演出を調整する窓口としてパネルの操作を登録済みの描画設定や再生処理に反映する */
class ImGuiControlPanel {
public:
    /** @brief 初期化時に一度だけ呼ぶ（Object3dCommon を登録する） */
    static void RegisterObject3dCommon(Object3dCommon* common);

    /** @brief ガラス割れエフェクトのテスト再生コールバックを登録する（シーン切替時は nullptr で解除する） */
    static void RegisterGlassShatterTrigger(std::function<void()> trigger);

    /** @brief デバッグ点光源を順に参照する、処理中は一覧を変更しない */
    template<class Visitor>
    static void VisitEditorPointLights(const Visitor& visitor) {
        for (const auto& light : sEditorLights) {
            visitor(light);
        }
    }

    /** @brief デバッグコントロールウィンドウを描画する（ImGuiManager::Begin/Endの間に呼ぶ） */
    static void ShowControls();

private:
    /** @brief ShowControls() から呼ばれる各ウィンドウ・セクションの描画メソッド */
    static void ShowMeshSettings();
    /** @brief マテリアルの設定欄を出す */
    static void ShowMaterialSettings();
    /** @brief ライティングの設定欄を出す */
    static void ShowLightingSettings();
    /** @brief ポストプロセス（グレースケール等）の調整スライダーを表示する */
    static void ShowPostProcessSettings();
    // アウトライン/ラジアルブラー/ディゾルブ/GPUノイズ/ガラス割れ/ライトを1ウィンドウにまとめて描画する
    static void ShowEffectAndLightSettings();
    /** @brief ShowEffectAndLightSettings() 内の各折りたたみセクション */
    static void ShowOutlineSection(ImageFilter* imgFilter);
    /** @brief 放射ブラーの設定欄を出す */
    static void ShowRadialBlurSection(ImageFilter* imgFilter);
    /** @brief ディゾルブの設定欄を出す */
    static void ShowDissolveSection(ImageFilter* imgFilter);
    /** @brief ノイズの設定欄を出す */
    static void ShowNoiseSection(ImageFilter* imgFilter);
    /** @brief ガラス割れの設定欄を出す */
    static void ShowGlassShatterSection();
    /** @brief ライトの設定欄を出す */
    static void ShowLightSection();
    /** @brief 平行光源の設定欄を出す */
    static void ShowDirectionalLightSection();
    /** @brief 点光源の設定欄を出す */
    static void ShowPointLightSection();

    static Object3dCommon* sObj3dCommon;
    static std::vector<EditorPointLight> sEditorLights;
    static std::function<void()> sGlassShatterTrigger;
};

} // namespace engine::graphics
