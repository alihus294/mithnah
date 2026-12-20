// The two small dialogs of the library, each an overlay of its own at level::kModal, so "Esc closes exactly one layer" holds with no special
// case (old defect 10: Esc inside the editor or the delete confirmation also closed the whole picker and lost a pasted draft):
//   ConfirmOverlay       "delete X permanently?"  The SAFE choice (cancel) is selected when it opens.
//   CustomEditorOverlay  add / edit one of the operator's own items: title, source, body with a live counter (warning from 18,000 of 20,000).
#pragma once

#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>

#include <functional>

#include "common/result.h"
#include "content/custom_store.h"
#include "shell/overlay.h"
#include "shell/overlay_manager.h"
#include "theme/theme_controller.h"

namespace mithnah::library {

inline constexpr int kBodyWarnAt = 18000;

class ConfirmOverlay : public shell::Overlay {
    Q_OBJECT
public:
    ConfirmOverlay(theme::ThemeController* theme, const QString& title, const QString& text, const QString& confirmLabel, std::function<void()> onConfirm,
                   QWidget* parent);

    bool isModal() const override { return true; }
    const shell::KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;

    bool confirmSelected() const { return confirmSelected_; }
    /// Runs the selected button (Enter). Confirm: calls the callback once and closes. Cancel: closes.
    void activate();
    QRect confirmRect() const;
    QRect cancelRect() const;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    struct Layout {
        QRect card, title, body, cancel, confirm;
    };
    Layout layout() const;

    theme::ThemeController* theme_;
    QString title_, text_, confirmLabel_;
    std::function<void()> onConfirm_;
    shell::KeyMap keys_;
    bool confirmSelected_ = false;
    bool done_ = false;
};

class CustomEditorOverlay : public shell::Overlay {
    Q_OBJECT
public:
    /// `existing` null: a new item. `save` returns the status of the store call; on failure the dialog stays open and shows the catalogue text.
    using SaveFn = std::function<common::Status(const QString& title, const QString& source, const QString& body)>;
    /// `overlays`: where the "discard the text?" question opens (ruling 167); null: closing never asks.
    CustomEditorOverlay(theme::ThemeController* theme, int tab, const content::CustomItem* existing, SaveFn save, QWidget* parent,
                        shell::OverlayManager* overlays = nullptr);

    bool isModal() const override { return true; }
    /// Esc and the cancel button: with unsaved text they ask «تجاهل النص؟» first (the answer "no" is selected); without it they close.
    bool requestClose() override;
    QLineEdit* titleEdit() const { return title_; }
    QLineEdit* sourceEdit() const { return source_; }
    QPlainTextEdit* bodyEdit() const { return body_; }
    QPushButton* saveButton() const { return saveBtn_; }
    /// Validates and calls the save function; true when it saved (the overlay then asks to close).
    bool submit();
    /// The line under the body: the live counter text, or the reason the item cannot be saved yet. An error comes with its hint on the next paragraph (UX-D1).
    QString statusLine() const;
    /// What the card shows of the status line: all of it where the window has the room, else from the end first (the support lines, then the hint) down to
    /// the title, which always stays (ruling 814's manner). The body field keeps its floor.
    QString shownStatus() const { return shownStatus_.isNull() ? statusLine() : shownStatus_; }
    /// The status line is an error with its hint (more than one line, in the whole width; the note «لم يُحفظ بعد» gives way).
    bool statusHasHint() const;
    /// The support contact a save error that is not the person's to mend says to call (UX-D1; empty: none registered). The owner reads it as it opens the dialog.
    void setSupportContact(const QString& supportContact);
    QString supportContact() const { return supportContact_; }
    /// The parts of the card in this widget's coordinates (tests: each stays whole inside the window, the field above the status line and the status above the buttons).
    QRect cardRect() const { return card_; }
    QRect statusRect() const { return counter_; }
    QRect saveRect() const { return saveBtn_->geometry(); }
    bool canSave() const;
    /// True while a field holds text that differs from what the item had when the editor opened (an empty new item has none). Ruling 146.
    bool hasUnsavedText() const;
    /// An unsaved dua is worth more than one night's update: the idle close leaves this editor alone while it holds typed text.
    bool idleCloseBlocked() const override { return hasUnsavedText(); }

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent*) override;

private:
    void relayout();
    QString shownStatus_;   ///< what relayout() settled on (null: not laid out yet)
    void refresh();
    void style();

    theme::ThemeController* theme_;
    int tab_;
    bool isNew_;
    SaveFn save_;
    shell::OverlayManager* overlays_;
    QLineEdit* title_;
    QLineEdit* source_;
    QPlainTextEdit* body_;
    QPushButton* saveBtn_;
    QPushButton* cancelBtn_;
    bool closeAnyway_ = false;   ///< saved, or the text was given up: closing does not ask
    QString error_;
    QString supportContact_;
    QString initialTitle_, initialSource_, initialBody_;   ///< what the fields held when the editor opened
    QRect titleLabel_, sourceLabel_, bodyLabel_, counter_, unsaved_, heading_, card_;
};

}  // namespace mithnah::library
