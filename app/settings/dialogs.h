// The inner dialogs of the settings screens. Each is an ordinary overlay (shell/overlay.h) at level kModal, so Esc closes exactly that
// dialog and nothing below it (old defect 10), a modal swallows the F-keys, and the parent screen keeps its state.
//   ListDialog       a list of choices (options of a setting, a yes/no confirmation, the files of a folder). Up/Down/Home/End/Enter, mouse, wheel.
//   TextDialog       one line of text in a real line edit (so typing never reaches key maps), Enter saves, Esc cancels. A refused text keeps the dialog
//                    and the text and says why beside the field; the limit is said at the limit; the dialog measures itself (UX-D9, rulings 645, 662, 663).
//   PinFlowDialog    set / change / remove the settings PIN (PinFlow) on the keypad.
#pragma once

#include <QLineEdit>
#include <QString>
#include <QVector>

#include <cstdint>
#include <functional>

#include "settings/click_guard.h"
#include "settings/pin_entry_panel.h"
#include "settings/pin_flow.h"
#include "shell/overlay.h"
#include "theme/theme_controller.h"

namespace mithnah::settings {

namespace dialog_ids {
inline constexpr char kChoice[] = "settings.choice";
inline constexpr char kConfirm[] = "settings.confirm";
inline constexpr char kText[] = "settings.text";
inline constexpr char kPin[] = "settings.pin";
inline constexpr char kFiles[] = "settings.files";
inline constexpr char kImams[] = "settings.imams";
}  // namespace dialog_ids

struct ListItem {
    QString label;
    QString detail;      ///< a second, smaller text at the left end of the row
    bool danger = false;
    bool enabled = true;
};

class ListDialog : public shell::Overlay {
    Q_OBJECT
public:
    ListDialog(const QString& id, theme::ThemeController* theme, const QString& title, QWidget* parent);

    void setTitle(const QString& title);
    void setFooter(const QString& footer);
    /// The words on the button under the list; «إلغاء» unless set. A list that saves each change at once has nothing to cancel: «إغلاق».
    void setCancelLabel(const QString& label);
    void setItems(const QVector<ListItem>& items, int selected = 0);
    const QVector<ListItem>& items() const { return items_; }
    const QString& footer() const { return footer_; }   ///< the text under the list (the confirmation question); for tests
    int selected() const { return selected_; }
    QString cancelLabel() const;                        ///< the words on the button under the list
    void select(int index);

    /// Called with the chosen index; return true to close the dialog (the usual case), false to stay (a folder was entered: setItems()).
    std::function<bool(int)> onChoose;
    /// Called when the dialog goes away without a choice (Esc, cancel button).
    std::function<void()> onCancel;

    /// What Enter / a click does for item `index`.
    void choose(int index);

    /// Where the row of item `index` is drawn now, in the dialog's own coordinates; empty when it is not in view.
    QRect rowRect(int index) const;
    QRect cancelRect() const;

    bool isModal() const override { return true; }
    const shell::KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;
    void aboutToClose() override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    struct Layout {
        QRect card, title, footer, list, cancel;
        int rowHeight = 0;
        int visibleRows = 0;
    };
    Layout computeLayout() const;
    void ensureVisible();

    theme::ThemeController* theme_;
    QString title_, footer_;
    QString cancelLabel_;   ///< empty: «إلغاء»
    QVector<ListItem> items_;
    int selected_ = 0;
    int first_ = 0;
    bool chosen_ = false;
    /// A row waits for the first paint of the list and a second after it; «إلغاء» and the keys never wait.
    ClickGuard guard_{{ClickGuard::Counts::FromPaint, ClickGuard::SafeAnswer::Waits, ClickGuard::Refusal::ChangesNothing}};
    shell::KeyMap keys_;
};

class TextDialog : public shell::Overlay {
    Q_OBJECT
public:
    TextDialog(const QString& id, theme::ThemeController* theme, const QString& title, const QString& hint, const QString& initial,
               int maxChars, QWidget* parent);

    QLineEdit* edit() { return edit_; }
    /// The error text for a value, empty when it is fine; shown under the field and the value is not accepted.
    std::function<QString(const QString&)> validate;
    /// Called with the accepted value (trimmed); the dialog closes afterwards.
    std::function<void(const QString&)> onAccept;
    /// Instead of onAccept when the caller can refuse: true = taken, the dialog closes; false = refused, the dialog stays with the text as typed (ruling 645).
    std::function<bool(const QString&)> onSubmit;
    std::function<void()> onCancel;
    /// The text the setting holds now. If it is not the text the dialog last saw (what it opened on, or what the last warning showed) and not what is being
    /// saved, the save says so (Str::TextChanged), keeps everything and remembers what it saw; the next save replaces (rulings 662, 796). A second change by a
    /// phone in between warns again: a text is never replaced without having been shown.
    std::function<QString()> liveText;

    /// The hint shown instead of the one given at construction while the text has Latin letters and no Arabic letter (ruling 645); empty: the same hint.
    void setHintLatin(const QString& hint);
    /// An empty text is refused with this message (the mosque's name); empty: an empty text is allowed.
    void setEmptyMessage(const QString& message) { emptyMessage_ = message; }

    /// Enter / the save button.
    void submit();
    /// The message under the field: what a refused text was refused for, else the limit line while the field holds its limit; empty otherwise.
    QString message() const;
    const QString& error() const { return error_; }
    /// The hint as it is drawn now (before it is shortened to fit).
    QString shownHint() const;

    /// Where everything stands, in the dialog's own coordinates (the window's), for the fit test (ruling 663). Computed the way painting does. (Not geometry(): that is QWidget's.)
    struct Geometry {
        QRect card, field, save, cancel;
        int hintLines = 0;      ///< lines of the hint drawn
        int hintLinesFull = 0;  ///< lines the hint takes when nothing is dropped
        int messageLines = 0;
        bool slotReserved = false;   ///< two small lines are kept free for a message even while there is none (ruling 793)
    };
    Geometry measured() const;

    bool isModal() const override { return true; }
    void aboutToClose() override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void showEvent(QShowEvent*) override;
    void focusInEvent(QFocusEvent*) override;

private:
    struct Layout {
        QRect card, title, hint, field, error, save, cancel;
        int hintLines = 0, hintLinesFull = 0, messageLines = 0;
        bool slotReserved = false;
    };
    /// Measures the card from what is to be shown: title, message, field and buttons are never cut; the hint loses lines from its last line (ruling 663), and
    /// «حفظ» and «إلغاء» stay where they are when a message comes or goes (ruling 793).
    Layout computeLayout() const;
    void placeEdit();

    theme::ThemeController* theme_;
    QString title_, hint_, hintLatin_, error_, seen_, emptyMessage_;
    int maxChars_ = 0;
    QLineEdit* edit_;
    bool accepted_ = false;
};

class PinFlowDialog : public shell::Overlay {
    Q_OBJECT
public:
    /// `supportContact`: what the owner reads from its config as it opens the dialog (UX-D1, see PinFlow).
    PinFlowDialog(security::SecretsStore* secrets, theme::ThemeController* theme, PinFlow::Kind kind, QWidget* parent, const QString& supportContact = QString());

    const PinFlow& flow() const { return flow_; }
    PinEntryPanel* panel() { return panel_; }
    /// What the keypad's Enter does (tests call it with a typed PIN).
    void submit(const QString& pin);
    /// Called once when the flow ends (Done: success text; Failed: the message).
    std::function<void(PinFlow::Stage, const QString& text)> onFinished;

    bool isModal() const override { return true; }
    bool handleKey(QKeyEvent* event) override;
    /// The screen closed: a check still out is dropped (its answer is never used).
    void aboutToClose() override;

protected:
    void resizeEvent(QResizeEvent*) override;

private:
    void refresh();
    void stageDone(PinFlow::Stage stage);

    security::SecretsStore* secrets_;
    PinFlow flow_;
    PinEntryPanel* panel_;
    bool reported_ = false;
};

}  // namespace mithnah::settings
