// The way back from a forgotten PIN, on the screen (UX-D10; rulings 634, 635, 664): what to put on a USB stick, what the answer «نعم» removes,
// whether the stick in the PC has the name, and whom to call. Opened by the button «نسيت الرقم السري؟» of the four PIN prompts.
//
// It explains and nothing else: it checks no PIN, counts nothing, reads no file and raises no question. The PIN goes only when a stick is put in
// and a person answers the question at the wall (app/integration, rulings 76, 132, 373, 374); that question opens above this card.
//
// It belongs to the prompt it was opened from (635 d): it closes by that prompt's idle rule, and it goes when the prompt goes.
#pragma once

#include <QPointer>
#include <QRect>
#include <QString>
#include <QVector>

#include "settings/hub.h"
#include "shell/feature_host.h"
#include "shell/overlay.h"

namespace mithnah::settings {

class PinHelpOverlay final : public shell::Overlay {
    Q_OBJECT
public:
    enum class Part { Title, Step1, Name, Step2, Removes, Stick, Contact };
    struct Line {
        Part part;
        QString text;
    };

    /// `prompt`: the open PIN prompt it was asked for.
    PinHelpOverlay(shell::FeatureHost& host, SettingsHub* hub, shell::Overlay* prompt, QWidget* parent);
    /// The overlays that ask for a PIN: the settings and pairing screens, the PIN dialog of the settings, the quit dialog.
    static bool asksForPin(const QString& overlayId);

    /// What the card says now, from top to bottom.
    QVector<Line> lines() const;
    QString textOf(Part part) const;
    /// On how many lines that part stands now.
    int lineCountOf(Part part) const;
    QRect cardRect() const { return computeLayout().card; }
    QRect backButton() const { return computeLayout().back; }

    bool isModal() const override { return true; }
    bool handleKey(QKeyEvent* event) override;
    qint64 idleCloseAfterMs() const override;
    bool idleCloseBlocked() const override { return prompt_ && prompt_->idleCloseBlocked(); }

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    /// The second press of the double click that opened the card answers nothing on it.
    void mouseDoubleClickEvent(QMouseEvent*) override {}

private:
    /// One try at fitting the card: widths, spacing and text in design units.
    struct Step {
        int cardW;
        double spacing, title, body, name, small;
    };
    struct Placed {
        Line line;
        QRect rect;
        double design;
    };
    struct Layout {
        QRect card, back;
        QVector<Placed> lines;
    };
    Layout computeLayout() const;
    Layout layoutFor(const QVector<Line>& lines, const Step& step) const;

    shell::FeatureHost& host_;
    QPointer<SettingsHub> hub_;
    QPointer<shell::Overlay> prompt_;
};

}  // namespace mithnah::settings
