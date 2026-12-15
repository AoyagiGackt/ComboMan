/**
 * @file ImageFilter.h
 * @brief 画面全体にポストプロセスフィルター（ブラー・アウトライン・ディゾルブ等）を適用するファイル
 */
#pragma once
#include "DirectXCommon.h"
#include "PostEffectFullscreenPass.h" // IPostEffectSource
#include "SrvManager.h"
#include <wrl/client.h>
namespace engine::graphics {

/**
 * @brief シーンをオフスクリーンテクスチャにキャプチャして各種ポストプロセスをフルスクリーンクワッドで合成するシングルトンクラス
 * @note Box/Gaussianは水平→垂直の2パス、その他モードはシングルパスで実行する
 */
class ImageFilter : public IPostEffectSource {
public:
    /** @brief 適用するポストプロセスの種類 */
    enum class Mode { kBox,
        kGaussian,
        kPrewittEdge,
        kDepthOutline,
        kRadialBlur,
        kDissolve,
        kNoiseGen };

    /**
     * @brief ImageFilterの唯一のインスタンスを取得する
     * @return ImageFilter* シングルトンインスタンスへのポインタ
     */
    static ImageFilter* GetInstance() {
        static ImageFilter sInstance;
        return &sInstance;
    }

    /**
     * @brief オフスクリーンテクスチャ・定数バッファ・PSOを作成して初期化する
     * @param dxCommon DirectX基盤（デバイス・コマンドリスト取得に使用）
     * @param srvManager SRVを割り当てるマネージャー
     */
    void Initialize(engine::DirectXCommon* dxCommon, SrvManager* srvManager);

    /** @brief GPUリソースをすべて解放して終了する */
    void Finalize();

    /** @brief オフスクリーンテクスチャをレンダーターゲットとしてバインドしてシーン描画を開始する */
    void BeginScene() override;

    /** @brief シーン描画を終了する（読む状態への切り替えはRenderPassGraphがパスの宣言から入れる） */
    void EndScene() override;

    /**
     * @brief 現在のモードに応じたフィルターをバックバッファに適用する
     * @param srvManager シェーダーリソースのGPUハンドル取得に使用
     */
    void Apply(SrvManager* srvManager) override;

    /** @brief フィルターの有効・無効を切り替える */
    void SetEnabled(bool v) {
        enabled_ = v;
    }
    /** @brief フィルターが有効かどうかを返す */
    bool IsEnabled() const override {
        return enabled_;
    }
    /** @brief 適用するフィルターモードを変更する（カーネルを自動再計算） */
    void SetMode(Mode mode) {
        mode_ = mode;
        RebuildKernel();
    }
    /** @brief 現在のフィルターモードを返す */
    Mode GetMode() const {
        return mode_;
    }

    // Box / Gaussianパラメータ
    /** @brief ボックスぼかしの片側のサンプル数を指定しぼかしモードなら重みを再計算する */
    void SetRadius(int r);
    /** @brief カーネル構築時に上限と下限を適用する前の指定半径を返す */
    int GetRadius() const {
        return boxRadius_;
    }
    /** @brief ガウス分布の広がりを指定しぼかしモードなら重みを再計算する */
    void SetSigma(float s);
    /** @brief Gaussianフィルターの標準偏差σを返す */
    float GetSigma() const {
        return gaussianSigma_;
    }

    /** @brief 輝度または深度の差を輪郭と見なすしきい値を初期化済みの定数に書き込む */
    void SetOutlineThreshold(float t) {
        if (outlineCb_) {
            outlineCb_->threshold = t;
        }
    }
    /** @brief 輪郭を検出するしきい値を返す、定数バッファの確保前は既定値を使う */
    float GetOutlineThreshold() const {
        return outlineCb_ ? outlineCb_->threshold : kDefaultOutlineThreshold;
    }
    /** @brief 輪郭の強さを定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetOutlineStrength(float s) {
        if (outlineCb_) {
            outlineCb_->edgeStrength = s;
        }
    }
    /** @brief 輪郭の強さを返す、定数バッファの確保前は既定値を使う */
    float GetOutlineStrength() const {
        return outlineCb_ ? outlineCb_->edgeStrength : kDefaultOutlineStrength;
    }
    /** @brief 輪郭の色を設定する */
    void SetOutlineColor(float r, float g, float b, float a = 1.0f) {
        if (!outlineCb_) {
            return;
        }
        outlineCb_->outlineR = r;
        outlineCb_->outlineG = g;
        outlineCb_->outlineB = b;
        outlineCb_->outlineA = a;
    }
    /** @brief 輪郭の色をoutへ入れる */
    void GetOutlineColor(float out[4]) const {
        if (!outlineCb_) {
            out[0] = out[1] = out[2] = 0.f;
            out[3] = 1.f;
            return;
        }
        out[0] = outlineCb_->outlineR;
        out[1] = outlineCb_->outlineG;
        out[2] = outlineCb_->outlineB;
        out[3] = outlineCb_->outlineA;
    }

    /** @brief 深度の差を輪郭に反映する倍率を初期化後に指定する */
    void SetDepthScale(float s) {
        if (outlineCb_) {
            outlineCb_->depthScale = s;
        }
    }
    /** @brief 深度の倍率を返す、定数バッファの確保前は既定値を使う */
    float GetDepthScale() const {
        return outlineCb_ ? outlineCb_->depthScale : kDefaultDepthScale;
    }

    /** @brief 放射ブラーの収束点を画面のUV座標で指定する */
    void SetRadialCenter(float x, float y) {
        if (!radialBlurCb_) {
            return;
        }
        radialBlurCb_->centerX = x;
        radialBlurCb_->centerY = y;
    }
    /** @brief 放射ブラーの中心のXを返す、定数バッファの確保前は0.5を使う */
    float GetRadialCenterX() const {
        return radialBlurCb_ ? radialBlurCb_->centerX : 0.5f;
    }
    /** @brief 放射ブラーの中心のYを返す、定数バッファの確保前は0.5を使う */
    float GetRadialCenterY() const {
        return radialBlurCb_ ? radialBlurCb_->centerY : 0.5f;
    }
    /** @brief 放射ブラーの強さを定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetRadialStrength(float s) {
        if (radialBlurCb_) {
            radialBlurCb_->strength = s;
        }
    }
    /** @brief 放射ブラーの強さを返す、定数バッファの確保前は既定値を使う */
    float GetRadialStrength() const {
        return radialBlurCb_ ? radialBlurCb_->strength : kDefaultRadialStrength;
    }
    /** @brief 放射ブラーのサンプル数を定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetRadialSampleCount(int n) {
        if (radialBlurCb_) {
            radialBlurCb_->sampleCount = n;
        }
    }
    /** @brief 放射ブラーのサンプル数を返す、定数バッファの確保前は既定値を使う */
    int GetRadialSampleCount() const {
        return radialBlurCb_ ? radialBlurCb_->sampleCount : kDefaultRadialSampleCount;
    }

    /** @brief マスクから溶解範囲を決めるしきい値を初期化後に指定する */
    void SetDissolveThreshold(float t) {
        if (dissolveCb_) {
            dissolveCb_->threshold = t;
        }
    }
    /** @brief ディゾルブのしきい値を返す、定数バッファの確保前は0.0を使う */
    float GetDissolveThreshold() const {
        return dissolveCb_ ? dissolveCb_->threshold : 0.0f;
    }
    /** @brief ディゾルブの縁の幅を定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetDissolveEdgeWidth(float w) {
        if (dissolveCb_) {
            dissolveCb_->edgeWidth = w;
        }
    }
    /** @brief ディゾルブの縁の幅を返す、定数バッファの確保前は既定値を使う */
    float GetDissolveEdgeWidth() const {
        return dissolveCb_ ? dissolveCb_->edgeWidth : kDefaultDissolveEdgeWidth;
    }
    /** @brief ディゾルブの縁の色を設定する */
    void SetDissolveEdgeColor(float r, float g, float b, float a = 1.0f) {
        if (!dissolveCb_) {
            return;
        }
        dissolveCb_->edgeR = r;
        dissolveCb_->edgeG = g;
        dissolveCb_->edgeB = b;
        dissolveCb_->edgeA = a;
    }
    /** @brief ディゾルブの縁の色をoutへ入れる */
    void GetDissolveEdgeColor(float out[4]) const {
        if (!dissolveCb_) {
            out[0] = 1.f;
            out[1] = 0.5f;
            out[2] = 0.f;
            out[3] = 1.f;
            return;
        }
        out[0] = dissolveCb_->edgeR;
        out[1] = dissolveCb_->edgeG;
        out[2] = dissolveCb_->edgeB;
        out[3] = dissolveCb_->edgeA;
    }
    /** @brief 0は先頭のマスク、それ以外の値は2枚目のマスクを選ぶ */
    void SetDissolveMaskIndex(int i) {
        dissolveMaskIndex_ = (i == 0) ? 0 : 1;
    }
    /** @brief 選択中のマスクを0または1で返す */
    int GetDissolveMaskIndex() const {
        return dissolveMaskIndex_;
    }

    /** @brief ノイズの模様を横・縦に拡縮する倍率を初期化後に指定する */
    void SetNoiseScale(float x, float y) {
        if (!noiseGenCb_) {
            return;
        }
        noiseGenCb_->scaleX = x;
        noiseGenCb_->scaleY = y;
    }
    /** @brief ノイズの横の拡大率を返す、定数バッファの確保前は既定値を使う */
    float GetNoiseScaleX() const {
        return noiseGenCb_ ? noiseGenCb_->scaleX : kDefaultNoiseScale;
    }
    /** @brief ノイズの縦の拡大率を返す、定数バッファの確保前は既定値を使う */
    float GetNoiseScaleY() const {
        return noiseGenCb_ ? noiseGenCb_->scaleY : kDefaultNoiseScale;
    }
    /** @brief 時間変化の基準になる手動シードを保持する */
    void SetNoiseSeed(float s) {
        noiseManualSeed_ = s;
    }
    /** @brief アニメーションの進行に依存しない手動設定のシード値を返す */
    float GetNoiseSeed() const {
        return noiseManualSeed_;
    }
    /** @brief ノイズのオクターブ数を定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetNoiseOctaves(int n) {
        if (noiseGenCb_) {
            noiseGenCb_->octaves = n;
        }
    }
    /** @brief ノイズのオクターブ数を返す、定数バッファの確保前は既定値を使う */
    int GetNoiseOctaves() const {
        return noiseGenCb_ ? noiseGenCb_->octaves : kDefaultNoiseOctaves;
    }
    /** @brief ノイズのオクターブごとの振幅の減り方を定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetNoisePersistence(float p) {
        if (noiseGenCb_) {
            noiseGenCb_->persistence = p;
        }
    }
    /** @brief ノイズのオクターブごとの振幅の減り方を返す、定数バッファの確保前は0.5を使う */
    float GetNoisePersistence() const {
        return noiseGenCb_ ? noiseGenCb_->persistence : 0.5f;
    }
    /** @brief ノイズのオクターブごとの周波数の増え方を定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetNoiseLacunarity(float l) {
        if (noiseGenCb_) {
            noiseGenCb_->lacunarity = l;
        }
    }
    /** @brief ノイズのオクターブごとの周波数の増え方を返す、定数バッファの確保前は2.0を使う */
    float GetNoiseLacunarity() const {
        return noiseGenCb_ ? noiseGenCb_->lacunarity : 2.0f;
    }
    /** @brief ノイズの色の付け方を定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetNoiseColorMode(int m) {
        if (noiseGenCb_) {
            noiseGenCb_->colorMode = m;
        }
    }
    /** @brief ノイズの色の付け方を返す、定数バッファの確保前は0を使う */
    int GetNoiseColorMode() const {
        return noiseGenCb_ ? noiseGenCb_->colorMode : 0;
    }
    /** @brief ノイズの不透明度を定数バッファに反映する、バッファ確保後に呼ぶ */
    void SetNoiseOpacity(float o) {
        if (noiseGenCb_) {
            noiseGenCb_->opacity = o;
        }
    }
    /** @brief ノイズの不透明度を返す、定数バッファの確保前は1.0を使う */
    float GetNoiseOpacity() const {
        return noiseGenCb_ ? noiseGenCb_->opacity : 1.0f;
    }
    /** @brief ノイズを時間で動かすかを設定する */
    void SetNoiseAnimate(bool v) {
        animateNoise_ = v;
    }
    /** @brief ノイズを時間で動かすかを返す */
    bool GetNoiseAnimate() const {
        return animateNoise_;
    }
    /** @brief ノイズの動く速さを設定する */
    void SetNoiseSpeed(float s) {
        noiseSpeed_ = s;
    }
    /** @brief ノイズの動く速さを返す */
    float GetNoiseSpeed() const {
        return noiseSpeed_;
    }
    /** @brief ノイズの時間を最初に戻す */
    void ResetNoiseTime() {
        noiseTime_ = 0.0f;
    }

    /** @brief シーンキャプチャ用RTVハンドルを返す（ImGui等が直接バインドする場合に使用） */
    D3D12_CPU_DESCRIPTOR_HANDLE GetSceneRTVHandle() const override {
        return sceneRtvHandle_;
    }
    /** @brief シーンキャプチャ用のテクスチャを返す（画面を写し取る演出が使う） */
    ID3D12Resource* GetSceneTexture() const override {
        return sceneTexture_.Get();
    }

private:
    // フィルタの既定値
    static constexpr float kDefaultOutlineThreshold = 0.05f;
    static constexpr float kDefaultOutlineStrength = 5.0f;
    static constexpr float kDefaultDepthScale = 100.0f;
    static constexpr float kDefaultRadialStrength = 0.1f;
    static constexpr int kDefaultRadialSampleCount = 16;
    static constexpr float kDefaultDissolveEdgeWidth = 0.05f;
    static constexpr float kDefaultNoiseScale = 4.0f;
    static constexpr int kDefaultNoiseOctaves = 4;

    /** @brief 画像フィルターの既定状態を作る */
    ImageFilter() = default;
    /** @brief 所有する資源はメンバのデストラクタで解放する */
    ~ImageFilter() = default;
    ImageFilter(const ImageFilter&) = delete;
    ImageFilter& operator=(const ImageFilter&) = delete;

    /** @brief ブラーを使うモードのとき半径とシグマからカーネルの重みを作り直す */
    void RebuildKernel();

    /** @brief 輪郭線の定数バッファを作り、1テクセルの大きさと調整値を入れる */
    void InitOutlineConstants(engine::DirectXCommon* dxCommon, float rw, float rh);
    /** @brief ディゾルブの定数バッファを作り、調整値を入れる */
    void InitDissolveConstants(engine::DirectXCommon* dxCommon);
    /** @brief ノイズの定数バッファを作り、調整値を入れる */
    void InitNoiseConstants(engine::DirectXCommon* dxCommon);
    /** @brief 調整値を読み込み、ブラーやノイズなど各フィルタの定数バッファを作る */
    void InitConstantBuffers(engine::DirectXCommon* dxCommon, uint32_t width, uint32_t height);
    /** @brief 各フィルタで使うルートシグネチャを作る */
    void InitRootSignatures(engine::DirectXCommon* dxCommon);
    /** @brief 各フィルタのシェーダーをコンパイルしパイプラインステートを作る */
    void InitPipelineStates(engine::DirectXCommon* dxCommon);

    // Filter Mode Strategyパターン
    // Modeごとに異なるバックバッファへの適用処理（ルートシグネチャ/PSO選択・パス数）を切り替える
    /**
     * @brief モードごとのバックバッファ適用処理を切り替えるStrategyパターンの基底インターフェース
     */
    class IFilterMode {
    public:
        /** @brief 派生クラスを基底クラスから正しく破棄できるようにする仮想デストラクタ */
        virtual ~IFilterMode() = default;
        virtual void Apply(ImageFilter& filter, ID3D12GraphicsCommandList* cmd, SrvManager* srvManager,
            const D3D12_VIEWPORT& vp, const D3D12_RECT& scissor, D3D12_CPU_DESCRIPTOR_HANDLE backRtv) const = 0;
        /** @brief ぼかしの重みを書き込み使う半径を返す */
        virtual int BuildKernel(const ImageFilter&, float*) const {
            return 0;
        }
        /** @brief ぼかしカーネル（半径・シグマから作る重み）を使うモードか */
        virtual bool UsesBlurKernel() const {
            return false;
        }
    };
    /**
     * @brief ボックス/ガウシアンぼかしを水平パス→垂直パスの2パスで適用する
     */
    class BoxGaussianFilterMode : public IFilterMode {
    public:
        /** @brief 選んだフィルターがぼかしのカーネルを使うかを返す */
        bool UsesBlurKernel() const override {
            return true;
        }
        /** @brief ぼかし描画に使うパイプラインを返す */
        virtual ID3D12PipelineState* GetPipeline(const ImageFilter& filter) const = 0;
        /** @brief 水平パス（sceneTexture→intermediateTexture）→垂直パス（intermediateTexture→backbuffer）の順に描画する */
        void Apply(ImageFilter&, ID3D12GraphicsCommandList*, SrvManager*, const D3D12_VIEWPORT&, const D3D12_RECT&, D3D12_CPU_DESCRIPTOR_HANDLE) const override;
    };
    /** @brief 均等な重みとボックス用パイプラインでぼかす */
    class BoxFilterMode : public BoxGaussianFilterMode {
    public:
        /** @brief ボックス用パイプラインを返す */
        ID3D12PipelineState* GetPipeline(const ImageFilter& filter) const override {
            return filter.boxPso_.Get();
        }
        /** @brief 均等な重みを書き込み半径を返す */
        int BuildKernel(const ImageFilter& filter, float* weights) const override;
    };
    /** @brief 正規分布の重みとガウス用パイプラインでぼかす */
    class GaussianFilterMode : public BoxGaussianFilterMode {
    public:
        /** @brief ガウス用パイプラインを返す */
        ID3D12PipelineState* GetPipeline(const ImageFilter& filter) const override {
            return filter.gaussianPso_.Get();
        }
        /** @brief 合計1の正規分布の重みを書き込み半径を返す */
        int BuildKernel(const ImageFilter& filter, float* weights) const override;
    };
    /**
     * @brief Prewittオペレータによる輝度ベースのエッジ検出をシングルパスで適用する
     */
    class PrewittEdgeFilterMode : public IFilterMode {
    public:
        /** @brief シーンテクスチャからエッジを検出してバックバッファへ描画する */
        void Apply(ImageFilter&, ID3D12GraphicsCommandList*, SrvManager*, const D3D12_VIEWPORT&, const D3D12_RECT&, D3D12_CPU_DESCRIPTOR_HANDLE) const override;
    };
    /**
     * @brief 深度バッファの差分からアウトラインを検出してシングルパスで適用する
     */
    class DepthOutlineFilterMode : public IFilterMode {
    public:
        /** @brief 深度バッファをSRV状態に一時遷移させ、シーンと深度の2テクスチャからアウトラインを描画する */
        void Apply(ImageFilter&, ID3D12GraphicsCommandList*, SrvManager*, const D3D12_VIEWPORT&, const D3D12_RECT&, D3D12_CPU_DESCRIPTOR_HANDLE) const override;
    };
    /**
     * @brief 指定した中心点から放射状にぼかすラジアルブラーをシングルパスで適用する
     */
    class RadialBlurFilterMode : public IFilterMode {
    public:
        /** @brief シーンテクスチャに対して放射状サンプリングでブラーをかけて描画する */
        void Apply(ImageFilter&, ID3D12GraphicsCommandList*, SrvManager*, const D3D12_VIEWPORT&, const D3D12_RECT&, D3D12_CPU_DESCRIPTOR_HANDLE) const override;
    };
    /**
     * @brief ノイズマスクを閾値で切り取り、境界に色を付けて溶解させる表現をシングルパスで適用する
     */
    class DissolveFilterMode : public IFilterMode {
    public:
        /** @brief ノイズマスクテクスチャ（初回使用時に遅延ロード）をt1にバインドして溶解境界を描画する */
        void Apply(ImageFilter&, ID3D12GraphicsCommandList*, SrvManager*, const D3D12_VIEWPORT&, const D3D12_RECT&, D3D12_CPU_DESCRIPTOR_HANDLE) const override;
    };
    /**
     * @brief プロシージャルノイズを生成してシーンに重ね合わせるシングルパスの処理
     */
    class NoiseGenFilterMode : public IFilterMode {
    public:
        /** @brief アニメーション有効時はseedを毎フレーム加算してからノイズを描画する */
        void Apply(ImageFilter&, ID3D12GraphicsCommandList*, SrvManager*, const D3D12_VIEWPORT&, const D3D12_RECT&, D3D12_CPU_DESCRIPTOR_HANDLE) const override;
    };
    /**
     * @brief 指定モードに対応するIFilterMode実装のシングルトンインスタンスを返す
     * @param mode 適用するフィルターモード
     * @return モードに対応するIFilterModeの参照
     */
    static const IFilterMode& GetFilterMode(Mode mode);

    static constexpr int kKernelCapacity = 20; ///< ぼかしの重みを入れる数（シェーダー側の配列と一致させる）

    // ブラーフィルター用CBuffer（H/V 2スロット、256バイトアライン）
    /**
     * @brief Box/GaussianフィルターPS用の定数バッファに1:1で対応する構造体
     */
    struct FilterParams {
        float texelSizeX;
        float texelSizeY;
        int radius;
        float pad0;
        float kernel[kKernelCapacity]; // float4[5] = 80 bytes（シェーダーの定数バッファと同じ並び）
        float dirX;
        float dirY;
        float pad1[2];
    };

    // ラジアルブラー用CBuffer（1スロット）
    /**
     * @brief ラジアルブラーPS用の定数バッファに1:1で対応する構造体
     */
    struct RadialBlurParams {
        float centerX; // 0ブラー中心X（UV空間）
        float centerY; // 4ブラー中心Y（UV空間）
        float strength; // 8ブラー強度
        int sampleCount; // 12サンプリング回数
    };

    // ディゾルブ用CBuffer（1スロット）
    /**
     * @brief ディゾルブPS用の定数バッファに1:1で対応する構造体
     */
    struct DissolveParams {
        float threshold; // 0溶解進行度（0=なし, 1=完全消滅）
        float edgeWidth; // 4エッジ帯幅
        float pad0[2]; // 8
        float edgeR; // 16
        float edgeG; // 20
        float edgeB; // 24
        float edgeA; // 28
    };

    // プロシージャルノイズ用CBuffer（1スロット）
    /**
     * @brief プロシージャルノイズ生成PS用の定数バッファに1:1で対応する構造体
     */
    struct NoiseGenParams {
        float scaleX; // 0  UVスケールX
        float scaleY; // 4  UVスケールY
        float seed; // 8シード（CPUが毎フレーム上書き）
        int octaves; // 12オクターブ数
        float persistence; // 16振幅減衰率
        float lacunarity; // 20周波数倍率
        int colorMode; // 24 0=グレー, 1=カラー
        float opacity; // 28ノイズ不透明度（0=シーンのみ, 1=ノイズのみ）
    };

    // アウトライン用CBuffer（1スロット）
    /**
     * @brief Prewitt/深度アウトラインPS用の定数バッファに1:1で対応する構造体
     */
    struct OutlineParams {
        float texelSizeX; // 0
        float texelSizeY; // 4
        float threshold; // 8
        float edgeStrength; // 12
        float outlineR; // 16
        float outlineG; // 20
        float outlineB; // 24
        float outlineA; // 28
        float depthScale; // 32
        float pad[3]; // 36
    };

    engine::DirectXCommon* dxCommon_ = nullptr;

    // シーンキャプチャ用テクスチャ
    Microsoft::WRL::ComPtr<ID3D12Resource> sceneTexture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> sceneRtvHeap_;
    D3D12_CPU_DESCRIPTOR_HANDLE sceneRtvHandle_ = { };
    uint32_t sceneSrvIndex_ = UINT32_MAX;

    // 水平パス出力用中間テクスチャ
    Microsoft::WRL::ComPtr<ID3D12Resource> intermediateTexture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> intermediateRtvHeap_;
    D3D12_CPU_DESCRIPTOR_HANDLE intermediateRtvHandle_ = { };
    uint32_t intermediateSrvIndex_ = UINT32_MAX;
    bool isIntermediateFirstFrame_ = true;

    // ブラー / アウトライン / ラジアルブラー 用PSO / Root Signature
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> boxPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> gaussianPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> prewittPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> radialBlurPso_;

    // 深度アウトライン用PSO / Root Signature（t0+t1の2テクスチャ）
    Microsoft::WRL::ComPtr<ID3D12RootSignature> outlineRootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> depthOutlinePso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> dissolvePso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> noiseGenPso_;

    // ブラー用定数バッファ（H/V 2スロット = 512 bytes）
    Microsoft::WRL::ComPtr<ID3D12Resource> cbResource_;
    FilterParams* cbH_ = nullptr;
    FilterParams* cbV_ = nullptr;

    // アウトライン用定数バッファ（1スロット = 256 bytes）
    Microsoft::WRL::ComPtr<ID3D12Resource> outlineCbResource_;
    OutlineParams* outlineCb_ = nullptr;

    // ラジアルブラー用定数バッファ（1スロット = 256 bytes）
    Microsoft::WRL::ComPtr<ID3D12Resource> radialBlurCbResource_;
    RadialBlurParams* radialBlurCb_ = nullptr;

    // ディゾルブ用定数バッファ（1スロット = 256 bytes）
    Microsoft::WRL::ComPtr<ID3D12Resource> dissolveCbResource_;
    DissolveParams* dissolveCb_ = nullptr;

    // プロシージャルノイズ用定数バッファ（1スロット = 256 bytes）
    Microsoft::WRL::ComPtr<ID3D12Resource> noiseGenCbResource_;
    NoiseGenParams* noiseGenCb_ = nullptr;

    // 深度バッファSRV
    uint32_t depthSrvIndex_ = UINT32_MAX;

    // ノイズマスクSRV（noise0.png, noise1.png）
    uint32_t noiseSrvIndex_[2] = { UINT32_MAX, UINT32_MAX };
    int dissolveMaskIndex_ = 0;

    Mode mode_ = Mode::kBox;
    int boxRadius_ = 2;
    float gaussianSigma_ = 1.5f;
    bool enabled_ = false;

    // ノイズアニメーション（CPU側のみ、GPUにはseedとして書き込む）
    float noiseManualSeed_ = 0.0f;
    float noiseTime_ = 0.0f;
    float noiseSpeed_ = 0.005f;
    bool animateNoise_ = false;
};

} // namespace engine::graphics
