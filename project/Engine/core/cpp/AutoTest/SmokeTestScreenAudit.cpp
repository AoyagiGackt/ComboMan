/**
 * @file SmokeTestScreenAudit.cpp
 * @brief 自動テストプレイの画面の見た目の見張り（白飛び・文字の見づらさ）
 */
#include "SmokeTestScreenAudit.h"
#include "SmokeTestRunner.h"
#include "StringUtility.h"
#include "TextDrawLog.h"
#include "WinApp.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace engine {
namespace {
constexpr int kBytesPerPixel = 4; // 赤・緑・青・不透明度
constexpr int kMaxChannel = 255; // 1色の一番明るい値
constexpr uint8_t kBlownOutChannel = 245; // 赤・緑・青のどれもこれ以上なら、ほぼ真っ白
constexpr int kBlownOutStride = 4; // 白飛びは縦横この画素おきに数える（全部数えるより速く、割合はほぼ同じ）
constexpr int kTextSamplesAcross = 48; // 文字の範囲を横にこの数だけ見る
constexpr int kTextSamplesDown = 12; // 文字の範囲を縦にこの数だけ見る
constexpr float kTextMinPixels = 4.0f; // これより小さく写る文字は調べない
constexpr int kTextColorTolerance = 64; // 文字の色とこれ以上違う画素を、文字の後ろとして数える
constexpr int kBackgroundRingPixels = 3; // 文字の範囲からこの画素だけ外の枠を後ろとして見る（縁取りと影より外）
constexpr float kMinBackgroundShare = 0.25f; // 後ろとして数えた画素がこの割合より少なければ、後ろの色が分からないので調べない
constexpr float kContrastOffset = 0.05f; // 明るさの比を出す時に足す値（真っ黒でも割り算できるように、見やすさの決まりと同じ値）
constexpr float kSrgbLinearLimit = 0.04045f; // 画面の色の値をこれ以下なら直線で、超えたら曲線で光の量へ直す
constexpr float kSrgbLinearDivisor = 12.92f; // 直線の所の傾きの逆数
constexpr float kSrgbCurveOffset = 0.055f; // 曲線の所で足す値
constexpr float kSrgbCurveDivisor = 1.055f; // 曲線の所で割る値
constexpr float kSrgbCurveExponent = 2.4f; // 曲線の所の累乗
constexpr float kLumaRed = 0.2126f; // 明るさに占める赤の重み
constexpr float kLumaGreen = 0.7152f; // 明るさに占める緑の重み
constexpr float kLumaBlue = 0.0722f; // 明るさに占める青の重み
constexpr float kPercent = 100.0f; // 割合を百分率にする
constexpr size_t kMaxSubjectChars = 24; // 報告の見出しに出す文字の長さ
constexpr wchar_t kNumberMark = L'N'; // 報告の見出しで数字の並びの代わりに出す文字

/** @brief 数字の並びを1文字の印に置き換える（連続の回数などが変わっても、同じ文字の見づらさを1件として数える） */
std::wstring WithoutNumbers(const std::wstring& text) {
    std::wstring result;
    result.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const bool digit = text[i] >= L'0' && text[i] <= L'9';
        const bool previousDigit = i > 0 && text[i - 1] >= L'0' && text[i - 1] <= L'9';
        if (!digit) {
            result.push_back(text[i]);
        } else if (!previousDigit) {
            result.push_back(kNumberMark);
        }
    }
    return result;
}
constexpr float kOutlineLuminance = 0.0f; // 文字の縁取りの明るさ（黒）
constexpr float kRoundHalf = 0.5f; // 四捨五入に足す値
constexpr size_t kNumberTextSize = 32; // 数を文字にする時の置き場の大きさ
constexpr int kHaloCopiesMin = 4; // ずらした暗い写しがこれ以上あれば、文字の縁取りとみなす
constexpr float kHaloMaxLuminance = 0.1f; // 縁取りとみなす写しの色の明るさの上限
constexpr float kShadowPairDistance = 6.0f; // 同じ文字がこの距離以内に後から描かれていたら、先に描いた方は影とみなす（内部解像度の画面の座標）

/** @brief 画面の色の値（0〜255）を光の量（0〜1）へ直す表 */
const std::array<float, kMaxChannel + 1>& LinearTable() {
    static const std::array<float, kMaxChannel + 1> sTable = [] {
        std::array<float, kMaxChannel + 1> table {};
        for (int i = 0; i <= kMaxChannel; ++i) {
            const float c = static_cast<float>(i) / static_cast<float>(kMaxChannel);
            table[static_cast<size_t>(i)] = c <= kSrgbLinearLimit ? c / kSrgbLinearDivisor : std::pow((c + kSrgbCurveOffset) / kSrgbCurveDivisor, kSrgbCurveExponent);
        }
        return table;
    }();
    return sTable;
}

/** @brief 赤・緑・青（0〜255）の明るさ（0〜1、人の目の感じ方の重みで混ぜる） */
float Luminance(int r, int g, int b) {
    const auto& table = LinearTable();
    return kLumaRed * table[static_cast<size_t>(r)] + kLumaGreen * table[static_cast<size_t>(g)] + kLumaBlue * table[static_cast<size_t>(b)];
}

/** @brief 0〜1 の色の値を 0〜255 にする */
int ToChannel(float value) {
    return static_cast<int>(std::clamp(value, 0.0f, 1.0f) * static_cast<float>(kMaxChannel) + kRoundHalf);
}

/** @brief 2つの明るさの比（明るい方÷暗い方、1 なら同じ明るさ） */
float ContrastRatio(float a, float b) {
    return ((std::max)(a, b) + kContrastOffset) / ((std::min)(a, b) + kContrastOffset);
}

/** @brief 数を小数1桁の文字にする */
std::string FormatOne(double value) {
    char buffer[kNumberTextSize];
    std::snprintf(buffer, sizeof(buffer), "%.1f", value);
    return buffer;
}

/** @brief ゲームの絵の範囲を、写し取った画像の中に収めた画素の範囲 */
struct PixelRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

/** @brief 内部解像度の画面の範囲を、写し取った画像の画素の範囲へ写す（画像の外は切る） */
PixelRect ToPixels(const DirectXCommon::FrameSample& sample, float x, float y, float width, float height) {
    const D3D12_VIEWPORT& vp = sample.gameViewport;
    const float sx = vp.Width / static_cast<float>(WinApp::kClientWidth);
    const float sy = vp.Height / static_cast<float>(WinApp::kClientHeight);
    PixelRect rect;
    rect.left = std::clamp(static_cast<int>(vp.TopLeftX + x * sx), 0, static_cast<int>(sample.width));
    rect.top = std::clamp(static_cast<int>(vp.TopLeftY + y * sy), 0, static_cast<int>(sample.height));
    rect.right = std::clamp(static_cast<int>(vp.TopLeftX + (x + width) * sx), 0, static_cast<int>(sample.width));
    rect.bottom = std::clamp(static_cast<int>(vp.TopLeftY + (y + height) * sy), 0, static_cast<int>(sample.height));
    return rect;
}

/** @brief 画素 (x, y) の先頭 */
const uint8_t* PixelAt(const DirectXCommon::FrameSample& sample, int x, int y) {
    return sample.pixels + static_cast<size_t>(y) * sample.rowPitch + static_cast<size_t>(x) * kBytesPerPixel;
}

/** @brief entries[index] のすぐ近くに同じ文字が後から描かれているか（影を先に描いてから本物を重ねる描き方の影の方） */
/**
 * @brief この文字の前に、同じ文字を少しずつずらして暗い色で重ねた縁取りがあれば、その濃さを返す（無ければ 0）
 * @note ずらした写しが kHaloCopiesMin 個以上あれば縁取りとみなす（影1つだけの文字は縁取りとみなさない）
 */
float HaloOpacityBefore(const std::vector<graphics::textDrawLog::Entry>& entries, size_t index) {
    const graphics::textDrawLog::Entry& entry = entries[index];
    int copies = 0;
    float opacity = 1.0f;
    for (size_t earlier = 0; earlier < index; ++earlier) {
        const graphics::textDrawLog::Entry& other = entries[earlier];
        const bool shifted = other.x != entry.x || other.y != entry.y;
        if (shifted && other.text == entry.text && std::abs(other.x - entry.x) <= kShadowPairDistance && std::abs(other.y - entry.y) <= kShadowPairDistance
            && Luminance(ToChannel(other.color.x), ToChannel(other.color.y), ToChannel(other.color.z)) <= kHaloMaxLuminance) {
            ++copies;
            opacity = (std::min)(opacity, other.color.w);
        }
    }
    return copies >= kHaloCopiesMin ? opacity : 0.0f;
}

bool IsHiddenUnderLaterText(const std::vector<graphics::textDrawLog::Entry>& entries, size_t index) {
    const graphics::textDrawLog::Entry& entry = entries[index];
    for (size_t later = index + 1; later < entries.size(); ++later) {
        const graphics::textDrawLog::Entry& other = entries[later];
        if (other.text == entry.text && std::abs(other.x - entry.x) <= kShadowPairDistance && std::abs(other.y - entry.y) <= kShadowPairDistance) {
            return true;
        }
    }
    return false;
}
} // namespace

/** @brief 見張りを始める */
void SmokeTestScreenAudit::Start(DirectXCommon* dxCommon, const Settings& settings, uint64_t intervalFrames) {
    dxCommon_ = dxCommon;
    settings_ = settings;
    intervalFrames_ = intervalFrames;
    running_ = dxCommon_ != nullptr && settings_.intervalSeconds > 0.0f && intervalFrames_ > 0;
    framesSinceSample_ = 0;
    waiting_ = false;
    graphics::textDrawLog::SetEnabled(running_);
}

/** @brief 見張りをやめる */
void SmokeTestScreenAudit::Stop() {
    if (dxCommon_ != nullptr && waiting_) {
        dxCommon_->RequestFrameSample(nullptr);
    }
    waiting_ = false;
    running_ = false;
    graphics::textDrawLog::SetEnabled(false);
}

/** @brief 間が来たら、次に描く画面を写し取るよう頼む */
void SmokeTestScreenAudit::Tick(bool settled, const std::string& scene) {
    if (!running_) {
        return;
    }
    // 読み込みや切り替えの幕は白や黒で当然なので、続いた回数も数え直す
    if (!settled) {
        blownOutStreak_ = 0;
        lowContrastStreaks_.clear();
        return;
    }
    ++framesSinceSample_;
    if (waiting_ || framesSinceSample_ < intervalFrames_) {
        return;
    }
    framesSinceSample_ = 0;
    waiting_ = true;
    // この後に描く文字だけを調べるよう、覚えている文字を消してから頼む
    graphics::textDrawLog::Clear();
    dxCommon_->RequestFrameSample([this, scene](const DirectXCommon::FrameSample& sample) {
        waiting_ = false;
        Analyze(sample, scene);
    });
}

/** @brief 写し取った画面を調べる */
void SmokeTestScreenAudit::Analyze(const DirectXCommon::FrameSample& sample, const std::string& scene) {
    if (!running_ || sample.pixels == nullptr || sample.width == 0 || sample.height == 0) {
        return;
    }
    ++sampleCount_;
    CheckBlownOut(sample, scene);
    CheckTexts(sample, scene);
}

/** @brief ゲームの絵のうち、ほぼ真っ白の画素が多すぎないか調べる */
void SmokeTestScreenAudit::CheckBlownOut(const DirectXCommon::FrameSample& sample, const std::string& scene) {
    const PixelRect rect = ToPixels(sample, 0.0f, 0.0f, static_cast<float>(WinApp::kClientWidth), static_cast<float>(WinApp::kClientHeight));
    uint64_t counted = 0;
    uint64_t blown = 0;
    for (int y = rect.top; y < rect.bottom; y += kBlownOutStride) {
        for (int x = rect.left; x < rect.right; x += kBlownOutStride) {
            const uint8_t* p = PixelAt(sample, x, y);
            ++counted;
            if (p[0] >= kBlownOutChannel && p[1] >= kBlownOutChannel && p[2] >= kBlownOutChannel) {
                ++blown;
            }
        }
    }
    if (counted == 0) {
        return;
    }
    const float ratio = static_cast<float>(blown) / static_cast<float>(counted);
    worstBlownOutRatio_ = (std::max)(worstBlownOutRatio_, ratio);
    blownOutStreak_ = ratio >= settings_.blownOutRatio ? blownOutStreak_ + 1 : 0;
    if (blownOutStreak_ >= settings_.blownOutSamples) {
        SmokeTestRunner::ReportIssue("見た目", "白飛び " + scene,
            "画面の " + FormatOne(ratio * kPercent) + "% がほぼ真っ白のまま続いている（光りすぎ・ブルームが強すぎ・白い演出の出しっぱなしを疑う）");
    }
}

/** @brief この画面で描いた文字ごとに、文字の色と後ろの明るさの差が小さすぎないか調べる */
void SmokeTestScreenAudit::CheckTexts(const DirectXCommon::FrameSample& sample, const std::string& scene) {
    std::set<std::string> lowThisSample;
    const std::vector<graphics::textDrawLog::Entry>& entries = graphics::textDrawLog::Entries();
    for (size_t index = 0; index < entries.size(); ++index) {
        const graphics::textDrawLog::Entry& entry = entries[index];
        // 影は本物の文字の下に隠れるので、手前に重ねた本物の方だけ調べる
        if (entry.color.w < settings_.textMinAlpha || IsHiddenUnderLaterText(entries, index)) {
            continue;
        }
        const PixelRect rect = ToPixels(sample, entry.x, entry.y, entry.width, entry.height);
        const int width = rect.right - rect.left;
        const int height = rect.bottom - rect.top;
        if (static_cast<float>(width) < kTextMinPixels || static_cast<float>(height) < kTextMinPixels) {
            continue;
        }
        // 文字の範囲を少し外へ広げた枠の画素を後ろとみなし、その明るさの真ん中の値を後ろの明るさにする
        // 範囲の中を見ると、画数の多い小さな文字では文字のぼかしの中間の色ばかりを後ろと数えて、暗い板の上でも見づらいと出てしまう
        const int textR = ToChannel(entry.color.x);
        const int textG = ToChannel(entry.color.y);
        const int textB = ToChannel(entry.color.z);
        const int stepX = (std::max)(1, width / kTextSamplesAcross);
        const int stepY = (std::max)(1, height / kTextSamplesDown);
        const int ringLeft = rect.left - kBackgroundRingPixels;
        const int ringRight = rect.right - 1 + kBackgroundRingPixels;
        const int ringTop = rect.top - kBackgroundRingPixels;
        const int ringBottom = rect.bottom - 1 + kBackgroundRingPixels;
        std::vector<float> background;
        int total = 0;
        const auto sampleAt = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= static_cast<int>(sample.width) || y >= static_cast<int>(sample.height)) {
                return;
            }
            const uint8_t* p = PixelAt(sample, x, y);
            ++total;
            const int diff = (std::max)({ std::abs(p[0] - textR), std::abs(p[1] - textG), std::abs(p[2] - textB) });
            if (diff >= kTextColorTolerance) {
                background.push_back(Luminance(p[0], p[1], p[2]));
            }
        };
        for (int x = ringLeft; x <= ringRight; x += stepX) {
            sampleAt(x, ringTop);
            sampleAt(x, ringBottom);
        }
        for (int y = ringTop + stepY; y < ringBottom; y += stepY) {
            sampleAt(ringLeft, y);
            sampleAt(ringRight, y);
        }
        if (total == 0 || static_cast<float>(background.size()) < static_cast<float>(total) * kMinBackgroundShare) {
            continue;
        }
        const auto middle = background.begin() + static_cast<std::ptrdiff_t>(background.size() / 2);
        std::nth_element(background.begin(), middle, background.end());
        // 暗い縁取りのある文字は、後ろが明るくても縁取りとの差で読めるので、良い方を使う
        // 縁取りは半透明の黒なので、明るさは後ろの明るさを濃さの分だけ暗くした値になる
        const float textLuminance = Luminance(textR, textG, textB);
        float contrast = ContrastRatio(textLuminance, *middle);
        // 文字の絵に焼き込んだ縁取りと、ずらして重ねた太い縁取りの濃い方を使う
        const float outlineOpacity = (std::max)(entry.outlineOpacity, HaloOpacityBefore(entries, index));
        if (outlineOpacity > 0.0f) {
            const float outlineLuminance = kOutlineLuminance * outlineOpacity + *middle * (1.0f - outlineOpacity);
            contrast = (std::max)(contrast, ContrastRatio(textLuminance, outlineLuminance));
        }
        const std::string text = StringUtility::ConvertString(entry.text);
        if (worstContrast_ == 0.0f || contrast < worstContrast_) {
            worstContrast_ = contrast;
            worstContrastText_ = text;
        }
        if (contrast >= settings_.textContrastMin) {
            continue;
        }
        lowThisSample.insert(text);
        const int streak = ++lowContrastStreaks_[text];
        const std::wstring subject = WithoutNumbers(entry.text);
        const std::string subjectKey = StringUtility::ConvertString(subject);
        if (streak < settings_.textSamples || reportedTexts_.contains(subjectKey)) {
            continue;
        }
        reportedTexts_.insert(subjectKey);
        const std::wstring shortText = subject.substr(0, kMaxSubjectChars);
        SmokeTestRunner::ReportIssue("文字が見づらい", scene + " " + StringUtility::ConvertString(shortText),
            "文字の色と後ろの明るさの比が " + FormatOne(contrast) + " しかない（見やすさの目安は 3 以上）、位置 (" + FormatOne(entry.x) + ", " + FormatOne(entry.y) + ")");
    }
    // この画面で見づらくなかった文字は、続いた回数を数え直す
    for (auto it = lowContrastStreaks_.begin(); it != lowContrastStreaks_.end();) {
        it = lowThisSample.contains(it->first) ? std::next(it) : lowContrastStreaks_.erase(it);
    }
}

/** @brief 報告の最後に、調べた回数と一番悪かった値を書く */
void SmokeTestScreenAudit::WriteSummary(std::ostream& out) const {
    if (sampleCount_ == 0) {
        return;
    }
    out << "--- 画面の見た目（" << sampleCount_ << " 回写し取って調べた） ---\n";
    out << "一番白かった画面: ほぼ真っ白の画素が " << FormatOne(worstBlownOutRatio_ * kPercent) << "%\n";
    if (worstContrast_ > 0.0f) {
        out << "一番見づらかった文字: " << worstContrastText_ << "（明るさの比 " << FormatOne(worstContrast_) << "）\n";
    }
}

} // namespace engine
