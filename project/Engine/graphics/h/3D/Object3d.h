/**
 * @file Object3d.h
 * @brief 3D空間に配置される個々のオブジェクトを管理・描画するファイル
 */
#pragma once
#include "PipelineHelper.h"
#include "GameObject.h"
#include "MakeAffine.h"
#include "Model.h"
#include "ObjectMaterialLayout.h"
#include <atomic>
#include <cstdint>
#include <string>
#include <wrl/client.h>
namespace engine::graphics {
using engine::GameObject;

class ModelCommon;
class Camera;
class OutlineEffect;
class Object3dCommon;
class ShadowManager;

/**
 * @brief モデルを参照し配置ごとの変換行列とマテリアルを描画時にGPU用の領域へ転送する
 * @note 1つのModel（形状データ）を複数のObject3dで共有して
 * それぞれ異なる座標（Transform）やマテリアルを持たせて描画することができます
 */
class Object3d : public GameObject {
public:
    /**
     * @brief 全てのObject3dで共通して使用するデフォルトカメラを設定する
     * @param camera 共通カメラのポインタ
     * @note 個別のカメラがセットされていないオブジェクトは、このカメラを使用して描画されます
     */
    static void SetCommonCamera(Camera* camera);

    /**
     * @brief 全Object3dで共通して使うデフォルトカメラを取得する
     * @note SkinnedObject3d等、別の描画クラスと共通カメラを共有したい場合に使う
     */
    static Camera* GetCommonCamera() {
        return sCommonCamera;
    }

    /** @brief 全Object3dで共通して使うライトマネージャーを設定する（シーンのInitializeで1回呼ぶ） */
    static void SetCommonObjectCommon(Object3dCommon* objectCommon) {
        sCommonObjectCommon = objectCommon;
    }
    /** @brief 全Object3dで共通して使うシャドウマネージャーを設定する（シーンのInitializeで1回呼ぶ） */
    static void SetCommonShadowManager(ShadowManager* shadowManager) {
        sCommonShadowManager = shadowManager;
    }

    /**
     * @brief ライト・シャドウマップのルート引数を再バインドする
     * @note OutlineEffect等でルートシグネチャを切り替えた後、CommonDrawSettings()で通常の
     *       ルートシグネチャに戻しただけではライト(slot3)/シャドウマップ(slot4)は未初期化のままになる
     *       （ルートシグネチャの切り替えは全スロットの束縛を破棄するため）
     *       通常描画に戻す際はCommonDrawSettings()の直後にこれを呼ぶこと
     */
    static void RebindCommonLighting(ID3D12GraphicsCommandList* cmd);

    /**
     * @brief 通常モデルとスキンモデルの全部で共通して使うライト空間行列を設定する（影を使う場面が毎フレーム呼ぶ）
     * @param lvp ライトのビュー×プロジェクション行列
     */
    static void SetLightViewProjection(const Matrix4x4& lvp);
    /** @brief 共通のライト空間行列を返す */
    static const Matrix4x4& GetLightViewProjection() {
        return sCommonLightVP;
    }

    /** @brief 画面外の物を描かなかった数と描いた数（1フレームぶん） */
    struct CullingStats {
        uint32_t drawn = 0; ///< 描いた数
        uint32_t culled = 0; ///< 画面外なので描かなかった数
    };
    /** @brief 画面外の物を描かない判定を使うかを設定する（比べる時に切る） */
    static void SetFrustumCullingEnabled(bool enabled) {
        sFrustumCullingEnabled = enabled;
    }
    /** @brief 画面外の物を描かない判定を使うかを返す */
    static bool IsFrustumCullingEnabled() {
        return sFrustumCullingEnabled;
    }
    /** @brief 数えた描画の数を取り出して0に戻す（フレームの描き始めに1回呼ぶ） */
    static CullingStats TakeCullingStats();

    /**
     * @brief オブジェクトを初期化して変換行列とマテリアルを既定値にする
     * @note GPUへは描画のたびにFrameUploadAllocator経由で写すので、ここでは定数バッファを作らない
     * @param modelCommon 共通描画設定のポインタ
     */
    void Initialize(ModelCommon* modelCommon);

    /**
     * @brief トランスフォームからワールド行列と当たり判定の箱を計算する
     * @note カメラと影の行列は描く直前に計算するので止めている間に呼ばなくても画面に張り付かない
     */
    void Update() override;

    /**
     * @brief オブジェクトを描画するコマンドを積む
     * @note 事前にModelCommon::CommonDrawSettings()が呼ばれている必要あり
     */
    void Draw() override;

    /**
     * @brief 並べ替えた順に続けて描く時の描画（Object3dRenderQueueから呼ぶ）
     * @param boundModel 直前に頂点とテクスチャを設定したモデル、同じなら設定し直さず、描いた後は自分のモデルになる
     * @return 描いたらtrue（モデル無し・画面外で飛ばしたらfalse）
     * @note ライトとシャドウマップの設定は、呼び出し側が並びの最初に1回だけ行う
     */
    bool DrawBatched(const Model*& boundModel);

    /**
     * @brief まとめて1回で描いてよい組の見分け（モデルの共通設定・マテリアルの中身・法線マップから作る）
     * @note 同じモデルで、この値も同じ物どうしなら、変換行列だけを変えて同じ命令で描ける
     */
    uint64_t ComputeBatchKey() const;

    /**
     * @brief 同じモデル・同じ見分けの物を、1回の描画の命令でまとめて描く（Object3dRenderQueueから呼ぶ）
     * @param objects 描く物の並び（どれも同じモデル・同じComputeBatchKeyであること）
     * @param count 並びの数
     * @param boundModel 直前に頂点とテクスチャを設定したモデル（描いた後は組のモデルになる）
     * @return 画面外で飛ばした物を除いて描いた数
     * @note ライトとシャドウマップの設定は、呼び出し側が先に1回だけ行う
     */
    static uint32_t DrawInstancedGroup(Object3d* const* objects, size_t count, const Model*& boundModel);

    /**
     * @brief 共通カメラの行列を先に計算しておく
     * @note カメラの行列は読んだ時に初めて計算されるので複数のスレッドで描く前に1つのスレッドで呼んでおく
     */
    static void PrepareParallelDraw();

    /** @brief 半透明として、不透明な物の後に奥から描くべきか（色の不透明度が1未満） */
    bool IsTranslucent() const {
        return material_.color.w < 1.0f;
    }

    /**
     * @brief シャドウパス用の描画（テクスチャなし・深度のみ）
     * @note 事前にModelCommon::BeginShadowPass()が呼ばれている必要あり
     */
    void DrawShadow();

    /** @brief アウトライン2パス描画（OutlineEffect::BeginOutlinePass()の後に呼ぶ） */
    void DrawOutline(OutlineEffect* effect);

    // SSAOノーマルキャプチャパス用描画（SSAOEffect::BeginNormalCapture()の後に呼ぶ）
    /**
     * @brief WVP行列のみをバインドしてジオメトリだけを描画する（マテリアル/テクスチャなし）
     */
    void DrawForNormalCapture();

    /** @brief この配置が参照するモデルを返す、未設定ならnullptr */
    Model* GetModel() const {
        return model_;
    }

    /**
     * @brief このオブジェクトに描画させるモデルの実体をセットする
     * @param model ModelManager等から取得したモデルのポインタ
     */
    void SetModel(Model* model) {
        model_ = model;
    }

    /**
     * @brief ファイルパスを指定して、ModelManagerからモデルを検索してセットする
     * @param filePath セットしたいモデルのファイルパス
     */
    void SetModel(const std::string& filePath);

    /**
     * @brief このオブジェクト専用のカメラをセットする（共通カメラを上書きする）
     * @param camera 個別に使用したいカメラのポインタ
     */
    void SetCamera(Camera* camera) {
        camera_ = camera;
    }

    /**
     * @brief ローカル行列を直接指定していないときに使う平行移動量を指定する
     * @param position 新しいX, Y, Z座標
     */
    void SetPosition(const Vector3& position) {
        transform_.translate = position;
    }

    /**
     * @brief アニメーション用のローカル行列を直接セットする
     * @note セットするとUpdate()内の通常のアフィン行列計算より優先される
     *       SetLocalMatrix()使用中はSetPosition() / SetRotation() / SetScale()の値は無視される
     *       通常のトランスフォーム制御に戻すにはClearLocalMatrix()を呼ぶこと
     */
    void SetLocalMatrix(const Matrix4x4& mat) {
        localMatrix_ = mat;
        useLocalMatrix_ = true;
    }

    /** @brief 外から与えたローカル行列の指定を解除する */
    void ClearLocalMatrix() {
        useLocalMatrix_ = false;
    }

    /** @brief SetLocalMatrix()で直接指定された行列を使っているか（ボーン追従中か） */
    bool IsUsingLocalMatrix() const {
        return useLocalMatrix_;
    }

    /** @brief SetLocalMatrix()で指定された行列を返す（IsUsingLocalMatrix()がfalseの間は意味を持たない） */
    const Matrix4x4& GetLocalMatrix() const {
        return localMatrix_;
    }

    /**
     * @brief ローカル行列を直接指定していないときに使う各軸の回転角をラジアンで指定する
     * @param rotation X, Y, Z軸の回転角度（ラジアン）
     */
    void SetRotation(const Vector3& rotation) {
        transform_.rotate = rotation;
    }

    /**
     * @brief ローカル行列を直接指定していないときに使う各軸の倍率を指定する
     * @param scale X, Y, Z軸のスケール倍率
     */
    void SetScale(const Vector3& scale) {
        transform_.scale = scale;
    }

    /**
     * @brief 現在のトランスフォーム（座標・回転・スケール）を取得する
     * @return const Transform& トランスフォーム構造体への参照
     */
    const Transform& GetTransform() const {
        return transform_;
    }

    /**
     * @brief ワールド座標を取得する
     * @note SetLocalMatrix()（ボーン追従など）でセットされている場合はその行列の平行移動成分を、
     *       そうでなければ通常のtransform_.translateを返す
     */
    Vector3 GetWorldPosition() const {
        if (useLocalMatrix_) {
            return { localMatrix_.m[3][0], localMatrix_.m[3][1], localMatrix_.m[3][2] };
        }
        return transform_.translate;
    }

    /**
     * @brief ライティングの有効/無効を設定する
     * @param enable 有効にする場合はtrue、無効にする場合はfalse
     */
    void SetEnableLighting(bool enable) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::enableLighting, enable ? 1 : 0);
    }

    /**
     * @brief マテリアルの基本色（RGBA）を設定する
     * @param color テクスチャ色と乗算される色（白なら変化なし）
     */
    void SetColor(const Vector4& color) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::color, color);
    }

    /**
     * @brief スペキュラ（鏡面反射）の色を設定する
     * @param color 反射色（白ならハイライトが白くなる）
     */
    void SetSpecularColor(const Vector3& color) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::specularColor, color);
    }

    /**
     * @brief 光沢度（スペキュラの鋭さ）を設定する
     * @param shininess 大きいほどシャープな光沢（8〜256程度が目安）
     */
    void SetShininess(float shininess) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::shininess, shininess);
    }

    /** @brief キューブマップを使うかを設定する */
    void SetUseCubemap(bool enable) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::useCubemap, enable ? 1 : 0);
    }

    /** @brief テクスチャを使うかを設定する */
    void SetUseTexture(bool enable) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::useTexture, enable ? 1 : 0);
    }

    /** @brief 環境マップの強さを設定する */
    void SetEnvMapIntensity(float intensity) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::envMapIntensity, intensity);
    }

    /** @brief リムライトの色を設定する */
    void SetRimColor(const Vector3& color) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::rimColor, color);
    }
    /** @brief 輪郭の明るさの集中度を描画用のマテリアルに記録する */
    void SetRimPower(float power) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::rimPower, power);
    }
    /** @brief 輪郭に加える光の強度を描画用のマテリアルに記録する */
    void SetRimIntensity(float intensity) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::rimIntensity, intensity);
    }
    /** @brief このオブジェクトの描画でリムライトを適用するかを指定する */
    void SetEnableRim(bool enable) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::enableRim, enable ? 1 : 0);
    }
    /** @brief UVの変換行列を設定する */
    void SetUVTransform(const Matrix4x4& m) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::uvTransform, m);
    }

    /**
     * @brief 法線マップテクスチャを読み込んで設定してuseNormalMapフラグを有効にする
     * @param filePath 法線マップ画像のファイルパス
     */
    void SetNormalMap(const std::string& filePath);
    /** @brief 法線マップを使うかを設定する */
    void SetUseNormalMap(bool enable) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::useNormalMap, enable ? 1 : 0);
    }

    /** @brief 物理ベースの陰影計算で使う金属度をマテリアルに記録する */
    void SetMetallic(float v) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::metallic, v);
    }
    /** @brief 表面の粗さを設定する */
    void SetRoughness(float v) {
        pipelineHelper::SetMaterialValue(&material_, &ObjectMaterialLayout::roughness, v);
    }
    /** @brief 陰影の計算をPBRにする */
    void SetShadingTypePBR() {
        material_.shadingType = kPbrShadingType;
        lockShadingType_ = true;
    }
    /** @brief 陰影の計算方法を固定してエディタから変えられないようにする */
    void LockShadingType(bool lock = true) {
        lockShadingType_ = lock;
    }

private:
    /** @brief 現在の変換行列を、このフレームの描画用領域へコピーしてアドレスを返す */
    D3D12_GPU_VIRTUAL_ADDRESS UploadTransform();
    /** @brief 現在のマテリアルを、このフレームの描画用領域へコピーしてアドレスを返す */
    D3D12_GPU_VIRTUAL_ADDRESS UploadMaterial();
    static constexpr int kPbrShadingType = 5;
    /**
     * @brief GPUに送るための座標変換行列データ
     */
    struct TransformationMatrix {
        Matrix4x4 wvp; ///< ワールド・ビュー・プロジェクション行列
        Matrix4x4 world; ///< ワールド行列
        Matrix4x4 worldInverseTranspose; ///< Worldの逆転置行列（非均一スケール対応法線変換用）
        Matrix4x4 lightVP; ///< ライト空間のビュープロジェクション行列（シャドウ用）
    };

    /** @brief 全オブジェクトで共通して使うカメラのポインタ */
    static Camera* sCommonCamera;

    /** @brief 全オブジェクトで共通して使うライト空間行列 */
    static Matrix4x4 sCommonLightVP;

    /** @brief 画面外の物を描かない判定を使うか */
    static bool sFrustumCullingEnabled;
    /** @brief このフレームに描いた数と、画面外なので描かなかった数（並列の記録からも数えるのでatomic） */
    static std::atomic<uint32_t> sDrawnCount;
    static std::atomic<uint32_t> sCulledCount;

    /** @brief トランスフォームからワールド行列と法線用の行列を計算する */
    void UpdateWorldMatrix();
    /** @brief 今のカメラとライトから描画に使う行列を計算する（どの描き方でも画面外の判定より前に呼ぶ） */
    void RefreshViewMatrices();
    /** @brief 今の変換行列で、モデルを囲む箱が画面に映る範囲の外に完全に出ているか */
    bool IsOutsideView() const;
    /** @brief 今の変換行列で、モデルを囲む箱がシャドウマップに映る範囲の外に完全に出ているか */
    bool IsOutsideShadowView() const;
    /** @brief 画面外の判定をして数を数え、描くべきならtrueを返す（DrawとDrawBatchedで共通） */
    bool PassesViewCulling();
    /** @brief マテリアル・座標変換・法線マップを設定する（DrawとDrawBatchedで共通） */
    void BindObjectConstants(ID3D12GraphicsCommandList* commandList);
    /** @brief 法線マップを設定する（未設定ならモデルのテクスチャで代わりにする） */
    void BindNormalMap(ID3D12GraphicsCommandList* commandList) const;
    /** @brief 画面外の判定を済ませた後に、定数を設定して1体描く（DrawBatchedとまとめ描きの1体だけの時で共通） */
    void DrawPrepared(ID3D12GraphicsCommandList* commandList, const Model*& boundModel);

    /** @brief RebindCommonLighting()で使う共通ライト/シャドウマネージャー */
    static Object3dCommon* sCommonObjectCommon;
    static ShadowManager* sCommonShadowManager;

    /** @brief 共通描画設定のポインタ */
    ModelCommon* modelCommon_ = nullptr;

    /** @brief このオブジェクトが描画するモデルデータのポインタ */
    Model* model_ = nullptr;

    /** @brief このオブジェクト専用のカメラ（nullptrの場合は共通カメラを使う） */
    Camera* camera_ = nullptr;

    /** @brief オブジェクトのトランスフォーム（初期値はスケール1、原点） */
    Transform transform_ = { { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };

    // 描画データ（GPUへは描画のたびにFrameUploadAllocatorで写す）

    /** @brief 座標変換行列（ワールド行列はUpdate、カメラと影の行列は描く直前に計算する） */
    TransformationMatrix transformationMatrix_ {};

    /** @brief ワールド行列を一度でも計算したか（Updateの前に描かれた時に備える） */
    bool worldMatrixReady_ = false;

    /** @brief マテリアル（Set～ で書き換え、描画のたびにGPU用の領域へ写す） */
    ObjectMaterialLayout material_ {};

    /** @brief SetShadingTypePBR()等でロックするとLightManagerの毎フレーム上書きを防ぐ */
    bool lockShadingType_ = false;

    /** @brief アニメーション用ローカル行列 */
    Matrix4x4 localMatrix_ = MakeIdentity4x4();
    bool useLocalMatrix_ = false;

    /** @brief 法線マップのテクスチャファイルパス（空なら無効） */
    std::string normalMapFilePath_;
};

} // namespace engine::graphics
