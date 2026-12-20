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
    /// The value a two-line row draws at the left. The support contact goes through text::contactText (ruling 630); every typed text (the
    /// announcement, the mosque, imam and place names; the imam is a Choice row) through text::keepPhoneNumbers, so a telephone number in it keeps
    /// its typed order (ruling 629); any other row's value is unchanged. Public so a test can lay the very same string out.
    static QString shownValue(const Row& row);
    /// A typed name shown in a list (the imam's): the same rule as shownValue.
    static QString shownName(const QString& typed);
    bool handleKey(QKeyEvent* event) override;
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
    Layout computeLayout(const QVector<Row>& rows, const kit::Look& look) const;
    int rowHeight(const Row& row, int width, const kit::Look& look) const;
    void ensureFocusVisible(const Layout& l, const QVector<Row>& rows);
    void ensureFocus(const QVector<Row>& rows);
    void moveFocus(int delta);
    /// The index of the row that has the focus; -1: none. While the update's button that had it is away (a check is running, the line about
    /// what the update waits for stands in its place, or the other button came) the update's line keeps the place: the list does not jump to its
    /// top, Enter does nothing there, and the arrow down reaches the button that is there now.
    int focusPlace(const QVector<Row>& rows) const;
    void applyGate(const GateStatus& s);
    void report(const common::Status& status, const QString& okMessage = QString());
    void present(const common::Error& error);
    void postInfo(const QString& key, const QString& title);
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
    int scroll_ = 0;
    shell::KeyMap keys_;
    QTimer stepTimer_;
    QTimer clockTimer_;   ///< the time tab re-reads the app's clock when the minute changes (single shot, only while that tab is shown)
    QString pendingId_;
    int pendingValue_ = 0;
};

}  // namespace mithnah::settings
