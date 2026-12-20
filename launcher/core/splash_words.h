// The words on the splash (rulings 828-832): which of the two texts stands there, and where it stands. The texts are pictures made at build time
// (launcher/splash/words.json -> tests/visual/splash -> make_splash.py -> win/splash_words.inc): nothing here shapes or knows a letter.
// Portable and free of Win32, so the rule, the decoder and the layout are tested on Linux, and the golden suite composes the same screens.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mithnah::launcher {

enum class SplashText {
    Wait,   ///< "wait, do not switch the PC off": a start, an update, the first restarts
    Retry,  ///< "the app does not run now, the PC keeps trying": and when to call the support
};

/// Which text the splash shows. It only listens: nothing of the supervision depends on it.
class SplashWords {
public:
    static constexpr int kRetryFromFailure = 4;                ///< in a row ...
    static constexpr std::int64_t kRetryAfterDarkMs = 60000;   ///< ... or from the first one, once the wall has been without the app this long

    /// The splash is (still) up, after `failures` failures in a row. Retry stays until the app is on the wall.
    SplashText next(int failures, std::int64_t nowMs);
    void appIsOnTheWall();

private:
    std::int64_t darkSince_ = -1;
    SplashText text_ = SplashText::Wait;
};

/// A text as a picture of 16 levels (0 = background), run-length encoded. One byte: run - 1 in the high half (runs of 1 to 15), level in the low half.
/// High half 15: the next byte is run - 1 (runs up to 256). width 0: there is no picture.
struct StripData {
    int width;
    int height;
    const unsigned char* code;
    std::size_t size;
};

/// One byte per pixel, row after row. False, and `levels` empty, if the code is not exactly width x height pixels.
bool decodeStrip(const StripData& strip, std::vector<std::uint8_t>* levels);

struct SplashLayout {
    int scale = 1;  ///< every pixel of the picture and of the words is drawn scale x scale
    int pictureX = 0, pictureY = 0;
    int stripX = 0, stripY = 0;
    bool stripFits = false;  ///< else the picture stands alone
};

/// The picture in the middle of the screen, the words below it. Twice the size from 1440 lines up.
SplashLayout layoutSplash(int screenW, int screenH, int pictureW, int pictureH, int stripW, int stripH);

}  // namespace mithnah::launcher
