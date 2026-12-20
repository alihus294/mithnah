// The settings screen (F3): four tabs of rows over SettingsModel, behind the PIN gate. A thin painter and input router:
//  - locked  (a PIN is set, or the store is unavailable): only the PIN prompt exists; the rows are not even built (the model refuses writes
//    until unlock()), the gate never fails open and is asked again at every opening;
//  - open    : tabs, rows, scroll; every change is saved at once through the model (ConfigStore), so there is no "save" button and nothing
//    to lose on close. Stepper clicks are coalesced for 400 ms and flushed on close.
// Keys are the overlay's KeyMap (the help screen lists them); Esc is the router's (one layer). Inner dialogs are overlays of their own.
#pragma once

#include <QPointer>
#include <QString>
#include <QTimer>

#include <functional>

#include "settings/dialogs.h"
#include "settings/kit.h"
#include "settings/pin_entry_panel.h"
#include "settings/pin_gate.h"
#include "settings/settings_model.h"
#include "shell/feature_host.h"
#include "shell/overlay.h"

namespace mithnah::settings {

/// The three lines of a Clock row: the caption («وقت الشاشة»), the date, the time (ruling 749 gives the last two a box of their own ink).
enum class ClockPart { Caption, Date, Time };

class SettingsOverlay : public shell::Overlay {
    Q_OBJECT
public:
    SettingsOverlay(shell::FeatureHost& host, SettingsHub* hub, QWidget* parent);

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
    /// The area the rows are drawn in (widget coordinates). For tests.
    QRect rowsViewport() const;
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
    /// For the fit tests' failure messages: the font size in pixels that a design size paints at now, and how many lines a row's text takes (1 for rows that
    /// are not wrapped sentences). They say whether a height is out of proportion because of the type size or because of a line that wrapped.
    int fontPixels(double designPx) const;
    int lineCountOf(const QString& rowId) const;
    /// The height of the ink box a Clock row gives its time and its date, and the policy line pitch of the time's size, for the fit message (ruling 749).
    int clockTimeBoxHeight(bool compact) const;
    int clockDateBoxHeight() const;
    int clockDigitsHeight(bool compact) const;
    /// Where one line of a Clock row is drawn (its box), and the bounding box of the ink of that line drawn alone there, both in the overlay's coordinates; null when
    /// the row is no Clock row or has no such line. The ink of «م» and «ص» must lie inside the box, and no line's ink may meet the next one's (ruling 749; tests check it).
    QRect clockPartRect(const QString& rowId, ClockPart part) const;
    QRect clockInkRect(const QString& rowId, ClockPart part) const;
    /// That part of the row drawn alone by the painter's own helper (the one paintEvent calls), in the colour it has in the tab, on a transparent image of the size of the
    /// row's rectangle (its top left is rowRect(rowId).topLeft()).
    QImage clockPartImage(const QString& rowId, ClockPart part) const;
    /// Every row of the tab as it is laid out now, in ONE pass (the fit level is worked out once): the tests of the fit read many rows per cell and the single-row
    /// accessors each lay the tab out again. `lines` is as lineCountOf().
    struct RowReport {
        QString id;
        RowKind kind = RowKind::Info;
        QRect rect;
        int lines = 1;
    };
    QVector<RowReport> rowReports() const;
    /// One Clock row in one pass: its rectangle, the box and the ink of each of its three lines (indexed by ClockPart; null where the line is not there), and its time drawn alone.
    struct ClockReport {
        QRect row;
        QRect box[3];
        QRect ink[3];
        QImage timeAlone;
    };
    ClockReport clockReport(const QString& rowId) const;
    /// The gap a Clock row keeps between its lines (the caption, the date, the time) and under the time.
    int clockGap() const;

    // --- actions (keys and mouse both come here) ---
    void activateRow(const QString& rowId);
    /// +1: the left arrow (more / on / next option), -1: the right arrow.
    void adjustRow(const QString& rowId, int delta);
    /// Writes a pending stepper value now.
    void flushPending();
    bool hasPendingStep() const { return !pendingId_.isEmpty(); }

    QString exclusiveGroup() const override { return QStringLiteral("panel"); }
    const shell::KeyMap* keyMap() const override { return open_ ? &keys_ : nullptr; }
    /// The key table, for the help screen while settings are closed (the live map is a copy of it).
    static const shell::KeyMap& helpKeys();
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
        QRect rect;           ///< content coordinates (y = 0 at the top of the first row)
        QRect plus, minus, sw;
    };
    struct Layout {
        QRect title, subtitle, close, viewport, footer;
        QRect tabs[kTabCount];
        QVector<RowGeom> rows;
        int contentHeight = 0;
    };
    /// The rows and their layout as they are now, with the fit level worked out once (a caller that needs both calls this, not currentRows() and computeLayout()).
    struct View {
        QVector<Row> rows;
        Layout l;
    };
    View currentView(const kit::Look& look) const;
    /// The rows of the tab at a given fit level, with the stepper that is being dragged showing its pending value.
    QVector<Row> rowsAt(int level) const;
    /// `fit` is the level of the time tab's form (fitLevel()); -1 = the one that fits now.
    Layout computeLayout(const QVector<Row>& rows, const kit::Look& look, int fit = -1) const;
    /// True when what ruling 691 puts in view (the rows marked `essential`) lies inside the viewport of `l`.
    bool essentialFits(const QVector<Row>& rows, const Layout& l) const;
    /// The label a `third` row paints: the full one where it fits the button, else its short one (ruling 706 b).
    QString labelFor(const Row& row, int buttonWidth, const kit::Look& look) const;
    /// The text an Info row paints: its hint, or its shorter text when the hint does not fit one line and the row has one (the one-line zone name, 706 c).
    QString hintFor(const Row& row, int width, const kit::Look& look) const;
    int rowHeight(const Row& row, int width, const kit::Look& look) const;
    void ensureFocusVisible(const Layout& l, const QVector<Row>& rows);
    void ensureFocus(const QVector<Row>& rows);
    void moveFocus(int delta);
    /// A button that confirms a time is ignored for a moment after the tab found the time moved or its screen changed under the operator (click_guard.h).
    bool timeAnswerGuarded() const;
    void startTimeGuard();            ///< (re)starts the guard from now
    /// A proposal came, was answered or ended: the buttons beneath are held back, then the tab reads again.
    void onProposalsChanged();
    /// The operator answered the time here: a phone's question that is still up is moot (ruling 747), so it is declined through the backend and its panel goes.
    void endPhoneQuestion();
    /// What the operator sees of the time tab apart from the times themselves: the shape of the reading, the form that fits, and whether the two times share a
    /// day (a date line goes or comes). A change of any of them moves the buttons under the pointer.
    int timeScreenKey() const;
    bool moreLiesBelow(const Layout& l) const { return l.contentHeight > l.viewport.height(); }
    /// Enter / Space on a button that confirms a time and that is not fully in view: scrolls to it and does nothing else (true = handled).
    bool scrolledToAnswer();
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
    Tab tab_ = Tab::Basics;
    QString focusId_;
    std::int64_t timeChangedAtMs_ = 0;   ///< when the time tab last found the time moved or its screen changed shape (click_guard.h)
    bool timeChanged_ = false;
    QString focusSeen_;   ///< the focus the list was last scrolled to (paintEvent): a focus that has not changed since does not pull the scroll back
    int scroll_ = 0;
    shell::KeyMap keys_;
    QTimer stepTimer_;
    QTimer clockTimer_;   ///< the time tab re-reads the app's clock when the minute changes (single shot, only while that tab is shown)
    QString pendingId_;
    int pendingValue_ = 0;
};

}  // namespace mithnah::settings
