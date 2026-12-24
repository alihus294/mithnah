#include "settings/time_set_dialog.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <utility>

#include "settings/strings_ar.h"
#include "shell/overlay_manager.h"
#include "shell/toast_host.h"
#include "text/arabic_digits.h"

namespace mithnah::settings {

namespace {
using Box = TimeSetForm::Box;
using Item = TimeSetFlow::Item;
using Step = TimeSetFlow::Step;
using Note = TimeSetFlow::Note;

constexpr int kRepeatFirstMs = 500;
constexpr int kRepeatMs = 120;
// The sizes of this dialog (design px at 1920x1080). A note is the shared 32; where that does not fit, 30 (1.0.5) before the title is given up.
constexpr double kNoteClose = theme::type::kSmall;
double noteSize(bool large) { return large ? kit::kNoteText : kNoteClose; }
text::TextStyle headStyle(const kit::Look& look, const QColor& c, bool large) {
    text::TextStyle st = kit::style(look, theme::type::kTitle, c, Qt::AlignHCenter);
    if (large) st.weight = text::kStrong;
    return st;
}
constexpr Str kNotes[] = {Str::TimeSetEmpty, Str::TimeSetNoDate, Str::TimeSetNoHour, Str::TimeSetBeforeBuild, Str::TimeSetVoid};
constexpr Str kCaptions[] = {Str::TimeSetDay, Str::TimeSetMonth, Str::TimeSetYear, Str::TimeSetHour, Str::TimeSetMinute};

QString noteText(Note note) {
    switch (note) {
        case Note::None: return QString();
        case Note::EmptyBox: return str(Str::TimeSetEmpty);
        case Note::NoSuchDate: return str(Str::TimeSetNoDate);
        case Note::NoSuchHour: return str(Str::TimeSetNoHour);
        case Note::BeforeBuild: return str(Str::TimeSetBeforeBuild);
        case Note::Void: return str(Str::TimeSetVoid);
    }
    return QString();
}

// 0-9 of the keyboard as it is, in any of the three scripts; -1: not a digit. (The character, not the key code: an Arabic layout may give its own digits.)
int digitOf(const QKeyEvent* e) {
    const QString t = e->text();
    if (t.size() != 1) return -1;
    const ushort u = t.at(0).unicode();
    if (u >= '0' && u <= '9') return u - '0';
    if (u >= 0x0660 && u <= 0x0669) return u - 0x0660;
    if (u >= 0x06F0 && u <= 0x06F9) return u - 0x06F0;   // a Persian or Urdu layout
    return -1;
}
}  // namespace

TimeSetDialog::TimeSetDialog(TimeSetForm form, TimeSetFlow::Port port, bool h24, theme::ThemeController* theme,
                             std::function<QString(const common::CivilDateTime&)> dateText, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(dialog_ids::kTimeSet), shell::level::kModal, parent),
      flow_(std::move(form), std::move(port)),
      h24_(h24),
      theme_(theme),
      dateText_(std::move(dateText)) {
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
    tick_.setInterval(1000);
    connect(&tick_, &QTimer::timeout, this, [this] { tick(); });
    connect(&repeat_, &QTimer::timeout, this, [this] {
        repeat_.setInterval(kRepeatMs);
        flow_.pressStep(repeatBox_, repeatUp_);
        sync();
    });
}

void TimeSetDialog::aboutToOpen() {
    unwatch();
    tick_.start();
    watched_ = window();
    if (!watched_ || watched_ == this) return;
    watched_->installEventFilter(this);
    // the second half of a press that closed something above must not answer here (735's rule, as in TimeConfirmPanel)
    if (auto* toasts = watched_->findChild<shell::ToastHost*>()) connect(toasts, &shell::ToastHost::dismissed, this, [this] { hold(); });
    if (auto* overlays = watched_->findChild<shell::OverlayManager*>())
        connect(overlays, &shell::OverlayManager::closed, this, [this](const QString& id) {
            if (id == overlayId()) return;
            if (id == QLatin1String(shell::ids::kSettings)) {   // it stood on the settings' PIN: it goes with them
                flow_.close();
                sync();
                return;
            }
            hold();
        });
}

void TimeSetDialog::unwatch() {
    if (watched_) {
        watched_->removeEventFilter(this);
        if (auto* toasts = watched_->findChild<shell::ToastHost*>()) disconnect(toasts, nullptr, this, nullptr);
        if (auto* overlays = watched_->findChild<shell::OverlayManager*>()) disconnect(overlays, nullptr, this, nullptr);
    }
    watched_.clear();
}

bool TimeSetDialog::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::WindowActivate && watched == watched_.data()) hold();
    return shell::Overlay::eventFilter(watched, event);
}

bool TimeSetDialog::requestClose() {
    over_ = true;
    flow_.close();
    return true;
}

void TimeSetDialog::aboutToClose() {
    over_ = true;
    flow_.close();
    tick_.stop();
    stopRepeat();
    unwatch();
}

void TimeSetDialog::hold() {
    stopRepeat();
    flow_.hold();
    update();
}

void TimeSetDialog::tick() {
    flow_.tick();
    sync();
}

void TimeSetDialog::stopRepeat() { repeat_.stop(); }

void TimeSetDialog::sync() {
    if (over_) return;
    if (const std::optional<common::Error> e = flow_.takeError()) {
        if (onError) onError(*e);
        if (over_) return;   // the card of the error took the screens away
    }
    update();
    if (flow_.step() != Step::Closed) return;
    over_ = true;
    const std::function<void()> saved = flow_.saved() ? onSaved : std::function<void()>();
    emit closeRequested();   // the manager lets go of it (deleteLater): only the copy above is used after this
    if (saved) saved();
}

// ---- keys ------------------------------------------------------------------------------------------------------------------------

bool TimeSetDialog::handleKey(QKeyEvent* e) {
    const int d = digitOf(e);
    if (d >= 0) {
        flow_.digit(d);
    } else {
        switch (e->key()) {
            case Qt::Key_Left:
            case Qt::Key_Tab: flow_.move(1); break;
            case Qt::Key_Right:
            case Qt::Key_Backtab: flow_.move(-1); break;
            case Qt::Key_Up: flow_.vertical(true); break;
            case Qt::Key_Down: flow_.vertical(false); break;
            case Qt::Key_Backspace:
            case Qt::Key_Delete: flow_.backspace(); break;
            case Qt::Key_Return:
            case Qt::Key_Enter:
            case Qt::Key_Space: flow_.enter(); break;
            default: return true;   // modal: nothing beneath hears a key
        }
    }
    sync();
    return true;
}

// ---- mouse -----------------------------------------------------------------------------------------------------------------------

void TimeSetDialog::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    stopRepeat();
    const Layout l = computeLayout();
    for (int i = 0; i < TimeSetForm::kBoxes; ++i) {
        const bool up = l.plus[i].contains(e->pos());
        if (!up && !l.minus[i].contains(e->pos())) continue;
        const Box box = static_cast<Box>(i);
        const bool repeats = !flow_.guarded() && (box == Box::Day || box == Box::Minute);
        flow_.pressStep(box, up);
        if (repeats) {
            repeatBox_ = box;
            repeatUp_ = up;
            repeat_.start(kRepeatFirstMs);
        }
        sync();
        return;
    }
    for (int i = 0; i < kItems; ++i) {
        if (!l.item[i].contains(e->pos())) continue;
        flow_.press(static_cast<Item>(i));
        sync();
        return;
    }
}

void TimeSetDialog::mouseMoveEvent(QMouseEvent* e) {
    if (!repeat_.isActive()) return;
    const Layout l = computeLayout();
    const int i = static_cast<int>(repeatBox_);
    if (!(repeatUp_ ? l.plus[i] : l.minus[i]).contains(e->pos())) stopRepeat();
}

void TimeSetDialog::mouseReleaseEvent(QMouseEvent*) { stopRepeat(); }
void TimeSetDialog::hideEvent(QHideEvent* e) {
    stopRepeat();
    shell::Overlay::hideEvent(e);
}
void TimeSetDialog::focusOutEvent(QFocusEvent* e) {
    stopRepeat();
    shell::Overlay::focusOutEvent(e);
}

// ---- layout and painting ---------------------------------------------------------------------------------------------------------

TimeSetDialog::Texts TimeSetDialog::texts() const {
    Texts t;
    t.title = str(Str::TimeSetTitle);
    if (flow_.step() == Step::Entry) t.note = noteText(flow_.note());
    if (flow_.step() != Step::Review || !flow_.entry()) return t;
    const time::WallEntry& e = *flow_.entry();   // what core holds, never the boxes
    t.date = dateText_(e.wall);
    const QString mm = QStringLiteral("%1").arg(e.wall.minute, 2, 10, QLatin1Char('0'));
    if (h24_) {
        t.time = text::ltrIsolate(text::toArabicIndic(QStringLiteral("%1:%2").arg(e.wall.hour, 2, 10, QLatin1Char('0')).arg(mm)));
    } else {
        const int h12 = e.wall.hour % 12 == 0 ? 12 : e.wall.hour % 12;
        t.time = text::ltrIsolate(text::toArabicIndic(QStringLiteral("%1:%2").arg(h12).arg(mm))) + QLatin1Char(' ') + str(e.wall.hour < 12 ? Str::TimeSetAm : Str::TimeSetPm);
    }
    t.question = str(Str::TimeQuestionSuspect);
    if (e.olderThanLastSeen) t.older = str(Str::TimeSetOlder);
    if (e.thisRunOnly) t.thisRun = str(Str::TimeSetThisRun);
    return t;
}

TimeSetDialog::Layout TimeSetDialog::computeLayout() const {
    const kit::Look look(theme_, window()->size());
    const Texts t = texts();
    const bool review = flow_.step() == Step::Review;
    const int pad = look.px(theme::space::k6);
    const int gap = look.px(theme::space::k4);
    const int target = std::max(48, look.px(84));   // no target under 48 px, whatever the window
    const int cardW = std::min(width() - 2 * pad, look.px(1500));
    const int inner = cardW - 2 * pad;
    const int buttonH = std::max(look.px(100), kit::linePitch(look, theme::type::kBody) + look.px(8));
    const int valueH = std::max(target, kit::linePitch(look, theme::type::kBody));
    auto blockH = [&](const QString& s, double design) { return kit::blockHeight(s, kit::style(look, design, look.pal.textPrimary, Qt::AlignHCenter), inner); };
    Layout l;
    // the notes shrink, and then the title goes, when the card would be taller than the window, as in the panel of a phone's time
    struct Form {
        bool title, large;
    };
    for (const Form form : {Form{true, true}, Form{true, false}, Form{false, true}, Form{false, false}}) {
        l = Layout();
        l.large = form.large;
        const double note = noteSize(form.large);
        int y = pad;
        auto place = [&](QRect* r, const QString& s, double design) {
            if (s.isEmpty()) return;
            const int h = blockH(s, design);
            *r = QRect(pad, y, inner, h);
            y += h;
        };
        auto head = [&](QRect* r, const QString& s) {
            if (s.isEmpty()) return;
            const int h = kit::blockHeight(s, headStyle(look, look.pal.textPrimary, form.large), inner);
            *r = QRect(pad, y, inner, h);
            y += h;
        };
        if (form.title) head(&l.title, t.title);
        if (review) {
            head(&l.date, t.date);
            head(&l.time, t.time);
            place(&l.question, t.question, theme::type::kBody);
            place(&l.older, t.older, note);
            place(&l.thisRun, t.thisRun, note);
        } else {
            const int col = (inner - 2 * gap) / 3;
            const int captionH = kit::linePitch(look, note);
            for (int i = 0; i < TimeSetForm::kBoxes; ++i) {
                const int x = pad + (2 - i % 3) * (col + gap);   // right to left
                const int top = y + (i / 3) * (captionH + valueH + gap);
                const QRect row(x, top + captionH, col, valueH);
                if (static_cast<Box>(i) == Box::Meridiem) {
                    if (h24_) continue;
                    const int half = (col - gap) / 2;
                    l.plus[i] = QRect(row.right() + 1 - half, row.top(), half, valueH);   // صباحاً at the right
                    l.minus[i] = QRect(row.left(), row.top(), half, valueH);
                    l.item[i] = row;
                    continue;
                }
                l.caption[i] = QRect(x, top, col, captionH);
                l.plus[i] = QRect(row.right() + 1 - target, row.top(), target, valueH);
                l.minus[i] = QRect(row.left(), row.top(), target, valueH);
                l.item[i] = row.adjusted(target + look.px(6), 0, -target - look.px(6), 0);
            }
            y += 2 * (captionH + valueH + gap);
            int noteH = 0;   // the room of the longest line is always kept, so that no button moves under the pointer when a line comes
            for (const Str s : kNotes) noteH = std::max(noteH, blockH(str(s), note));
            l.note = QRect(pad, y, inner, noteH);
            y += noteH;
        }
        y += gap;
        const int bw = (inner - pad) / 2;
        l.item[static_cast<int>(Item::Back)] = QRect(review ? pad + inner - bw : pad, y, bw, buttonH);   // the review: the safe answer at the right
        l.item[static_cast<int>(review ? Item::Yes : Item::Next)] = QRect(review ? pad : pad + inner - bw, y, bw, buttonH);
        y += buttonH + pad;
        l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
        if (y <= height()) break;
    }
    const QPoint o = l.card.topLeft();
    for (QRect* r : {&l.title, &l.date, &l.time, &l.question, &l.older, &l.thisRun, &l.note})
        if (!r->isNull()) r->translate(o);
    for (int i = 0; i < TimeSetForm::kBoxes; ++i)
        for (QRect* r : {&l.caption[i], &l.plus[i], &l.minus[i]})
            if (!r->isNull()) r->translate(o);
    for (QRect& r : l.item)
        if (!r.isNull()) r.translate(o);
    return l;
}

double TimeSetDialog::noteDesignPx() const { return noteSize(computeLayout().large); }

void TimeSetDialog::paintEvent(QPaintEvent*) {
    const kit::Look look(theme_, window()->size());
    const Layout l = computeLayout();
    const Texts t = texts();
    QPainter p(this);
    p.fillRect(rect(), look.pal.scrim);
    kit::drawCard(&p, look, l.card);
    auto block = [&](const QRect& r, const QString& s, double design, const QColor& c) {
        if (!r.isNull() && !s.isEmpty()) kit::drawBlock(&p, r, s, kit::style(look, design, c, Qt::AlignHCenter));
    };
    auto button = [&](Item item, Str label, kit::ButtonKind kind) {
        const QRect r = l.item[static_cast<int>(item)];
        if (!r.isNull()) kit::drawButton(&p, look, r, str(label), kind, flow_.focus() == item);
    };
    auto head = [&](const QRect& r, const QString& s, const QColor& c) {
        if (!r.isNull() && !s.isEmpty()) kit::drawBlock(&p, r, s, headStyle(look, c, l.large));
    };
    const double note = noteSize(l.large);
    head(l.title, t.title, look.pal.textPrimary);
    head(l.date, t.date, look.pal.accentBrightText);
    head(l.time, t.time, look.pal.accentBrightText);
    block(l.question, t.question, theme::type::kBody, look.pal.textPrimary);
    block(l.older, t.older, note, look.pal.accentBrightText);
    block(l.thisRun, t.thisRun, note, look.pal.textSecondary);
    block(l.note, t.note, note, look.pal.accentBrightText);
    if (flow_.step() == Step::Entry) {
        for (int i = 0; i < TimeSetForm::kBoxes; ++i) {
            const Box box = static_cast<Box>(i);
            const QRect r = l.item[i];
            if (r.isNull()) continue;
            const bool focused = flow_.focus() == static_cast<Item>(i);
            const std::optional<int> v = flow_.form().value(box);
            if (box == Box::Meridiem) {
                const int chosen = v.value_or(-1);
                kit::drawButton(&p, look, l.plus[i], str(Str::TimeSetAm), chosen == TimeSetForm::kAm ? kit::ButtonKind::Primary : kit::ButtonKind::Normal, focused);
                kit::drawButton(&p, look, l.minus[i], str(Str::TimeSetPm), chosen == TimeSetForm::kPm ? kit::ButtonKind::Primary : kit::ButtonKind::Normal, focused);
                continue;
            }
            kit::drawLine(&p, l.caption[i], str(kCaptions[i]), kit::style(look, note, look.pal.textSecondary, Qt::AlignHCenter));
            const std::string typed = flow_.form().typed(box);
            const QString shown = !typed.empty() ? QString::fromStdString(typed) : v ? QString::number(*v) : QString();
            kit::drawButton(&p, look, r, text::toArabicIndic(shown), kit::ButtonKind::Normal, focused);
            for (const bool up : {true, false}) {
                const QRect b = up ? l.plus[i] : l.minus[i];
                kit::drawButton(&p, look, b, QString(), kit::ButtonKind::Normal, false);
                const int arm = b.width() / 5;   // the signs are drawn, not written: the font has no minus sign to rely on
                const int thick = std::max(3, look.px(6));
                p.fillRect(QRect(b.center().x() - arm, b.center().y() - thick / 2, 2 * arm + 1, thick), look.pal.textPrimary);
                if (up) p.fillRect(QRect(b.center().x() - thick / 2, b.center().y() - arm, thick, 2 * arm + 1), look.pal.textPrimary);
            }
        }
    }
    button(Item::Next, Str::Next, kit::ButtonKind::Primary);
    button(Item::Yes, Str::TimeYes, kit::ButtonKind::Primary);
    button(Item::Back, Str::Back, kit::ButtonKind::Normal);
    p.end();
    flow_.painted();
}

}  // namespace mithnah::settings
