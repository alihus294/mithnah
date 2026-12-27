// The slideshow's own reading settings: the font scale (0.7 .. 2.0). The text SIZE (normal/large/x-large) is the
// one global setting in the config; the font scale is the presenter's extra zoom on top of it, kept in the app's own prefs file
// (library/ui_prefs.h) because the config schema has no key for it. This object only holds the value and says when it changed; whoever
// owns the prefs file persists it (setPersist).
#pragma once

#include <QObject>

#include <functional>

#include "slideshow/reading_layout.h"

namespace mithnah::slideshow {

class ReadingSettings : public QObject {
    Q_OBJECT
public:
    explicit ReadingSettings(QObject* parent = nullptr) : QObject(parent) {}

    double fontScale() const { return fontScale_; }

    /// Clamped to the range. True when the value changed (then `changed()` is emitted and the persist callback runs).
    bool setFontScale(double scale) {
        const double c = clampFontScale(scale);
        if (c == fontScale_) return false;
        fontScale_ = c;
        if (persist_) persist_(c);
        emit changed();
        return true;
    }
    /// One step larger (+1) or smaller (-1), or back to 100 % (0): the one step of the wall's buttons and keys and of a phone (ruling 901).
    /// True when the value changed; at either end it does not.
    /// `byPhone`: whoever keeps the value must not put a failure on the wall, before the worshippers.
    bool step(int direction, bool byPhone = false) {
        byPhone_ = byPhone;
        const bool changedNow = setFontScale(direction == 0 ? 1.0 : steppedFontScale(fontScale_, direction));
        byPhone_ = false;
        return changedNow;
    }
    bool byPhone() const { return byPhone_; }
    /// Takes a stored value without persisting it again.
    bool adoptFontScale(double scale) {
        const double c = clampFontScale(scale);
        if (c == fontScale_) return false;
        fontScale_ = c;
        emit changed();
        return true;
    }
    void setPersist(std::function<void(double)> persist) { persist_ = std::move(persist); }

signals:
    void changed();

private:
    double fontScale_ = 1.0;
    bool byPhone_ = false;
    std::function<void(double)> persist_;
};

}  // namespace mithnah::slideshow
