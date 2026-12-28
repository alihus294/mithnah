// The rakah tracker screen (old PrayerTracker.jsx, rebuilt): a VIEW of AppState's tracker. Every key and button is a command (next, prev,
// reset, last, select prayer, display-only), so the wall and the phone cannot disagree and a hidden index cannot move (old defect: Left and
// Right moved the index in display-only mode).
//
//   rakah screen   prayer title, imam, the ordinal of the rakah as the largest thing on the screen and N progress dots; the clock in the corner
//   tasbih screen  Tasbih al-Zahra: three tiles (34 / 33 / 33, phrases from content/data/tasbih.json) and the hadith of its virtue
//   display only   the prayer name and the imam, nothing to track (a prayer in progress shown to the hall)
//
// Keys (offered by the router when no text field and no focused control has the keyboard; also what help prints):
//   Left, PageDown, Space   next        Right, PageUp   previous        Home   back to the first rakah (two presses)        End   to the tasbih
//   Esc closes (requestClose -> AppState); F5 (shell) toggles.
// Chrome (presets, mode, imam, prev/next/reset, close top left where the clock is otherwise) shows on a click or a touch only and hides 6 s after the last one; it stays
// while the imam list is open, for 30 s at most (ruling 901: the worshippers see no buttons). The screen opens without it, by F5, the menu or the phone, and moving the mouse and the keys show none.
// Going back to the first rakah takes two presses, by its button or by Home: the first arms it, the second acts, and any other press disarms it, as do 6 s without one.
// Home shows nothing: the armed words are seen only while the buttons are.
// Everything on it is mouse-only (Qt::NoFocus), so a control can never own Space or the arrows (old defect 3: after choosing an imam the
// <select> kept focus and ate the arrow keys).
#pragma once

#include <QComboBox>
#include <QElapsedTimer>
#include <QTimer>

#include <functional>
#include <optional>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "config/config_store.h"
#include "content/deck_builder.h"
#include "shell/error_presenter.h"
#include "shell/overlay.h"
#include "theme/theme_controller.h"
#include "time/time_source.h"
#include "wall/corner_clock.h"

namespace mithnah::tracker {

inline constexpr int kChromeHideMs = 6000;
/// An open imam list nobody chooses from holds the buttons for so many times kChromeHideMs, then it closes.
inline constexpr int kImamListRounds = 5;
/// The second press of «إعادة» counts from here on: a double click must not send the count back.
inline constexpr int kResetGuardMs = 1000;

struct TrackerDeps {
    appstate::AppState* state = nullptr;
    theme::ThemeController* theme = nullptr;
    config::ConfigStore* config = nullptr;
    const common::Clock* clock = nullptr;
    shell::ErrorPresenter* errors = nullptr;                         ///< may be null (tests of painting)
    std::function<std::optional<content::TasbihData>()> tasbih;      ///< the tasbih.json data, when loaded
    std::function<void()> ensureLoaded;                              ///< loads the content (idempotent)
    std::function<time::TimeTrust()> timeTrust;                      ///< how far `clock` can be trusted; empty: it is
};

class TrackerOverlay : public shell::Overlay {
    Q_OBJECT
public:
    TrackerOverlay(TrackerDeps deps, QWidget* parent = nullptr);

    const shell::KeyMap* keyMap() const override { return &keys_; }
    /// The key table, for the help screen while the tracker is closed (the live map is a copy of it).
    static const shell::KeyMap& helpKeys();
    bool handleKey(QKeyEvent* event) override;
    bool onAction(const QString& action) override;
    void aboutToOpen() override;
    /// Commands AppState to close the tracker; the overlay is removed by the manager or by the feature reacting to the state change.
    bool requestClose() override;

    // --- what the screen says (tests compare these with AppState) ------------------------------------------------------------------------
    enum class Screen { Rakah, Tasbih, DisplayOnly };
    Screen screen() const;
    QString headline() const;           ///< the big text: the ordinal, the tasbih title or the prayer title
    QString progressText() const;       ///< "١ من ٤", empty on the other screens; not drawn: the ordinal and the dots say it
    int dotsFilled() const;
    bool chromeVisible() const { return chromeVisible_; }
    int chromeTimeoutMs() const { return chromeTimer_.interval(); }
    void chromeTimedOut();
    /// The three tiles of the tasbih screen (right to left) and the hadith under them, as painted.
    struct TasbihTile {
        int count = 0;
        QString phrase;
    };
    QVector<TasbihTile> tasbihTiles() const;
    QString hadithText() const;
    QString hadithSource() const;
    QComboBox* imamCombo() const { return imam_; }
    bool imamRosterEmpty() const { return imamEmpty_; }
    /// Preset buttons shown now (the Friday prayer only on Fridays or while chosen).
    QVector<Prayer> shownPresets() const;
    QRect presetRect(Prayer p) const;
    QRect modeRect() const;
    QRect prevRect() const;
    QRect nextRect() const;
    QRect resetRect() const;
    bool resetArmed() const { return resetArmed_; }
    QRect closeRect() const;
    /// The imam picked from the list: writes config.imamName; on failure shows the error and puts the previous choice back.
    void chooseImam(const QString& name);
    /// The same from the operator's window (ruling 902), where it shows no buttons before the worshippers.
    void saveImam(const QString& name);
    /// «إعادة» pressed, here, by Home or on the operator's window: the first press arms it, the second goes back to the first rakah.
    void pressReset();
    void disarmReset();

signals:
    void resetArmedChanged();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    bool eventFilter(QObject* watched, QEvent* event) override;   ///< the imam list: its part of a double click opens nothing
    void resizeEvent(QResizeEvent*) override;

private:
    struct Layout {
        QRect title, imamLine, hero, dots, tiles, hadith, chromeBar;
        QRect presets[6];
        int presetCount = 0;
        QRect mode, imam, prev, next, reset, close;
    };
    Layout layout() const;
    void showChrome();
    void refreshImam();
    void applyChromeVisibility();
    void restyle();
    QString currentImam() const;
    bool mayBeFriday() const;

    TrackerDeps d_;
    shell::KeyMap keys_;
    QTimer chromeTimer_;
    wall::CornerClock clock_{[this] { update(); }};
    bool chromeVisible_ = false;
    bool revealedByPress_ = false;   ///< the last press only showed the buttons
    int listRounds_ = 0;             ///< how often the time of the buttons ran out while the imam list stood open
    bool resetArmed_ = false;   ///< «إعادة» was pressed once
    QElapsedTimer resetArmedAt_;
    void widenImamList();   ///< the open list is as wide as its longest name, however narrow the closed one
    QComboBox* imam_;
    bool imamEmpty_ = false;   ///< the roster has no names (the hint is shown instead of the list)
    bool refreshing_ = false;
    const content::TasbihData* tasbihData() const;
    mutable std::optional<content::TasbihData> tasbihCache_;
};

}  // namespace mithnah::tracker
