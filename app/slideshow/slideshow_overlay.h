// The slideshow screen (old SlideshowOverlay.jsx, rebuilt): the open deck's current PAGE, drawn with the same geometry the paginator cut it
// with. It is a view of AppState, never a state of its own: every key and click is a command (next, prev, goto, blank, close), so the wall
// and the phone cannot disagree (old defects 9-11, 20: a keydown handler per overlay, GOTO round trips, DOM measurement).
//
// Keys (the router offers them only when no text field has focus and this is the top overlay; the table is also what help prints):
//   Left, PageDown, Space   next page          (right-to-left reading: "forward" is leftwards, as the presenter remote and the old handler)
//   Right, PageUp           previous page
//   Home / End              first / last page
//   B, .                    blank layer on/off
//   Ctrl + / Ctrl - / Ctrl 0  font scale up / down / back to 100 %
//   Esc                     closes (the router -> requestClose -> AppState); nothing else closes it
// Chrome (close, font, prev/next buttons) shows on a click or a touch only and hides 6 s after the last one (ruling 901: the worshippers see
// no buttons): moving the mouse, the keys and the phone show none. Controls are painted, not widgets, so no control can own Space or the arrows.
#pragma once

#include <QPointer>
#include <QTimer>

#include "appstate/app_state.h"
#include "shell/overlay.h"
#include "slideshow/reading_settings.h"
#include "slideshow/resumed_deck.h"
#include "text/fit.h"
#include "theme/theme_controller.h"
#include "wall/corner_clock.h"

namespace mithnah::slideshow {


inline constexpr int kChromeHideMs = 6000;
inline constexpr int kFooterHoldMs = 1000;   // as the click guard of the settings (settings/click_guard.h)

class SlideshowOverlay : public shell::Overlay {
    Q_OBJECT
public:
    SlideshowOverlay(appstate::AppState* state, theme::ThemeController* theme, ReadingSettings* settings, QWidget* parent = nullptr);

    const shell::KeyMap* keyMap() const override { return &keys_; }
    /// The key table, for the help screen while the slideshow is closed (the live map is a copy of it).
    static const shell::KeyMap& helpKeys();
    bool onAction(const QString& action) override;
    /// Commands AppState to close; the overlay is removed by the manager (or earlier by the feature reacting to the state change).
    bool requestClose() override;

    /// The clock in the corner (wall::CornerClock::feed). Not fed: no clock.
    void setClock(const common::Clock* clock, std::function<bool()> twelveHour, std::function<time::TimeTrust()> trust) {
        clock_.feed(clock, std::move(twelveHour), std::move(trust));
    }
    /// The deck that came back by itself after a restart (UX-B4): while it is pending, a line in the footer says so and what to press (null: never).
    void setResumedDeck(ResumedDeck* resumed);
    bool resumedLineShown() const;
    /// The line's box in this widget's coordinates (empty while it is not shown).
    QRect resumedLineRect() const;

    /// What the screen says now (tests compare these with AppState).
    QString badgeText() const;
    bool chromeVisible() const { return chromeVisible_; }
    int chromeTimeoutMs() const { return chromeTimer_.interval(); }
    /// The chrome timer fired (most tests do not wait for it).
    void chromeTimedOut();
    /// The geometry the current page was cut with versus the one the window has now.
    ReadingGeometry geometry() const;
    /// Click targets in window coordinates (empty while the chrome is hidden; previous and next also while the resumed line is shown).
    QRect closeButtonRect() const;
    QRect smallerButtonRect() const;
    QRect largerButtonRect() const;
    QRect prevButtonRect() const;
    QRect nextButtonRect() const;
    /// The box of the deck's name over the page: between the close button and the font buttons, and the same whether the controls show or not.
    QRect deckTitleRect() const;
    /// The size the deck's name is drawn at in that box, on two lines at most.
    text::FitResult deckTitleFit(const QString& title) const;
    /// The deck's name as painted: whole, or cut on a word with «…» where two lines at the floor size do not hold it.
    QString deckTitleShown(const QString& title) const;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void showChrome();
    void changeFont(int direction);
    QRect buttonRect(int index) const;
    QRect buttonPlace(int index) const;   ///< where the button stands, shown or not

    appstate::AppState* state_;
    theme::ThemeController* theme_;
    ReadingSettings* settings_;
    shell::KeyMap keys_;
    QTimer chromeTimer_;
    QTimer footerHold_;
    wall::CornerClock clock_{[this] { update(); }};
    QPointer<ResumedDeck> resumed_;
    bool chromeVisible_ = false;
    bool revealedByPress_ = false;   ///< the last press only showed the buttons
    bool repaginatePending_ = false;
    bool footerJustFreed_ = false;   ///< the line of a deck that came back left within the last kFooterHoldMs: the second press of a double click turns no page
    QSize paginatedFor_;
};

}  // namespace mithnah::slideshow
