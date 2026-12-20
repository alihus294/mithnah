// The inner dialogs of the settings screens. Each is an ordinary overlay (shell/overlay.h) at level kModal, so Esc closes exactly that
// dialog and nothing below it (old defect 10), a modal swallows the F-keys, and the parent screen keeps its state.
//   ListDialog       a list of choices (options of a setting, a yes/no confirmation, the files of a folder). Up/Down/Home/End/Enter, mouse, wheel.
//   TextDialog       one line of text in a real line edit (so typing never reaches key maps), Enter saves, Esc cancels.
//   PinFlowDialog    set / change / remove the settings PIN (PinFlow) on the keypad.
#pragma once

#include <QLineEdit>
#include <QString>
#include <QVector>

#include <functional>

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
    void setItems(const QVector<ListItem>& items, int selected = 0);
    const QVector<ListItem>& items() const { return items_; }
    const QString& footer() const { return footer_; }   ///< the text under the list (the confirmation question); for tests
    int selected() const { return selected_; }
    void select(int index);

    /// Called with the chosen index; return true to close the dialog (the usual case), false to stay (a folder was entered: setItems()).
    std::function<bool(int)> onChoose;
    /// Called when the dialog goes away without a choice (Esc, cancel button).
    std::function<void()> onCancel;

    /// What Enter / a click does for item `index`.
    void choose(int index);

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
    QVector<ListItem> items_;
    int selected_ = 0;
    int first_ = 0;
    bool chosen_ = false;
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
    /// Called with the accepted value; the dialog closes afterwards.
    std::function<void(const QString&)> onAccept;
    std::function<void()> onCancel;

    /// Enter / the save button.
    void submit();
    const QString& error() const { return error_; }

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
    };
    Layout computeLayout() const;
    void placeEdit();

    theme::ThemeController* theme_;
    QString title_, hint_, error_;
    QLineEdit* edit_;
    bool accepted_ = false;
};

class PinFlowDialog : public shell::Overlay {
    Q_OBJECT
public:
    PinFlowDialog(security::SecretsStore* secrets, theme::ThemeController* theme, PinFlow::Kind kind, QWidget* parent);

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
