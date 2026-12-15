/**
 * @file BitmapFontRenderer.cpp
 * @brief ビットマップフォントアトラス生成とASCII/日本語文字列描画（FontRenderer）の実装
 */
#include "BitmapFontRenderer.h"
#include "EngineConstants.h"
#include "TextBufferCapacity.h"
#include "TextDrawLog.h"
#include "Logger.h"
#include "PrivateFont.h"
#include "StringUtility.h"
#include "TextureManager.h"
#include "WorkerPool.h"
#define NOMINMAX
#include "EngineAssert.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <windows.h>

namespace engine::graphics {
static constexpr const char* kAtlasKey = "__fontAtlas__";
static constexpr const char* kAtlasKeyRegular = "__fontAtlasRegular__";
static constexpr const char* kJpAtlasKey = "__fontAtlasJp__";
static constexpr const char* kJpAtlasKeyRegular = "__fontAtlasJpRegular__";

static constexpr uint32_t kHiraganaStart = 0x3041;
static constexpr uint32_t kHiraganaEnd = 0x3096;
static constexpr uint32_t kKatakanaStart = 0x30A0;
static constexpr uint32_t kKatakanaEnd = 0x30FF;
static constexpr int kHiraganaCount = static_cast<int>(kHiraganaEnd - kHiraganaStart + 1); // 86
static constexpr int kKatakanaCount = static_cast<int>(kKatakanaEnd - kKatakanaStart + 1); // 96

// Shift_JIS(CP932)の全角記号・英数字・JIS第一/第二水準漢字・NEC/IBM拡張文字をまとめて焼き込み、
// レベルデータ等で自由に書かれた文章でも文字が欠けないようにする（外字領域0xF040-0xF9FCだけは除く）
static constexpr UINT kShiftJisCodePage = 932;
static constexpr int kSjisLeadFirst = 0x81;
static constexpr int kSjisLeadLowerLast = 0x9F; // 第一水準・第二水準前半
static constexpr int kSjisLeadUpperFirst = 0xE0; // 第二水準後半
static constexpr int kSjisLeadUpperLast = 0xFC; // IBM拡張文字まで
static constexpr int kSjisUserDefinedFirst = 0xF0; // 外字領域（文字が割り当てられていない）
static constexpr int kSjisUserDefinedLast = 0xF9;
static constexpr int kSjisTrailFirst = 0x40;
static constexpr int kSjisTrailLast = 0xFC;
static constexpr int kSjisTrailInvalid = 0x7F;
static constexpr uint32_t kAsciiLimit = 128;
static constexpr int kLineGap = 4; // 改行時に行の間へ空ける隙間（文字の高さに足すpx、スケール前）
// アトラスは文字をすき間なく並べているので、拡大して線形補間で読むと隣のマスの画素が端に混ざって文字どうしが線でつながる
// マスの内側を半画素ずつ削って読み、隣の文字が混ざらないようにする
static constexpr float kGlyphUvInset = 0.5f;

// 見た目は同じでも文字コードが違う記号（入力環境やコピー元によって混ざる）、CP932経由では作られないので明示的に足す
static const wchar_t kLookalikeSymbols[] = L"〜−‖¢£¬—–―‥…·";

namespace {
constexpr WORD kDibBitsPerPixel = 32; // 描画先のDIBは1画素32bit（BGRA）
constexpr size_t kBytesPerPixel = 4; // BGRA / RGBAの1画素のバイト数
// GDIのDIBの1画素の並び（BGRA）
constexpr size_t kDibBlue = 0;
constexpr size_t kDibGreen = 1;
constexpr size_t kDibRed = 2;
// テクスチャの1画素の並び（RGBA）
constexpr size_t kRgbaRed = 0;
constexpr size_t kRgbaGreen = 1;
constexpr size_t kRgbaBlue = 2;
constexpr size_t kRgbaAlpha = 3;
constexpr int kColorChannelCount = 3; // 輝度を求める時に平均する色の数（R・G・B）
constexpr uint8_t kChannelMax = 255; // 1チャンネルの最大値
constexpr int kAsciiFontHeight = -13; // ASCIIのフォントの高さ（負の値は文字の高さの指定、px）
constexpr int kAsciiRowOffset = 1; // ASCIIの文字をマスの上端から下げる量（px）
constexpr int kJpFontCellMargin = 2; // JPのフォントをマスより小さくする量（px）
constexpr int kInitialBoldSprites = 128; // 太字の文字スプライトを最初に用意する数
constexpr int kInitialRegularSprites = 32; // 細字の文字スプライトを最初に用意する数
constexpr const wchar_t* kDefaultAsciiFace = L"Courier New"; // フォントファイルを決めていない時の英数字のフォント
constexpr const wchar_t* kDefaultJpFace = L"MS Gothic"; // フォントファイルを決めていない時と、決めたフォントに無い字の日本語のフォント
constexpr WORD kMissingGlyph = 0xFFFF; // フォントに無い字を表すグリフ番号
constexpr int kCenterDivisor = 2; // マスの真ん中に置く時に余りを割る数
constexpr int kMaxOutlinePixels = 4; // 縁取りの太さの上限（マスの余白を超えて隣の字へ届かないように）

/** @brief SetFontFilesで決めたフォントのファミリー名（空ならWindowsのフォント） */
struct ChosenFaces {
    std::wstring ascii; ///< 英数字
    std::wstring japanese; ///< 日本語
    int outlinePixels = FontRenderer::kDefaultOutlinePixels; ///< 縁取りの太さ（文字の絵の画素）
    float outlineOpacity = FontRenderer::kDefaultOutlineOpacity; ///< 縁取りの濃さ（1で真っ黒）
    bool syntheticBold = true; ///< 決めたフォントの太字をWindowsに太らせて作るか
};

/** @brief 決めたフォントのファミリー名 */
ChosenFaces& Faces() {
    static ChosenFaces sFaces;
    return sFaces;
}

/** @brief 太字の絵に使う太さ（決めたフォントで太らせない時はふつうの太さ） */
LONG GlyphWeight(bool bold, bool customFace) {
    if (!bold || (customFace && !Faces().syntheticBold)) {
        return FW_NORMAL;
    }
    return FW_BOLD;
}

/** @brief 英数字の字の幅を全部測り、真ん中の幅を返す（今選んでいるフォントで） */
int MeasureMedianAscii(HDC dc, int first, int last) {
    std::vector<int> widths;
    for (int c = first; c < last; ++c) {
        const wchar_t ch = static_cast<wchar_t>(c);
        SIZE size { };
        GetTextExtentPoint32W(dc, &ch, 1, &size);
        // 空白など幅の無い字は数えない
        if (size.cx > 0) {
            widths.push_back(static_cast<int>(size.cx));
        }
    }
    if (widths.empty()) {
        return 0;
    }
    const size_t middle = widths.size() / static_cast<size_t>(kCenterDivisor);
    std::nth_element(widths.begin(), widths.begin() + static_cast<std::ptrdiff_t>(middle), widths.end());
    return widths[middle];
}

/** @brief lfのフォントを作り直してdcに選ぶ（前のフォントは消す） */
HFONT ReplaceFont(HDC dc, HFONT current, const LOGFONTW& lf) {
    HFONT next = CreateFontIndirectW(&lf);
    ENGINE_ASSERT(next);
    SelectObject(dc, next);
    DeleteObject(current);
    return next;
}

/** @brief 今選んでいるフォントの字の高さ（画素） */
int CurrentFontHeight(HDC dc) {
    TEXTMETRICW metrics { };
    GetTextMetricsW(dc, &metrics);
    return static_cast<int>(metrics.tmHeight);
}

/** @brief 今選んでいるフォントの平均の字の幅（画素） */
int CurrentAverageWidth(HDC dc) {
    TEXTMETRICW metrics { };
    GetTextMetricsW(dc, &metrics);
    return static_cast<int>(metrics.tmAveCharWidth);
}

/**
 * @brief ふつうの幅の字がマスに収まるよう、dcに選んだフォントを小さくして選び直す
 * @note 一番広い字に合わせて全部を横に縮めると細い字までつぶれるので、縦横を同じ割合で小さくする分と
 *       横だけ縮める分に半分ずつ分ける（それでもはみ出す広い字は描く時に字ごとに縮める）
 * @return 選び直したフォント（元のfontは消す、小さくしなくてよければfontのまま）
 */
HFONT FitFontToCell(HDC dc, HFONT font, LOGFONTW& lf, int fitWidth, int first, int last) {
    const int medianWidth = MeasureMedianAscii(dc, first, last);
    if (medianWidth <= fitWidth) {
        return font;
    }
    const float uniform = std::sqrt(static_cast<float>(fitWidth) / static_cast<float>(medianWidth));
    lf.lfHeight = static_cast<LONG>(static_cast<float>(lf.lfHeight) * uniform);
    font = ReplaceFont(dc, font, lf);
    const int shrunkMedian = MeasureMedianAscii(dc, first, last);
    if (shrunkMedian > fitWidth) {
        lf.lfWidth = (std::max)(1, CurrentAverageWidth(dc) * fitWidth / shrunkMedian);
        font = ReplaceFont(dc, font, lf);
    }
    return font;
}

/** @brief GDIで文字を描く先（DIBSectionとメモリDC） */
struct GdiCanvas {
    HBITMAP bitmap = nullptr;
    HBITMAP previousBitmap = nullptr;
    HDC dc = nullptr;
    void* bits = nullptr;
};

/** @brief 黒で塗ったwidth×heightの32bit DIBを作り、白い文字を描ける状態にする */
GdiCanvas BeginGdiCanvas(int width, int height) {
    BITMAPINFO bmi { };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height; // 負の高さで上から下の並びにする
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = kDibBitsPerPixel;
    bmi.bmiHeader.biCompression = BI_RGB;

    GdiCanvas canvas;
    canvas.bitmap = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &canvas.bits, nullptr, 0);
    ENGINE_ASSERT(canvas.bitmap && canvas.bits);
    canvas.dc = CreateCompatibleDC(nullptr);
    canvas.previousBitmap = static_cast<HBITMAP>(SelectObject(canvas.dc, canvas.bitmap));

    // 背景を黒で塗りつぶし文字は白で背景を残して描く
    memset(canvas.bits, 0, static_cast<size_t>(width) * height * kBytesPerPixel);
    SetBkMode(canvas.dc, TRANSPARENT);
    SetTextColor(canvas.dc, RGB(kChannelMax, kChannelMax, kChannelMax));
    return canvas;
}

/**
 * @brief 文字の濃さから、同じマスの中でradius画素ぶん太らせた濃さを作る（縦と横に分けて最大を取る）
 * @note マスの外は見ないので、隣の字の縁取りが混ざらない
 */
std::vector<uint8_t> DilateWithinCells(const std::vector<uint8_t>& alpha, int width, int height, int cellW, int cellH, int radius) {
    // Debugビルドの範囲検査が画素の数だけ重なると起動が数秒延びるので生のポインターで読み書きする
    std::vector<uint8_t> across(alpha.size());
    const uint8_t* source = alpha.data();
    uint8_t* acrossOut = across.data();
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int cellLeft = x / cellW * cellW;
            const int from = (std::max)(cellLeft, x - radius);
            const int to = (std::min)(cellLeft + cellW - 1, x + radius);
            uint8_t best = 0;
            for (int k = from; k <= to; ++k) {
                best = (std::max)(best, source[static_cast<size_t>(y) * width + k]);
            }
            acrossOut[static_cast<size_t>(y) * width + x] = best;
        }
    }
    std::vector<uint8_t> result(alpha.size());
    uint8_t* resultOut = result.data();
    for (int y = 0; y < height; ++y) {
        const int cellTop = y / cellH * cellH;
        const int from = (std::max)(cellTop, y - radius);
        const int to = (std::min)(cellTop + cellH - 1, y + radius);
        for (int x = 0; x < width; ++x) {
            uint8_t best = 0;
            for (int k = from; k <= to; ++k) {
                best = (std::max)(best, acrossOut[static_cast<size_t>(k) * width + x]);
            }
            resultOut[static_cast<size_t>(y) * width + x] = best;
        }
    }
    return result;
}

/**
 * @brief マス1段ぶんのBGRAの画素を縁取りを付けたRGBAに変える
 * @param source 段の先頭のBGRAの画素
 * @param out 段の先頭のRGBAの書き込み先
 * @param height 段の高さ（画素）
 * @note 縁取りはマスの外を見ないので段ごとに別のスレッドで進められる
 */
void ConvertCellRow(const uint8_t* source, uint8_t* out, int width, int height, int cellW) {
    // 白い文字を黒い背景に描いてあるので輝度をアルファに使う
    const size_t pixelCount = static_cast<size_t>(width) * height;
    std::vector<uint8_t> glyph(pixelCount);
    uint8_t* glyphOut = glyph.data();
    for (size_t i = 0; i < pixelCount; ++i) {
        const uint8_t* pixel = source + i * kBytesPerPixel;
        glyphOut[i] = static_cast<uint8_t>((static_cast<int>(pixel[kDibRed]) + pixel[kDibGreen] + pixel[kDibBlue]) / kColorChannelCount);
    }
    const int radius = (std::min)(Faces().outlinePixels, kMaxOutlinePixels);
    const float outlineOpacity = Faces().outlineOpacity;
    const std::vector<uint8_t> outline = radius > 0 ? DilateWithinCells(glyph, width, height, cellW, height, radius) : glyph;
    const uint8_t* outlineIn = outline.data();
    for (size_t i = 0; i < pixelCount; ++i) {
        uint8_t* pixel = out + i * kBytesPerPixel;
        // 文字の部分は白、縁取りだけの部分は黒（境目は文字の濃さで混ぜる）
        const float glyphAlpha = static_cast<float>(glyphOut[i]) / kChannelMax;
        const float outlineAlpha = static_cast<float>(outlineIn[i]) / kChannelMax * outlineOpacity;
        const float alpha = glyphAlpha > outlineAlpha ? glyphAlpha : outlineAlpha;
        const float white = alpha > 0.0f ? glyphAlpha / alpha : 0.0f;
        pixel[kRgbaRed] = pixel[kRgbaGreen] = pixel[kRgbaBlue] = static_cast<uint8_t>(white * kChannelMax);
        pixel[kRgbaAlpha] = static_cast<uint8_t>(alpha * kChannelMax);
    }
}

/**
 * @brief 描き終えたDIBを片付け、白い文字の輝度をアルファにしたRGBAの画素列を返す
 * @param cellW 1文字のマスの幅（画素、縁取りをマスの中に収めるのに使う）
 * @param cellH 1文字のマスの高さ（画素）
 * @note 縁取りを決めていれば、文字のまわりを黒く塗る（色を掛けても黒のまま残る）
 */
std::vector<uint8_t> FinishGdiCanvas(GdiCanvas& canvas, int width, int height, int cellW, int cellH) {
    GdiFlush();
    SelectObject(canvas.dc, canvas.previousBitmap);
    DeleteDC(canvas.dc);

    // 日本語の絵は700万画素を超えるのでマスの段ごとに分けて同時に変換する
    const auto* source = static_cast<const uint8_t*>(canvas.bits);
    const size_t rowBytes = static_cast<size_t>(width) * kBytesPerPixel;
    std::vector<uint8_t> rgba(rowBytes * height);
    uint8_t* out = rgba.data();
    WorkerPool::GetInstance()->ParallelFor((height + cellH - 1) / cellH, [=](int row) {
        const int top = row * cellH;
        const size_t offset = rowBytes * top;
        ConvertCellRow(source + offset, out + offset, width, (std::min)(cellH, height - top), cellW);
    });
    DeleteObject(canvas.bitmap);
    return rgba;
}

/** @brief JPアトラスに焼く文字の並び（かな→Shift_JIS範囲→追加記号）と文字→グリフ番号の対応表 */
struct JpGlyphTable {
    std::vector<wchar_t> glyphs;
    std::unordered_map<wchar_t, int> indexOf;

    /** @brief 文字をアトラスに焼く一覧へ追加する（ASCIIと登録済みの文字は飛ばす） */
    void Add(wchar_t ch) {
        if (static_cast<uint32_t>(ch) < kAsciiLimit || indexOf.count(ch)) {
            return;
        }
        indexOf.emplace(ch, static_cast<int>(glyphs.size()));
        glyphs.push_back(ch);
    }
};

/** @brief アトラスに無い文字を、文字ごとに1回だけログへ出す（黙って抜けると気づけないため） */
void ReportMissingGlyph(wchar_t ch, const std::wstring& text) {
    static std::unordered_set<wchar_t> sReported;
    if (!sReported.insert(ch).second) {
        return;
    }
    char code[textBufferCapacity::kCodepoint];
    std::snprintf(code, sizeof(code), "U+%04X", static_cast<unsigned>(ch));
    Logger::LogWarning(std::string("[FontRenderer] フォントに無い文字を描画できませんでした ") + code
        + " : " + StringUtility::ConvertString(text));
}

/** @brief 1フレームの文字数上限に達したことを、1回だけログへ出す */
void ReportGlyphPoolFull(int limit) {
    static bool sReported = false;
    if (sReported) {
        return;
    }
    sReported = true;
    Logger::LogWarning("[FontRenderer] 1フレームの文字数上限(" + std::to_string(limit)
        + ")に達したため以降の文字を描画できませんでした、BitmapFontRenderer.hのkMaxChars/kMaxRegularCharsを上げてください");
}

/** @brief 日本語のアトラスに焼く文字の表を返す（初回に作る） */
const JpGlyphTable& GetJpGlyphTable() {
    static const JpGlyphTable kTable = [] {
        JpGlyphTable t;
        // ひらがな・カタカナは範囲ごと登録する
        for (int i = 0; i < kHiraganaCount; ++i) {
            t.Add(static_cast<wchar_t>(kHiraganaStart + i));
        }
        // カタカナも同じく、先頭の文字から個数ぶん続けて登録する
        for (int i = 0; i < kKatakanaCount; ++i) {
            t.Add(static_cast<wchar_t>(kKatakanaStart + i));
        }
        // Shift_JISで表せる2バイト文字をすべて試して変換できた文字を登録する（機種依存の領域は除く）
        for (int lead = kSjisLeadFirst; lead <= kSjisLeadUpperLast; ++lead) {
            // 1バイト目は前半と後半の2つの範囲に分かれ、後半のうち利用者定義の領域は使わない
            const bool validLead = lead <= kSjisLeadLowerLast
                || (lead >= kSjisLeadUpperFirst && (lead < kSjisUserDefinedFirst || lead > kSjisUserDefinedLast));
            if (!validLead) {
                continue;
            }
            for (int trail = kSjisTrailFirst; trail <= kSjisTrailLast; ++trail) {
                // 2バイト目に使われない値は飛ばす
                if (trail == kSjisTrailInvalid) {
                    continue;
                }
                // 2バイトをUTF-16の1文字へ変換して変換できた時だけ登録する（不正な並びは失敗する）
                const char bytes[2] = { static_cast<char>(lead), static_cast<char>(trail) };
                wchar_t wc = 0;
                if (MultiByteToWideChar(kShiftJisCodePage, MB_ERR_INVALID_CHARS, bytes, 2, &wc, 1) == 1) {
                    t.Add(wc);
                }
            }
        }
        // 変換で得られない記号も登録する
        for (int i = 0; kLookalikeSymbols[i]; ++i) {
            t.Add(kLookalikeSymbols[i]);
        }
        return t;
    }();
    return kTable;
}
} // namespace

/** @brief GDIでASCII文字（決めたフォント、無ければCourier New）をDIBSectionへ描画してASCIIアトラステクスチャとして登録する（登録済みなら何もしない） */
void FontRenderer::BuildAtlas(bool bold) {
    const char* atlasKey = bold ? kAtlasKey : kAtlasKeyRegular;
    if (TextureManager::GetInstance()->HasTexture(atlasKey)) {
        return;
    }

    // GDIでCourier Newを32bit DIBSectionに描画する（マスの大きさのkAtlasPixelScale倍の細かさで作る）
    constexpr int kAtlasPixelW = kAtlasW * kAtlasPixelScale;
    constexpr int kAtlasPixelH = kAtlasH * kAtlasPixelScale;
    GdiCanvas canvas = BeginGdiCanvas(kAtlasPixelW, kAtlasPixelH);

    // フォント  決めたフォントが無ければCourier New（負の高さは文字の高さの指定）
    const bool customFace = !Faces().ascii.empty();
    LOGFONTW lf { };
    lf.lfHeight = kAsciiFontHeight * kAtlasPixelScale;
    lf.lfWeight = GlyphWeight(bold, customFace);
    lf.lfCharSet = customFace ? DEFAULT_CHARSET : ANSI_CHARSET;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfQuality = ANTIALIASED_QUALITY;
    lf.lfPitchAndFamily = customFace ? static_cast<BYTE>(DEFAULT_PITCH | FF_DONTCARE) : static_cast<BYTE>(FIXED_PITCH | FF_MODERN);
    wcscpy_s(lf.lfFaceName, customFace ? Faces().ascii.c_str() : kDefaultAsciiFace);

    HFONT hFont = CreateFontIndirectW(&lf);
    ENGINE_ASSERT(hFont);
    HFONT hOldFont = static_cast<HFONT>(SelectObject(canvas.dc, hFont));
    const int cellPixelW = kCharW * kAtlasPixelScale;
    const int lastChar = kCharBase + kCols * kRows;
    // 決めたフォントは字の幅がまちまちなので、縁取りの分を残してマスに収まる大きさにする
    const int fitWidth = cellPixelW - (std::min)(Faces().outlinePixels, kMaxOutlinePixels) * kCenterDivisor;
    const int fullHeight = CurrentFontHeight(canvas.dc);
    if (customFace) {
        hFont = FitFontToCell(canvas.dc, hFont, lf, fitWidth, kCharBase, lastChar);
    }
    // 小さくした分だけ下げて、字の縦の真ん中をマスの真ん中にそろえる
    const int offsetY = (fullHeight - CurrentFontHeight(canvas.dc)) / kCenterDivisor;
    const int baseWidth = lf.lfWidth > 0 ? static_cast<int>(lf.lfWidth) : CurrentAverageWidth(canvas.dc);

    // ASCII 32〜127をatlasに描く（決めたフォントはマスの真ん中に置く）
    wchar_t buf[textBufferCapacity::kCharacter] = { 0, 0 };
    for (int c = kCharBase; c < lastChar; ++c) {
        int idx = c - kCharBase;
        int col = idx % kCols;
        int row = idx / kCols;
        buf[0] = static_cast<wchar_t>(c);
        int offsetX = 0;
        HFONT narrowFont = nullptr;
        if (customFace) {
            SIZE size { };
            GetTextExtentPoint32W(canvas.dc, buf, 1, &size);
            // まだはみ出す広い字（%やWなど）だけ、その字のために横を縮めたフォントで描く
            if (size.cx > fitWidth) {
                LOGFONTW narrow = lf;
                narrow.lfWidth = (std::max)(1, baseWidth * fitWidth / static_cast<int>(size.cx));
                narrowFont = CreateFontIndirectW(&narrow);
                ENGINE_ASSERT(narrowFont);
                SelectObject(canvas.dc, narrowFont);
                GetTextExtentPoint32W(canvas.dc, buf, 1, &size);
            }
            offsetX = (std::max)(0, (cellPixelW - static_cast<int>(size.cx)) / kCenterDivisor);
        }
        TextOutW(canvas.dc, col * cellPixelW + offsetX, (row * kCharH + kAsciiRowOffset) * kAtlasPixelScale + offsetY, buf, 1);
        if (narrowFont != nullptr) {
            SelectObject(canvas.dc, hFont);
            DeleteObject(narrowFont);
        }
    }

    SelectObject(canvas.dc, hOldFont);
    DeleteObject(hFont);

    // 白い文字の輝度をアルファにしたテクスチャとして登録する
    const std::vector<uint8_t> rgba = FinishGdiCanvas(canvas, kAtlasPixelW, kAtlasPixelH, cellPixelW, kCharH * kAtlasPixelScale);
    TextureManager::GetInstance()->LoadFromRawRGBA8(atlasKey, rgba.data(), kAtlasPixelW, kAtlasPixelH);
    // テクスチャの転送は呼び出し側でまとめて行う
}

// JPアトラス ひらがな・カタカナ・指定漢字を16x16のマス（絵はkAtlasPixelScale倍の細かさ）で焼く

/** @brief 文字のJPアトラス上のグリフ番号を返す（焼いていない文字は-1） */
int FontRenderer::GetJpGlyphIdx(wchar_t c) const {
    const auto& indexOf = GetJpGlyphTable().indexOf;
    auto it = indexOf.find(c);
    return it != indexOf.end() ? it->second : -1;
}

/** @brief ひらがな・カタカナ・追加漢字グリフをGDIで描画してJPアトラステクスチャとして登録する（登録済みなら何もしない） */
void FontRenderer::BuildJpAtlas(bool bold) {
    const char* atlasKey = bold ? kJpAtlasKey : kJpAtlasKeyRegular;
    if (TextureManager::GetInstance()->HasTexture(atlasKey)) {
        return;
    }

    // 焼く文字の数からアトラスの行数と大きさを決める
    const auto& glyphs = GetJpGlyphTable().glyphs;
    int totalGlyphs = static_cast<int>(glyphs.size());
    int atlasRows = (totalGlyphs + kJpCols - 1) / kJpCols;
    (bold ? jpAtlasRows_ : jpAtlasRowsRegular_) = atlasRows;
    // マスの大きさのkAtlasPixelScale倍の細かさで作る
    const int atlasW = kJpCols * kJpCharW * kAtlasPixelScale;
    const int atlasH = atlasRows * kJpCharH * kAtlasPixelScale;

    GdiCanvas canvas = BeginGdiCanvas(atlasW, atlasH);

    // フォント  決めたフォントが無ければMS Gothic（マスの上下に少し余白を残す高さ）
    const bool customFace = !Faces().japanese.empty();
    LOGFONTW lf { };
    lf.lfHeight = -(kJpCharH - kJpFontCellMargin) * kAtlasPixelScale;
    lf.lfWeight = GlyphWeight(bold, customFace);
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    lf.lfQuality = ANTIALIASED_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    wcscpy_s(lf.lfFaceName, kDefaultJpFace);
    // 決めたフォントに無い字はMS Gothicで描く（漢字が足りないフォントでも字が欠けないように）
    HFONT fallbackFont = CreateFontIndirectW(&lf);
    ENGINE_ASSERT(fallbackFont);
    HFONT hFont = fallbackFont;
    if (customFace) {
        wcscpy_s(lf.lfFaceName, Faces().japanese.c_str());
        hFont = CreateFontIndirectW(&lf);
        ENGINE_ASSERT(hFont);
    }
    HFONT hOldFont = static_cast<HFONT>(SelectObject(canvas.dc, hFont));

    // グリフ番号の順にグリッドへ1文字ずつ描く（縁取りがマスの左上で切れないよう、余白の半分だけ右下へずらす）
    const int glyphNudge = (std::min)(Faces().outlinePixels, kJpFontCellMargin * kAtlasPixelScale / kCenterDivisor);
    wchar_t wbuf[textBufferCapacity::kCharacter] = { 0, 0 };
    for (int i = 0; i < totalGlyphs; ++i) {
        wbuf[0] = glyphs[i];
        int col = i % kJpCols;
        int row = i / kJpCols;
        WORD glyphIndex = 0;
        const bool missing = customFace && GetGlyphIndicesW(canvas.dc, wbuf, 1, &glyphIndex, GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR
            && glyphIndex == kMissingGlyph;
        if (missing) {
            SelectObject(canvas.dc, fallbackFont);
        }
        TextOutW(canvas.dc, col * kJpCharW * kAtlasPixelScale + glyphNudge, row * kJpCharH * kAtlasPixelScale + glyphNudge, wbuf, 1);
        if (missing) {
            SelectObject(canvas.dc, hFont);
        }
    }

    SelectObject(canvas.dc, hOldFont);
    if (hFont != fallbackFont) {
        DeleteObject(hFont);
    }
    DeleteObject(fallbackFont);

    // 白い文字の輝度をアルファにしたテクスチャとして登録する
    const std::vector<uint8_t> rgba = FinishGdiCanvas(canvas, atlasW, atlasH, kJpCharW * kAtlasPixelScale, kJpCharH * kAtlasPixelScale);
    TextureManager::GetInstance()->LoadFromRawRGBA8(atlasKey, rgba.data(), atlasW, atlasH);
    // テクスチャの転送は呼び出し側でまとめて行う
}

/** @brief 文字の絵に使うフォントファイルを決める（空ならWindowsのフォント、最初のInitializeより前に呼ぶ） */
void FontRenderer::SetFontFiles(const std::string& asciiFile, const std::string& japaneseFile) {
    Faces().ascii = asciiFile.empty() ? std::wstring() : privateFont::Register(asciiFile);
    Faces().japanese = japaneseFile.empty() ? std::wstring() : privateFont::Register(japaneseFile);
}

/** @brief 文字のまわりに焼き込む暗い縁取りの太さを決める（最初のInitializeより前に呼ぶ） */
void FontRenderer::SetOutlinePixels(int pixels) {
    Faces().outlinePixels = (std::max)(0, pixels);
}

/** @brief 縁取りの濃さを決める（0〜1、最初のInitializeより前に呼ぶ） */
void FontRenderer::SetOutlineOpacity(float opacity) {
    Faces().outlineOpacity = std::clamp(opacity, 0.0f, 1.0f);
}

/** @brief 決めたフォントに太字が無い時、Windowsに太らせた太字を使うか決める（最初のInitializeより前に呼ぶ） */
void FontRenderer::SetSyntheticBold(bool enabled) {
    Faces().syntheticBold = enabled;
}

/** @brief 文字に縁取りを焼き込んでいるか */
bool FontRenderer::HasOutline() {
    return Faces().outlinePixels > 0;
}

/** @brief 焼き込んだ縁取りの濃さ（縁取りが無ければ0） */
float FontRenderer::OutlineStrength() {
    return HasOutline() ? Faces().outlineOpacity : 0.0f;
}

/** @brief ASCII/JP各2種(Bold/Regular)のアトラスを構築（未生成なら）して描画用スプライトプールを確保する */
void FontRenderer::Initialize(SpriteCommon* spriteCommon, const std::string& panelTexture) {
    panelTexture_ = panelTexture;
    spriteCommon_ = spriteCommon;
    BuildAtlas(true);
    BuildAtlas(false);
    BuildJpAtlas(true);
    BuildJpAtlas(false);

    // 上限分のGPUバッファを先に作らず、よく使う文字数だけ準備する
    auto preparePool = [&](std::vector<Sprite>& pool, int limit, int initialCount, const char* atlas) {
        pool.clear();
        pool.reserve(limit);
        for (int i = 0; i < initialCount; ++i) {
            pool.emplace_back();
            pool.back().Initialize(spriteCommon_, atlas);
        }
    };
    preparePool(sprites_, kMaxChars, kInitialBoldSprites, kAtlasKey);
    preparePool(spritesRegular_, kMaxRegularChars, kInitialRegularSprites, kAtlasKeyRegular);
    preparePool(jpSprites_, kMaxChars, kInitialBoldSprites, kJpAtlasKey);
    preparePool(jpSpritesRegular_, kMaxRegularChars, kInitialRegularSprites, kJpAtlasKeyRegular);
}

/** @brief 必要な文字数に応じてスプライトを追加して既存のものは再利用する */
Sprite& FontRenderer::AcquireGlyphSprite(std::vector<Sprite>& pool, int& index, const char* atlas) {
    if (index >= static_cast<int>(pool.size())) {
        pool.emplace_back();
        pool.back().Initialize(spriteCommon_, atlas);
    }
    return pool[index++];
}
/** @brief アトラスのグリッドのglyphIndex番目のマス（cellW×cellH、cols列）を、画面の(x, y)へ描く */
void FontRenderer::DrawGlyph(std::vector<Sprite>& pool, int& poolIndex, const char* atlas, int glyphIndex,
    int cols, int cellW, int cellH, float x, float y, float scale, const Vector4& color) {
    const int col = glyphIndex % cols;
    const int row = glyphIndex / cols;
    auto& s = AcquireGlyphSprite(pool, poolIndex, atlas);
    s.SetPosition({ x, y });
    s.SetSize({ static_cast<float>(cellW) * scale, static_cast<float>(cellH) * scale });
    // 絵はマスのkAtlasPixelScale倍の細かさで作ってあるので、切り出す範囲もその倍率で求める
    const float atlasCellW = static_cast<float>(cellW * kAtlasPixelScale);
    const float atlasCellH = static_cast<float>(cellH * kAtlasPixelScale);
    s.SetTextureLeftTop({ static_cast<float>(col) * atlasCellW + kGlyphUvInset, static_cast<float>(row) * atlasCellH + kGlyphUvInset });
    s.SetTextureSize({ atlasCellW - kGlyphUvInset * 2.0f, atlasCellH - kGlyphUvInset * 2.0f });
    s.SetColor(color);
    s.Update();
    s.Draw();
}

/** @brief UTF-8の文字列を描画予約する */
void FontRenderer::DrawString(const std::string& text, float x, float y,
    float scale, const Vector4& color, bool bold) {
    // 半角用の経路は日本語(UTF-8の多バイト文字)を描けないため、混ざっていればワイド文字列の経路へ回す
    const bool hasMultiByte = std::any_of(text.begin(), text.end(),
        [](char c) {
            return static_cast<unsigned char>(c) >= kAsciiLimit;
        });
    if (hasMultiByte) {
        DrawStringW(StringUtility::ConvertString(text), x, y, scale, color, bold);
        return;
    }
    cmds_.push_back({ text, x, y, scale, color, bold });
}

/** @brief ワイド文字列を描画予約する */
void FontRenderer::DrawStringW(const std::wstring& text, float x, float y,
    float scale, const Vector4& color, bool bold) {
    cmdsW_.push_back({ text, x, y, scale, color, bold });
}

/** @brief DrawStringWと同じ文字を、画面の左右中央に揃えて描画予約する */
void FontRenderer::DrawStringCenteredW(const std::wstring& text, float y, float scale, const Vector4& color) {
    const Vector2 size = MeasureStringW(text, scale);
    DrawStringW(text, engineConstants::kScreenCenterX - size.x * 0.5f, y, scale, color);
}

/** @brief 文字の下に敷く単色の板を積む（Draw()で文字より先に描く） */
void FontRenderer::DrawPanel(float x, float y, float width, float height, const Vector4& color) {
    panelCmds_.push_back({ x, y, width, height, color });
}

/** @brief DrawStringWで描いた時の大きさを返す（改行は行数として数える） */
Vector2 FontRenderer::MeasureStringW(const std::wstring& text, float scale) {
    float lineWidth = 0.0f;
    float maxWidth = 0.0f;
    int lines = 1;
    for (wchar_t wc : text) {
        if (wc == L'\r') {
            continue;
        }
        if (wc == L'\n') {
            maxWidth = (std::max)(maxWidth, lineWidth);
            lineWidth = 0.0f;
            ++lines;
            continue;
        }
        lineWidth += (wc < kAsciiLimit ? kCharW : kJpCharW) * scale;
    }
    maxWidth = (std::max)(maxWidth, lineWidth);
    const float height = (kJpCharH * lines + kLineGap * (lines - 1)) * scale;
    return { maxWidth, height };
}

/** @brief 積んだ描画コマンドとスプライト使用数をクリアする（毎フレーム、DrawString系を呼ぶ前に呼ぶ） */
void FontRenderer::Reset() {
    panelCmds_.clear();
    panelSpriteIdx_ = 0;
    cmds_.clear();
    cmdsW_.clear();
    spriteIdx_ = 0;
    spriteRegularIdx_ = 0;
    jpSpriteIdx_ = 0;
    jpSpriteRegularIdx_ = 0;
}

/** @brief 積んだ文字列の位置と色を、自動テストが文字の見づらさを調べるための記録へ書く */
void FontRenderer::RecordDrawnText() const {
    for (const auto& cmd : cmds_) {
        const std::wstring text(cmd.text.begin(), cmd.text.end());
        const Vector2 size = MeasureStringW(text, cmd.scale);
        textDrawLog::Record({ text, cmd.x, cmd.y, size.x, size.y, cmd.color, OutlineStrength() });
    }
    for (const auto& cmd : cmdsW_) {
        const Vector2 size = MeasureStringW(cmd.text, cmd.scale);
        textDrawLog::Record({ cmd.text, cmd.x, cmd.y, size.x, size.y, cmd.color, OutlineStrength() });
    }
}

/** @brief 積んだ半角の文字列をスプライトで描く */
void FontRenderer::DrawAsciiCommands() {
    for (const auto& cmd : cmds_) {
        // 太字か通常かで使うスプライトの置き場を切り替える
        auto& pool = cmd.bold ? sprites_ : spritesRegular_;
        auto& poolIdx = cmd.bold ? spriteIdx_ : spriteRegularIdx_;
        const int poolMax = cmd.bold ? kMaxChars : kMaxRegularChars;
        float cx = cmd.x;
        float cy = cmd.y;
        // 1文字ずつ並べる（改行で行頭へ戻り、アトラスに無い文字は空白として進める）
        for (unsigned char c : cmd.text) {
            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                cx = cmd.x;
                cy += (kCharH + kLineGap) * cmd.scale;
                continue;
            }
            if (poolIdx >= poolMax) {
                ReportGlyphPoolFull(poolMax);
                break;
            }
            int idx = static_cast<int>(c) - kCharBase;
            if (idx < 0 || idx >= kCols * kRows) {
                cx += kCharW * cmd.scale;
                continue;
            }
            DrawGlyph(pool, poolIdx, cmd.bold ? kAtlasKey : kAtlasKeyRegular, idx,
                kCols, kCharW, kCharH, cx, cy, cmd.scale, cmd.color);
            cx += kCharW * cmd.scale;
        }
    }
}

/** @brief 積んだ日本語（ASCII混在可）の文字列をスプライトで描く */
void FontRenderer::DrawWideCommands() {
    for (const auto& cmd : cmdsW_) {
        // ASCIIと日本語でアトラスと置き場を分ける
        auto& pool = cmd.bold ? sprites_ : spritesRegular_;
        auto& poolIdx = cmd.bold ? spriteIdx_ : spriteRegularIdx_;
        const int poolMax = cmd.bold ? kMaxChars : kMaxRegularChars;
        auto& jpPool = cmd.bold ? jpSprites_ : jpSpritesRegular_;
        auto& jpPoolIdx = cmd.bold ? jpSpriteIdx_ : jpSpriteRegularIdx_;
        const int jpPoolMax = cmd.bold ? kMaxChars : kMaxRegularChars;
        float cx = cmd.x;
        float cy = cmd.y;
        for (wchar_t wc : cmd.text) {
            if (wc == L'\r') {
                continue;
            }
            if (wc == L'\n') {
                cx = cmd.x;
                cy += (kJpCharH + kLineGap) * cmd.scale;
                continue;
            }
            if (wc < kAsciiLimit) {
                // ASCII部分 → ASCIIアトラス
                int idx = static_cast<int>(wc) - kCharBase;
                if (poolIdx >= poolMax) {
                    ReportGlyphPoolFull(poolMax);
                }
                if (idx >= 0 && idx < kCols * kRows && poolIdx < poolMax) {
                    DrawGlyph(pool, poolIdx, cmd.bold ? kAtlasKey : kAtlasKeyRegular, idx,
                        kCols, kCharW, kCharH, cx, cy, cmd.scale, cmd.color);
                }
                cx += kCharW * cmd.scale;
            } else {
                // 日本語 → JPアトラス
                int jpIdx = GetJpGlyphIdx(wc);
                if (jpIdx < 0) {
                    ReportMissingGlyph(wc, cmd.text);
                } else if (jpPoolIdx >= jpPoolMax) {
                    ReportGlyphPoolFull(jpPoolMax);
                }
                if (jpIdx >= 0 && jpPoolIdx < jpPoolMax) {
                    DrawGlyph(jpPool, jpPoolIdx, cmd.bold ? kJpAtlasKey : kJpAtlasKeyRegular, jpIdx,
                        kJpCols, kJpCharW, kJpCharH, cx, cy, cmd.scale, cmd.color);
                }
                cx += kJpCharW * cmd.scale;
            }
        }
    }
}

/** @brief Reset()以降に積んだASCII/JP文字列コマンドをすべてスプライトとして描画する */
void FontRenderer::Draw() {
    // 自動テストが文字の見づらさを調べている時だけ、描く文字の位置と色を覚える
    if (textDrawLog::IsEnabled()) {
        RecordDrawnText();
        for (const auto& panel : panelCmds_) {
            textDrawLog::RecordPanel({ panel.x, panel.y, panel.width, panel.height, panel.color.w });
        }
    }
    // ── 下敷きの板（文字より先に描いて後ろへ回す） ───────────────────────
    for (const auto& panel : panelCmds_) {
        auto& s = AcquireGlyphSprite(panelSprites_, panelSpriteIdx_, panelTexture_.c_str());
        s.SetPosition({ panel.x, panel.y });
        s.SetSize({ panel.width, panel.height });
        s.SetColor(panel.color);
        s.Update();
        s.Draw();
    }

    // ── ASCII文字列 ──────────────────────────────────────────────────
    DrawAsciiCommands();

    // ── 日本語（ASCII混在可）ワイド文字列 ────────────────────────────
    DrawWideCommands();
}

} // namespace engine::graphics
