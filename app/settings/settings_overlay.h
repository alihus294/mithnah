// The settings screen (F3): the list of its sections at the right and the rows of the chosen one at its left, over SettingsModel, behind the PIN gate. A thin
// painter and input router:
//  - locked  (a PIN is set, or the store is unavailable): only the PIN prompt exists; the rows are not even built (the model refuses writes
//    until unlock()), the gate never fails open and is asked again at every opening;
//  - open    : sections, rows (grouped), scroll; every change is saved at once through the model (ConfigStore), so there is no "save" button and nothing
//    to lose on close. Stepper clicks are coalesced for 400 ms and flushed on close.
// Keys are the overlay's KeyMap (the help screen lists them); Esc is the router's (one layer). Inner dialogs are overlays of their own.
#pragma once

#include <algorithm>

#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>
#include <vector>

#include "settings/click_guard.h"
#include "settings/dialogs.h"
#include "settings/kit.h"
#include "settings/pin_entry_panel.h"
#include "settings/pin_gate.h"
#include "settings/settings_model.h"
#include "settings/time_set_dialog.h"
#include "shell/feature_host.h"
#include "shell/overlay.h"

namespace mithnah::settings {

/// The three lines of a Clock row: the caption («وقت الشاشة»), the date, the time (ruling 749 gives the last two a box of their own ink).
enum class ClockPart { Caption, Date, Time };

class SettingsOverlay : public shell::Overlay {
    Q_OBJECT
public:
    SettingsOverlay(shell::FeatureHost& host, SettingsHub* hub, QWidget* parent);

    /// The toast of an error of the settings (UX-D1, ruling 535): the catalogue's, with its title, hint and support footer, for a code the catalogue knows; for the
    /// settings' own codes (kLocked, kFile, the import and logo refusals, ...) their title, the sentence that says what to do (Str::...Hint), and, for the
    /// ones the person cannot mend, whom to call. A refusal that already says how to mend it in its title (a logo over 2 MB) has no second sentence.
    static shell::ToastSpec errorToast(const common::Error& error, const QString& supportContact);

    // --- state (tests, help) ---
    bool isLocked() const { return !open_; }
    const GateStatus& gateStatus() const { return gate_status_; }
    PinEntryPanel* gatePanel() { return panel_; }
    /// The gate's keypad Enter (tests call it with a typed PIN).
    void submitGatePin(const QString& pin);
    /// The time tab: a reading of the clock now (tests call it instead of waiting for the minute).
    void refreshClock();
    SettingsModel* model() { return &model_; }
    Tab tab() const { return tab_; }
    /// How far the list is scrolled (tests).
    int scrollOffset() const { return scroll_; }
    /// Where a row is on the screen now (widget coordinates, scroll applied); an empty rect when there is no such row. For tests.
    QRect rowRect(const QString& rowId) const;
    /// Where the key line at the foot of the list of sections is drawn; empty while a message covers its place, or where the window leaves no room. For tests.
    QRect footerRect() const;
    /// The section's item in the list at the right, as painted now (tests).
    QRect tabRect(Tab tab) const;
    /// The area the rows are drawn in (widget coordinates): a scrolled list leaves the line of «إغلاق» empty. For tests.
    QRect rowsViewport() const;
    /// What the list is clipped to as painted now: the viewport, or, where the list goes on below it, the viewport ending on a whole line (rows 16 and 18): a row
    /// that would be cut is left for the scroll, and a wrapped sentence ends after its last whole line.
    QRect listClip() const;
    void setTab(Tab tab);
    QString focusedRowId() const { return focusId_; }
    void focusRow(const QString& rowId);
    QVector<Row> currentRows() const;
    /// How far the time tab has had to yield for a time question to fit (ruling 706): 0 nothing; 1 (a) no subtitle and tight spacing; 2 (b) also the three
    /// answers in one row; 3 (c) also the zone warning in its one-line name. Each level is used only when the one before did not fit the rows that ruling 691
    /// puts in view, measured on the real rows. Decided from the rows and the window, never from a size table. 0 on every other tab.
    int fitLevel() const;
    /// True when the list is longer than its viewport: the scroll mark at the edge is drawn, which is the tab's way of saying that more lies below (ruling 691).
    bool moreLiesBelow() const;
    /// For the fit tests' failure messages: the font size in pixels that a design size paints at now.
    int fontPixels(double designPx) const;
    /// The height of the ink box a Clock row gives its time and its date, and the policy line pitch of the time's size, for the fit message (ruling 749).
    int clockTimeBoxHeight(bool compact) const;
    int clockDateBoxHeight() const;
    double clockDateDesignPx() const;   ///< the design size the date line is drawn in now
    int clockDigitsHeight(bool compact) const;
    /// Every row of the tab as it is laid out now, in ONE pass (the fit level is worked out once): the tests of the fit read many rows per cell and rowRect()
    /// lays the tab out again each time. `lines` is how many lines the row's text takes (1 for rows that are not wrapped sentences): it says whether a height is out of
    /// proportion because of the type size or because of a line that wrapped.
    struct RowReport {
        QString id;
        RowKind kind = RowKind::Info;
        QRect rect;
        int lines = 1;
        int linePitch = 0;   ///< a wrapped sentence (an information row with no label): the pitch of its lines, drawn from rect.top() + 4; 0 for other rows
    };
    QVector<RowReport> rowReports() const;
    /// One Clock row in one pass, in the overlay's coordinates: its rectangle; the box of each of its three lines and the bounding box of the ink of that line drawn alone
    /// there (indexed by ClockPart; null where the line is not there); and its time drawn alone by the painter's own helper (the one paintEvent calls), in the colour it has
    /// in the tab, on a transparent image of the size of the row. The ink of «م» and «ص» must lie inside the box, and no line's ink may meet the next one's (ruling 749).
    struct ClockReport {
        QRect row;
        QRect box[3];
        QRect ink[3];
        QImage timeAlone;
    };
    ClockReport clockReport(const QString& rowId) const;

    // --- actions (keys and mouse both come here) ---
    void activateRow(const QString& rowId);
    /// +1: the left arrow (a minute more), -1: the right arrow. On a choice row either opens the list; on a switch neither does anything (1.0.6, S-1).
    void adjustRow(const QString& rowId, int delta);
    /// Writes a pending stepper value now.
    void flushPending();
    /// «ضبط التاريخ والوقت» above this screen (1.0.6, E-1b). Null while this screen is locked or the app has no clock: there is no other way to it.
    TimeSetDialog* openTimeSet();
    bool hasPendingStep() const { return !pendingId_.isEmpty(); }

    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
    const shell::KeyMap* keyMap() const override { return open_ ? &keys_ : nullptr; }
    /// The key table, for the help screen while settings are closed (the live map is a copy of it).
    static const shell::KeyMap& helpKeys();
    /// The value a two-line row draws at the left. The support contact goes through text::contactText (ruling 630); every typed text (the
    /// announcement, the mosque, imam and place names; the imam is a Choice row) through text::keepPhoneNumbers, so a telephone number in it keeps
    /// its typed order (ruling 629); any other row's value is unchanged. Public so a test can lay the very same string out.
    static QString shownValue(const Row& row);
    /// A typed name shown in a list (the imam's): the same rule as shownValue.
    static QString shownName(const QString& typed);
    bool handleKey(QKeyEvent* event) override;
    /// The main window becoming active again (the operator comes back from Windows' own dialog): the time tab reads again.
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool onAction(const QString& action) override;
    bool requestClose() override;
    void aboutToClose() override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    struct RowGeom {
        int index = 0;
        QRect rect;           ///< content coordinates (y = 0 at the top of the list, the line of «إغلاق»)
        QRect plus, minus, sw;
        int group = -1;       ///< the ground it lies on (Layout::groups); -1: a heading, or a word on the heading's line
        bool band = false;    ///< the first heading, on the line of «إغلاق»
        bool ruleTop = false, ruleSide = false;   ///< the hairlines that part it from the row above and from the column at its left
    };
    /// The form of the time tab: its level (fitLevel()) and whether the large sizes are used. The update section takes the close sizes too where its panel needs them.
    struct Fit {
        int level = 0;
        bool large = true;
    };
    struct Layout {
        bool large = true;
        QRect side, title, subtitle, close, viewport, footer;
        QRect tabs[kTabCount];
        std::vector<RowGeom> rows;   ///< not a QVector: gcc 11 and later take its append for an overflow (-Wstringop-overflow)
        QVector<QRect> groups;   ///< content coordinates
        int band = 0;            ///< the height of the line of «إغلاق»
        int contentHeight = 0;
    };
    /// The rows and their layout as they are now, with the fit level worked out once (a caller that needs both calls this, not currentRows() and computeLayout()).
    struct View {
        QVector<Row> rows;
        Layout l;
        int listHeight = 0;   ///< the list's viewport before a message over its foot ends it higher up
    };
    View currentView(const kit::Look& look) const;
    QRect listArea(const Layout& l) const;
    QRect listClip(const View& view, const kit::Look& look) const;
    void paintSide(QPainter* p, const Layout& l, const kit::Look& look) const;
    void paintRow(QPainter* p, const Row& row, const RowGeom& g, const Layout& l, const QRect& r, const kit::Look& look) const;
    /// The rows of the tab at a given fit level, with the stepper that is being dragged showing its pending value.
    QVector<Row> rowsAt(int level) const;
    /// The form that fits now: at each level the large sizes are tried before the close ones; {0, large} on every other tab.
    Fit fit() const;
    Layout computeLayout(const QVector<Row>& rows, const kit::Look& look, Fit form) const;
    /// True when what ruling 691 puts in view (the rows marked `essential`) lies inside the viewport of `l`.
    bool essentialFits(const QVector<Row>& rows, const Layout& l, bool coreOnly = false) const;   ///< coreOnly: without those a level may give up (essential 2)
    /// The label a `third` row paints: the full one where it fits the button, else its short one (ruling 706 b).
    QString labelFor(const Row& row, int buttonWidth, const kit::Look& look, bool large) const;
    /// The text an Info row paints: its hint, or its shorter text when the hint does not fit one line and the row has one (the one-line zone name, 706 c).
    QString hintFor(const Row& row, int width, const kit::Look& look, bool large) const;
    int rowHeight(const Row& row, int width, const kit::Look& look, bool large) const;
    void ensureFocusVisible(const Layout& l, const QVector<Row>& rows);
    /// What ensureFocusVisible brings into view: the focused row, or for the update's button its line (with the button that may stand under it), in the list's own
    /// coordinates (no scroll); null when the focus is on no row.
    QRect followedArea(const Layout& l, const QVector<Row>& rows) const;
    /// followedArea as the paint compares it: the same height, the top counted from the top of the `update.status` row (null where there is no such area).
    QRect followedShape(const Layout& l, const QVector<Row>& rows) const;
    void ensureFocus(const QVector<Row>& rows);
    void moveFocus(int delta);
    void goToFirstStep();             ///< after «لا»: the first step to mend the time in view, the focus on its control
    /// Scrolls the list so that the rows `first` to `last` of `view` are in sight; where they do not fit, the first is.
    void showSpan(const View& view, int first, int last);
    /// A proposal came, was answered or ended: the buttons beneath are held back, then the tab reads again.
    void onProposalsChanged();
    /// The operator answered the time here: a phone's question that is still up is moot (ruling 747), so it is declined through the backend and its panel goes.
    void endPhoneQuestion();
    /// What the operator sees of the time tab apart from the times themselves: the shape of the reading, the form that fits, and whether the two times share a
    /// day (a date line goes or comes). A change of any of them moves the buttons under the pointer.
    int timeScreenKey() const;
    bool moreLiesBelow(const Layout& l) const { return l.contentHeight > l.viewport.height(); }
    /// Keeps scroll_ inside the list of `l`, or where the hold has it.
    void clampScroll(const Layout& l) { scroll_ = std::clamp(scroll_, 0, std::max({0, l.contentHeight - l.viewport.height(), heldScroll_})); }
    /// An acting key (an arrow, Enter, Space) while the focused row is not fully in view (the wheel moved the list, or the tab opened above it): scrolls to it
    /// and does nothing else (true = handled), so no switch, minute or answer is changed unseen (1.0.6, M2).
    /// «افحص الآن» alone acts at once: a check blanks nothing (ruling 855 Q7).
    bool scrolledToFocus();
    /// Left / Right on the row that has the focus.
    void arrowOnFocus(int delta);
    /// The index of the row that has the focus; -1: none. While the update's button that had it is away (a check is running, the line about
    /// what the update waits for stands in its place, or the other button came) the update's line keeps the place: the list does not jump to its
    /// top, Enter does nothing there, and the arrow down reaches the button that is there now.
    int focusPlace(const QVector<Row>& rows) const;
    void applyGate(const GateStatus& s);
    void report(const common::Status& status, const QString& okMessage = QString());
    void present(const common::Error& error);
    void postInfo(const QString& key, const QString& title);
    void answerTime(const common::Status& s);
    ListDialog* openList(const QString& id, const QString& title, const QVector<ListItem>& items, int selected);
    void confirm(const QString& title, const QString& text, const QString& yesLabel, bool danger, std::function<void()> onYes);
    void editText(const QString& rowId);
    void chooseFor(const QString& rowId);
    void openImamList();
    void openPinFlow(PinFlow::Kind kind);
    void pickFolder(const QString& title, std::function<void(const QString&)> onPicked);
    void pickFile(const QString& title, const QStringList& extensions, std::function<void(const QString&)> onPicked);
    QStringList fileRoots() const;

    shell::FeatureHost& host_;
    SettingsHub* hub_;
    PinGate gate_;
    SettingsModel model_;
    PinEntryPanel* panel_;
    GateStatus gate_status_;
    bool open_ = false;
    Tab tab_ = Tab::Mosque;
    QString focusId_;
    /// The buttons that confirm a time wait after the tab found the time moved, or its screen changed or came back under the operator (rulings 735, 890).
    ClickGuard timeGuard_{{ClickGuard::Counts::FromHold, ClickGuard::SafeAnswer::Waits, ClickGuard::Refusal::StartsAgain}};
    /// The steps to mend the time wait after «لا» was pressed or a «نعم» was refused.
    ClickGuard stepsGuard_{{ClickGuard::Counts::FromHold, ClickGuard::SafeAnswer::Waits, ClickGuard::Refusal::ChangesNothing}};
    QString focusSeen_;   ///< the focus the list was last scrolled to (paintEvent): a focus that has not changed since does not pull the scroll back
    int scroll_ = 0;
    int heldScroll_ = -1;          ///< where the list stays, past its end, after a message left the foot of the window; -1: no hold (the next focus move or wheel, or a list of another height, ends it)
    int heldContentHeight_ = -1;   ///< the height of the list the hold was taken for
    bool seenMessage_ = false;     ///< a message stood over the foot of the window at the last paint
    QRect followedShape_;          ///< the update's lines the list last followed, by their height and their top from the status line (paintEvent): the list follows them again only when they, or the viewport, changed
    int followedViewportHeight_ = -1;
    int seenViewportHeight_ = 0;   ///< the list's height at the last paint (a message over the foot of the list shortens it)
    shell::KeyMap keys_;
    QTimer stepTimer_;
    QTimer clockTimer_;   ///< the time tab re-reads the app's clock when the minute changes (single shot, only while that tab is shown)
    QString pendingId_;
    int pendingValue_ = 0;
};

}  // namespace mithnah::settings
