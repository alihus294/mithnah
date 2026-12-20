#include "launcher/core/splash_words.h"

namespace mithnah::launcher {

namespace {
constexpr int kGap = 10;  // between the picture and the words
}

SplashText SplashWords::next(int failures, std::int64_t nowMs) {
    if (darkSince_ < 0) darkSince_ = nowMs;
    if (failures >= kRetryFromFailure || (failures >= 1 && nowMs - darkSince_ >= kRetryAfterDarkMs)) text_ = SplashText::Retry;
    return text_;
}

void SplashWords::appIsOnTheWall() {
    darkSince_ = -1;
    text_ = SplashText::Wait;
}

bool decodeStrip(const StripData& strip, std::vector<std::uint8_t>* levels) {
    levels->clear();
    if (strip.width <= 0 || strip.height <= 0 || strip.width > 4096 || strip.height > 4096) return false;
    const std::size_t pixels = static_cast<std::size_t>(strip.width) * static_cast<std::size_t>(strip.height);
    levels->reserve(pixels);
    for (std::size_t i = 0; i < strip.size;) {
        const unsigned byte = strip.code[i++];
        std::size_t run = (byte >> 4) + 1;
        if (run == 16) {
            if (i == strip.size) break;
            run = static_cast<std::size_t>(strip.code[i++]) + 1;
        }
        if (run > pixels - levels->size()) {
            levels->clear();
            return false;
        }
        levels->insert(levels->end(), run, static_cast<std::uint8_t>(byte & 15));
    }
    if (levels->size() == pixels) return true;
    levels->clear();
    return false;
}

SplashLayout layoutSplash(int screenW, int screenH, int pictureW, int pictureH, int stripW, int stripH) {
    SplashLayout l;
    l.scale = screenH >= 1440 && screenW >= 1920 ? 2 : 1;
    l.pictureX = (screenW - pictureW * l.scale) / 2;
    l.pictureY = (screenH - pictureH * l.scale) / 2;
    l.stripX = (screenW - stripW * l.scale) / 2;
    l.stripY = l.pictureY + (pictureH + kGap) * l.scale;
    l.stripFits = stripW > 0 && stripH > 0 && stripW * l.scale <= screenW && l.stripY + stripH * l.scale <= screenH;
    return l;
}

}  // namespace mithnah::launcher
