#include "settings/pin_help_overlay.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

#include "security/secrets_store.h"
#include "settings/dialogs.h"
#include "settings/kit.h"
#include "settings/strings_ar.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"

namespace mithnah::settings {

namespace {
constexpr double kContactText = 48;   ///< whom to call is the first thing to do, and the largest line under the title

/// The app's own sentences stand close; the title, the folder's name and the contact (typed words) keep the full line.
text::TextStyle partStyle(const kit::Look& look, PinHelpOverlay::Part part, double design, const QColor& color, Qt::Alignment align = Qt::AlignRight) {
    using Part = PinHelpOverlay::Part;
    switch (part) {
        case Part::Title: return kit::titleStyle(look, design, color, align);
        case Part::Name: case Part::Contact: return kit::style(look, design, color, align);
        case Part::Step1: case Part::Step2: case Part::Removes: case Part::Stick: break;
    }
    return kit::noteStyle(look, design, color, align);
}
}  // namespace

PinHelpOverlay::PinHelpOverlay(shell::FeatureHost& host, SettingsHub* hub, shell::Overlay* prompt, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(shell::ids::kPinHelp), shell::level::kCritical, parent), host_(host), hub_(hub), prompt_(prompt) {
    const auto repaintNow = [this] { update(); };
    connect(hub, &SettingsHub::pinStickChanged, this, repaintNow);
    connect(&host_.theme, &theme::ThemeController::changed, this, repaintNow);
    connect(&host_.config, &config::ConfigStore::changed, this, repaintNow);
    // the prompt goes (its idle time is up, the PIN was removed): the card has nothing to go back to
    connect(&host_.overlays(), &shell::OverlayManager::closed, this, [this, promptId = prompt->overlayId()](const QString& id) {
        if (id == promptId) host_.overlays().forceClose(overlayId());
    });
}

bool PinHelpOverlay::asksForPin(const QString& id) {
    return id == QLatin1String(shell::ids::kSettings) || id == QLatin1String(shell::ids::kPairing) || id == QLatin1String(shell::ids::kQuit) ||
           id == QLatin1String(dialog_ids::kPin);
}

qint64 PinHelpOverlay::idleCloseAfterMs() const { return prompt_ ? host_.overlays().idleTimeoutFor(prompt_.data()) : -1; }

QVector<PinHelpOverlay::Line> PinHelpOverlay::lines() const {
    // the store's state as it is known now: none of these calls reads the file (pinLockedForMs does not when the store is usable)
    const std::string code = host_.secrets.unavailableCode();
    QString removes;
    if (code.empty()) {
        removes = str(Str::PinHelpKept);
        if (host_.secrets.pinLockedForMs() > 0) removes += QLatin1Char(' ') + str(Str::PinHelpNoWait);
    } else {
        removes = str(code == security::kErrReadOnly ? Str::PinHelpNewer : Str::PinHelpUnreadable);
    }
    Str stick = Str::PinHelpNoStick;
    if (hub_ && hub_->pinStick() == PinStick::NoName) stick = Str::PinHelpNoName;
    if (hub_ && hub_->pinStick() == PinStick::Found) stick = Str::PinHelpFound;
    // nobody can write a contact in the settings from here: with none it says whom to call (rulings 631, 651)
    const QString contact = host_.config.config().supportContact;
    const bool known = !text::contactText(contact).isEmpty();
    return {{Part::Title, shell::strings::pinHelp()},
            {Part::Contact, known ? shell::strings::supportContactLine(contact) : shell::strings::supportContactAskInstaller()},
            {Part::Step1, str(Str::PinHelpStep1)},
            {Part::Name, text::ltrIsolate(QString::fromLatin1(kPinResetName))},
            {Part::Step2, str(Str::PinHelpStep2)},
            {Part::Removes, removes},
            {Part::Stick, str(stick)}};
}

QString PinHelpOverlay::textOf(Part part) const {
    for (const Line& l : lines())
        if (l.part == part) return l.text;
    return QString();
}

int PinHelpOverlay::lineCountOf(Part part) const {
    const kit::Look look(&host_.theme, size());
    for (const Placed& p : computeLayout().lines)
        if (p.line.part == part) return text::layoutText(p.line.text, kit::style(look, p.design, look.pal.textPrimary), p.rect.width()).lineCount();
    return 0;
}

PinHelpOverlay::Layout PinHelpOverlay::layoutFor(const QVector<Line>& lines, const Step& step) const {
    const kit::Look look(&host_.theme, size());
    Layout l;
    const int margin = look.px(theme::space::k6);
    const int pad = look.px(48 * step.spacing);
    const int cardW = std::min(width() - 2 * margin, look.px(step.cardW));
    const int inner = cardW - 2 * pad;
    int y = pad;
    for (const Line& line : lines) {
        double design = step.body;
        if (line.part == Part::Title) design = step.title;
        else if (line.part == Part::Name) design = step.name;
        else if (line.part == Part::Contact) design = std::min(kContactText, step.name);
        else if (line.part == Part::Stick) design = step.small;
        const int h = kit::blockHeight(line.text, partStyle(look, line.part, design, look.pal.textPrimary), inner);
        l.lines.push_back({line, QRect(pad, y, inner, h), design});
        y += h;
        if (line.part == Part::Contact || line.part == Part::Step2) y += pad / 2;
    }
    y += pad / 2;
    const int bh = look.px(110);
    const int bw = std::min(inner, look.px(480));
    l.back = QRect((cardW - bw) / 2, y, bw, bh);
    y += bh + pad;
    const QPoint o((width() - cardW) / 2, std::max(0, (height() - y) / 2));
    l.card = QRect(0, 0, cardW, y).translated(o);
    l.back.translate(o);
    for (Placed& p : l.lines) p.rect.translate(o);
    return l;
}

PinHelpOverlay::Layout PinHelpOverlay::computeLayout() const {
    // The whole card must be on the screen at every size and text size: a wider card first, then tighter spacing, then smaller text.
    static constexpr Step kSteps[] = {{1500, 1.0, 56, 40, 56, 32}, {1500, 1.0, 56, 40, 56, 30},  {1900, 0.75, 48, 38, 48, 30}, {2400, 0.5, 44, 36, 44, 28}, {2400, 0.25, 40, 32, 40, 26},
                                      {2400, 0.25, 36, 30, 36, 25}, {2400, 0.2, 32, 26, 32, 23},  {2400, 0.2, 28, 22, 28, 20}};
    const QVector<Line> now = lines();
    Layout l;
    for (const Step& step : kSteps) {
        l = layoutFor(now, step);
        if (l.card.height() <= height()) break;
    }
    return l;
}

void PinHelpOverlay::paintEvent(QPaintEvent*) {
    const kit::Look look(&host_.theme, size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.fillRect(rect(), look.pal.scrim);
    kit::drawCard(&p, look, l.card);
    for (const Placed& placed : l.lines) {
        QColor color = look.pal.textPrimary;
        Qt::Alignment align = Qt::AlignRight;
        switch (placed.line.part) {
            case Part::Title: case Part::Contact: align = Qt::AlignHCenter; break;
            case Part::Name: align = Qt::AlignHCenter; color = look.pal.accentBright; break;
            case Part::Stick: color = look.pal.textSecondary; break;
            case Part::Step1: case Part::Step2: case Part::Removes: break;
        }
        kit::drawBlock(&p, placed.rect, placed.line.text, partStyle(look, placed.line.part, placed.design, color, align));
    }
    kit::drawButton(&p, look, l.back, str(Str::Back), kit::ButtonKind::Primary, true);
}

bool PinHelpOverlay::handleKey(QKeyEvent* e) {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) emit closeRequested();
    return true;   // modal: a digit typed here reaches no pad
}

void PinHelpOverlay::mousePressEvent(QMouseEvent* e) {
    if (backButton().contains(e->pos())) emit closeRequested();
}

}  // namespace mithnah::settings
