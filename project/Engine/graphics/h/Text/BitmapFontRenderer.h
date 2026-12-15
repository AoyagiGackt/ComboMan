/**
 * @file BitmapFontRenderer.h
 * @brief ASCII・日本語（ひらがな/カタカナ/漢字）のビットマップフォント描画を行うファイル
 */
#pragma once
#include "Sprite.h"
#include "SpriteCommon.h"
#include <string>
#include <vector>
namespace engine::graphics {

/**
 * @brief コード生成したビットマップフォントアトラスを使い、文字列をスプライトで描画するクラス
 * @note ASCII用とJP用の2種類のアトラスを内部で生成してDrawString/DrawStringWで描き分ける
 */
class FontRenderer {
public:
    // ASCIIアトラス定数
    static constexpr int kCharW = 8;
    static constexpr int kCharH = 16;
    static constexpr int kCols = 16;
    static constexpr int kRows = 6;
    static constexpr int kAtlasW = kCharW * kCols; // 128（マスの大きさで数えた幅、絵はこのkAtlasPixelScale倍）
    static constexpr int kAtlasH = kCharH * kRows; // 96
    static constexpr int kCharBase = 32;
    // 太字の文字を一度に描画できる上限
    static constexpr int kMaxChars = 4096;

    // JPアトラス定数（ひらがな・カタカナ・漢字）
    static constexpr int kJpCharW = 16;
    static constexpr int kJpCharH = 16;
    /** @brief 文字の絵をマスの大きさの何倍の細かさで作るか（並べる間隔はkCharWなどのまま、引き伸ばしても文字がにじまないように） */
    static constexpr int kAtlasPixelScale = 2;
    static constexpr int kJpCols = 64; // JIS第二水準まで焼くため横長にして縦の行数を抑える

    // 通常の太さの文字を一度に描画できる上限
    static constexpr int kMaxRegularChars = 2048;

    /**
     * @brief ASCII/JP各2種(Bold/Regular)のアトラスを構築（未生成なら）して描画用スプライトプールを確保する
     * @param spriteCommon スプライト描画の共通設定
     * @param panelTexture 下敷きに使うテクスチャのパス
     */
    void Initialize(SpriteCommon* spriteCommon, const std::string& panelTexture);

    /** @brief ASCII文字列描画（bold=falseでRegularウェイトを使う） */
    void DrawString(const std::string& text, float x, float y,
        float scale = 1.0f,
        const Vector4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
        bool bold = true);

    /** @brief 日本語（ひらがな・カタカナ・漢字）+ ASCII混在文字列描画（bold=falseでRegularウェイトを使う） */
    void DrawStringW(const std::wstring& text, float x, float y,
        float scale = 1.0f,
        const Vector4& color = { 1.0f, 1.0f, 1.0f, 1.0f },
        bool bold = true);

    /** @brief DrawStringWと同じ文字を、画面の左右中央に揃えて描画予約する */
    void DrawStringCenteredW(const std::wstring& text, float y, float scale, const Vector4& color);

    /**
     * @brief 文字の下に敷く単色の板を積む（Draw()で文字より先に描く）
     * @note 明るい背景の上でも案内文が読めるようにするための下敷き
     */
    void DrawPanel(float x, float y, float width, float height, const Vector4& color);

    /**
     * @brief DrawStringWで描いた時の大きさを返す（改行は行数として数える）
     * @return x=最も長い行の幅、y=全行の高さ
     */
    static Vector2 MeasureStringW(const std::wstring& text, float scale);

    /** @brief 積んだ描画コマンドとスプライト使用数をクリアする（毎フレーム、DrawString系を呼ぶ前に呼ぶ） */
    void Reset();
    /** @brief Reset()以降に積んだASCII/JP文字列コマンドをすべてスプライトとして描画する */
    void Draw();

    /**
     * @brief 文字の絵に使うフォントファイルを決める（空ならWindowsのフォント、最初のInitializeより前に呼ぶ）
     * @param asciiFile 英数字に使うフォント（幅の違う字はマスの幅に収まるよう横だけ縮め、マスの真ん中に置く）
     * @param japaneseFile 日本語に使うフォント（フォントに無い字だけWindowsのフォントで描く）
     * @note 文字の絵は最初のInitializeで一度だけ作るので、後から変えても効かない
     */
    static void SetFontFiles(const std::string& asciiFile, const std::string& japaneseFile);

    /** @brief 文字の縁取りの太さの既定値（文字の絵の画素、0なら縁取りなし） */
    static constexpr int kDefaultOutlinePixels = 1;
    /** @brief 文字の縁取りの濃さの既定値（1で真っ黒） */
    static constexpr float kDefaultOutlineOpacity = 0.55f;
    /**
     * @brief 文字のまわりに焼き込む暗い縁取りの太さを決める（最初のInitializeより前に呼ぶ）
     * @param pixels 文字の絵の画素で数えた太さ（0で縁取りなし）
     * @note 縁取りは色を掛けても黒のままなので、明るい空や白い板の上でも白い文字が読める
     */
    static void SetOutlinePixels(int pixels);
    /** @brief 縁取りの濃さを決める（0〜1、最初のInitializeより前に呼ぶ） */
    static void SetOutlineOpacity(float opacity);
    /**
     * @brief 決めたフォントに太字が無い時、Windowsに太らせた太字を使うか決める（最初のInitializeより前に呼ぶ）
     * @param enabled falseなら太字の絵もふつうの太さで作る（画数の多い漢字が小さく出した時に埋まらないように）
     */
    static void SetSyntheticBold(bool enabled);
    /** @brief 文字に縁取りを焼き込んでいるか */
    static bool HasOutline();
    /** @brief 焼き込んだ縁取りの濃さ（縁取りが無ければ0） */
    static float OutlineStrength();

private:
    /** @brief 必要な文字数に応じてスプライトを追加して既存のものは再利用する */
    Sprite& AcquireGlyphSprite(std::vector<Sprite>& pool, int& index, const char* atlas);
    /** @brief 積んだ半角の文字列をスプライトで描く */
    void DrawAsciiCommands();
    /** @brief 積んだ日本語（ASCII混在可）の文字列をスプライトで描く */
    void DrawWideCommands();
    /** @brief アトラスのグリッドのglyphIndex番目のマス（cellW×cellH、cols列）を、画面の(x, y)へ描く */
    void DrawGlyph(std::vector<Sprite>& pool, int& poolIndex, const char* atlas, int glyphIndex,
        int cols, int cellW, int cellH, float x, float y, float scale, const Vector4& color);
    /** @brief Draw()まで遅延させるASCII文字列描画コマンド1件（文字列・座標・スケール・色・太字指定） */
    struct DrawCmd {
        std::string text;
        float x, y, scale;
        Vector4 color;
        bool bold = true;
    };
    /** @brief Draw()まで遅延させる日本語文字列描画コマンド1件（文字列・座標・スケール・色・太字指定） */
    struct DrawCmdW {
        std::wstring text;
        float x, y, scale;
        Vector4 color;
        bool bold = true;
    };

    /** @brief GDIでCourier NewのASCII文字をDIBSectionへ描画してASCIIアトラステクスチャとして登録する（登録済みなら何もしない） */
    void BuildAtlas(bool bold);
    /** @brief ひらがな・カタカナ・追加漢字グリフをGDIで描画してJPアトラステクスチャとして登録する（登録済みなら何もしない） */
    void BuildJpAtlas(bool bold);
    /**
     * @brief 文字がJPアトラス内のどのグリフ番号に対応するかを返す
     * @param c 判定する文字（ひらがな/カタカナ/全角記号/漢字/追加記号）
     * @return グリフ番号（アトラス内の並び順）対応外の文字なら-1
     */
    int GetJpGlyphIdx(wchar_t c) const;
    /** @brief 積んだ文字列の位置と色を、自動テストが文字の見づらさを調べるための記録へ書く */
    void RecordDrawnText() const;

    std::string panelTexture_; ///< 下敷きに使うテクスチャ
    SpriteCommon* spriteCommon_ = nullptr;
    std::vector<Sprite> sprites_; // 半角の太字
    std::vector<Sprite> spritesRegular_; // 半角の通常文字
    std::vector<DrawCmd> cmds_;
    int spriteIdx_ = 0;
    int spriteRegularIdx_ = 0;

    std::vector<Sprite> jpSprites_; // 日本語の太字
    std::vector<Sprite> jpSpritesRegular_; // 日本語の通常文字
    std::vector<DrawCmdW> cmdsW_;
    int jpSpriteIdx_ = 0;
    int jpSpriteRegularIdx_ = 0;
    int jpAtlasRows_ = 0;
    int jpAtlasRowsRegular_ = 0;

    /** @brief Draw()まで遅延させる下敷きの板1枚 */
    struct PanelCmd {
        float x, y, width, height;
        Vector4 color;
    };
    std::vector<PanelCmd> panelCmds_;
    std::vector<Sprite> panelSprites_;
    int panelSpriteIdx_ = 0;
};

} // namespace engine::graphics
