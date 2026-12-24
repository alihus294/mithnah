#include "settings/time_confirm.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

#include "settings/kit.h"
#include "settings/strings_ar.h"
#include "shell/overlay_manager.h"
#include "shell/toast_host.h"

namespace mithnah::settings {

namespace {
// Key help of this panel only (shown by help while the panel is open); the settings string table has no row for it.
const QString& moveHint() {
    static const QString s = QString::fromUtf8("التنقل بين «نعم» و«لا»");
    return s;
}

std::int64_t guardNowMs() { return guard::nowMs(); }
}  // namespace

void TimeConfirmPanel::setGuardClock(std::function<std::int64_t()> clock) { guard::setClock(std::move(clock)); }

bool TimeConfirmPanel::applyGuarded() const {
    const std::int64_t now = guardNowMs();
    return now - shownAtMs_ < kClickGuardMs || (refusedAtMs_ >= 0 && now - refusedAtMs_ < kClickGuardMs);
}
bool TimeConfirmPanel::declineGuarded() const { return (replaced_ || woken_) && guardNowMs() - shownAtMs_ < kClickGuardMs; }

void TimeConfirmPanel::aboutToOpen() {
    unwatch();
    watched_ = window();
    if (!watched_ || watched_ == this) return;
    watched_->installEventFilter(this);
    // A toast or another card that closes under a press leaves its second press to this panel when it lies over a button (T1, 735's rule): both answers wait.
    if (auto* toasts = watched_->findChild<shell::ToastHost*>()) connect(toasts, &shell::ToastHost::dismissed, this, [this] { hold(); });
    if (auto* overlays = watched_->findChild<shell::OverlayManager*>())
        connect(overlays, &shell::OverlayManager::closed, this, [this](const QString& id) {
            if (id != overlayId()) hold();
        });
}

void TimeConfirmPanel::hold() {
    woken_ = true;
    shownAtMs_ = guardNowMs();
}

void TimeConfirmPanel::aboutToClose() { unwatch(); }

TimeConfirmPanel::~TimeConfirmPanel() { unwatch(); }

void TimeConfirmPanel::unwatch() {
    if (watched_) {
        watched_->removeEventFilter(this);
        // the toast host and the overlay manager are children of that window: this panel's connections to them end here
        if (auto* toasts = watched_->findChild<shell::ToastHost*>()) disconnect(toasts, nullptr, this, nullptr);
        if (auto* overlays = watched_->findChild<shell::OverlayManager*>()) disconnect(overlays, nullptr, this, nullptr);
    }
    watched_.clear();
}

// The operator comes back from Windows' own dialog (or any other window) and the first click only wakes this one: it answers nothing, «لا» included.
bool TimeConfirmPanel::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::WindowActivate && watched == watched_.data()) hold();
    return shell::Overlay::eventFilter(watched, event);
}
QRect TimeConfirmPanel::applyButtonRect() const {
    const Layout l = computeLayout();
    return l.apply.translated(l.card.topLeft());
}
QRect TimeConfirmPanel::declineButtonRect() const {
    const Layout l = computeLayout();
    return l.decline.translated(l.card.topLeft());
}

TimeConfirmPanel::TimeConfirmPanel(TimeProposalBackend* backend, theme::ThemeController* theme,
                                   std::function<QString(const common::CivilDateTime&)> format, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(dialog_ids::kTimeConfirm), shell::level::kCritical - 1, parent),
      backend_(backend),
      theme_(theme),
      format_(std::move(format)) {
    shownAtMs_ = guardNowMs();
    if (backend_) {
        if (const auto cur = backend_->current()) info_ = *cur;
        updateDifference(true);
        connect(backend_, &TimeProposalBackend::changed, this, [this] { refresh(); });
        // The times run on (the phone's time as it is now, the wall's as it is now) and the seconds left count down: one read a second (F10, D15).
        tick_.setInterval(1000);
        connect(&tick_, &QTimer::timeout, this, [this] { refresh(); });
        tick_.start();
    }
    // ruling 166: the keys answer the FOCUSED button, which is «لا» when the panel opens, so Enter / Space on a fresh panel never apply
    keys_.add({Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Tab, Qt::Key_Backtab}, QStringLiteral("move"), moveHint());
    keys_.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("answer"), str(Str::KeyActivate));
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
}

void TimeConfirmPanel::gone() {
    answered_ = true;  // gone or replaced: nothing left to decline
    tick_.stop();
    emit closeRequested();
}

void TimeConfirmPanel::refresh() {
    if (answered_ || declining_) return;
    // (two returns, not a conditional expression: GCC 8 takes a conditional that makes an optional for a use of an uninitialised value)
    const std::optional<TimeProposalInfo> cur = [this]() -> std::optional<TimeProposalInfo> {
        if (backend_) return backend_->current();
        return std::nullopt;
    }();
    if (!cur) {
        // UX-D15: the proposal ended without an answer from the wall: say so before the panel goes (one tick of the timer plus slack is what «about to run out» means)
        const bool expired = info_.expiresInMs <= 2500;
        if (onLapsed) onLapsed(info_.ackOnly, expired);   // before the panel closes: the owner may delete it as it goes
        gone();
        return;
    }
    const bool replaced = cur->id != info_.id;
    const QRect oldCard = computeLayout().card;   // the card as it was drawn: a card that shrinks must not leave its edge behind
    info_ = *cur;
    updateDifference(replaced);
    if (replaced) {
        // A newer proposal took the place of the one this panel shows (the server keeps one): the panel takes it over, back on the safe answer, and
        // is not closed (closing it here let the first panel's closing hide the second proposal, which was then never seen).
        applyFocused_ = false;
        shownAtMs_ = guardNowMs();   // the new content counts from when it is on screen
        replaced_ = true;
        update();
    } else {
        update(oldCard.united(computeLayout().card));   // the card only, old and new: the scrim behind it does not change
    }
}

void TimeConfirmPanel::updateDifference(bool force) {
    // From the two times on screen, not from the offset at arrival: they run on and a Windows clock set meanwhile changes the real distance.
    // The phone's time minus the wall's: a phone ahead of the wall means the wall is behind.
    auto secondsOf = [](const common::CivilDateTime& c) { return common::daysFromCivil(c.date) * 86400 + c.hour * 3600 + c.minute * 60 + c.second; };
    const std::int64_t now = (secondsOf(info_.proposedWall) - secondsOf(info_.currentWall)) * 1000;
    const std::int64_t moved = now > differenceMs_ ? now - differenceMs_ : differenceMs_ - now;
    if (force || moved > kDifferenceJitterMs) differenceMs_ = now;
}

TimeConfirmPanel::Texts TimeConfirmPanel::texts() const {
    Texts t;
    t.title = str(info_.ackOnly ? Str::TimeAckTitle : Str::TimeTitle);
    t.body = str(info_.ackOnly ? Str::TimeAckText : Str::TimeText).arg(info_.deviceName);
    t.now = str(Str::TimeNow) + QStringLiteral(": ") + format_(info_.currentWall);
    if (!info_.ackOnly) {
        t.proposed = str(Str::TimeProposed) + QStringLiteral(": ") + format_(info_.proposedWall);
        if (differenceMs_ != 0)
            t.difference = str(differenceMs_ > 0 ? Str::TimeDiffBehind : Str::TimeDiffAhead).arg(durationText(differenceMs_ < 0 ? -differenceMs_ : differenceMs_));
    }
    const std::int64_t seconds = (std::max<std::int64_t>(0, info_.expiresInMs) + 999) / 1000;
    t.left = seconds > 0 ? str(Str::TimeLeft).arg(countedUnit(Unit::Second, seconds)) : str(Str::TimeLeftNow);
    return t;
}

common::Status TimeConfirmPanel::apply() {
    if (answered_ || !backend_) return common::Status::failure("time.no_pending_proposal", "panel without proposal");
    if (applyGuarded()) {   // not an answer: nothing is shown or closed
        refusedAtMs_ = guardNowMs();   // and the second press of the same double click is none either (ruling 890)
        return common::Status::failure("time.too_soon", "answer within the click guard");
    }
    answered_ = true;
    const common::Status s = backend_->confirm(info_.id);
    // The proposal is over when it was applied or when core says it is gone (expired, replaced, nothing pending: ruling 597). A failed save leaves it
    // pending ("the proposal stays pending"), so the panel stays too, on «لا», and the operator may try again or decline.
    const std::string code = s.ok() ? std::string() : s.error().code;
    const bool over = s.ok() || code == "time.proposal_expired" || code == "time.proposal_mismatch" || code == "time.no_pending_proposal";
    if (!over) {
        answered_ = false;
        applyFocused_ = false;
    }
    if (onApplied) onApplied(s);
    if (over) emit closeRequested();
    else update();
    return s;
}

void TimeConfirmPanel::decline() {
    declining_ = true;   // the wall's own answer: a tick that comes before the panel is gone must not report a lapse (UX-D15); requestClose() still tells the backend
    tick_.stop();
    emit closeRequested();
}

bool TimeConfirmPanel::onAction(const QString& action) {
    if (action == QLatin1String("move")) {
        applyFocused_ = !applyFocused_;
        update();
    } else if (action == QLatin1String("answer")) {
        if (applyFocused_) apply();
        else if (!declineGuarded()) decline();
    }
    return true;  // modal: swallow everything else
}

bool TimeConfirmPanel::requestClose() {
    if (!answered_ && backend_) {
        answered_ = true;
        const auto cur = backend_->current();
        if (cur && cur->id == info_.id) backend_->decline(info_.id);
    }
    return true;
}

namespace {
// The sizes of this panel (design px at 1920x1080): the small lines are the shared 32; where that does not fit, 30 (1.0.5) before the title is given up.
double smallSize(bool large) { return large ? kit::kNoteText : theme::type::kSmall; }
text::TextStyle headStyle(const kit::Look& look) { return kit::titleStyle(look, theme::type::kTitle, look.pal.textPrimary); }
}  // namespace

TimeConfirmPanel::Layout TimeConfirmPanel::computeLayout() const {
    const kit::Look look(theme_, window()->size());
    Layout l;
    const int pad = look.px(theme::space::k6);
    const int cardW = std::min(width() - 2 * pad, look.px(1200));
    const int inner = cardW - 2 * pad;
    const Texts t = texts();
    const int bh = look.px(110);
    const int bw = (inner - pad) / 2;
    // The passes: the small lines shrink, and then the title goes, when the card would be taller than the window (the body says what this is; the buttons and
    // the seconds left must stay on screen at every text size).
    struct Form {
        bool title, large;
    };
    for (const Form form : {Form{true, true}, Form{true, false}, Form{false, true}, Form{false, false}}) {
        int y = pad;
        l = Layout();
        l.large = form.large;
        auto place = [&](QRect* r, const QString& s, double design) {
            if (s.isEmpty()) return;
            const int h = kit::blockHeight(s, kit::style(look, design, look.pal.textPrimary, Qt::AlignHCenter), inner);
            *r = QRect(pad, y, inner, h);
            y += h;
        };
        if (form.title && !t.title.isEmpty()) {
            const int h = kit::blockHeight(t.title, headStyle(look), inner);
            l.title = QRect(pad, y, inner, h);
            y += h;
        }
        place(&l.body, t.body, theme::type::kBody);
        y += pad / 2;
        place(&l.now, t.now, theme::type::kBody);
        place(&l.proposed, t.proposed, theme::type::kBody);
        place(&l.difference, t.difference, smallSize(form.large));
        place(&l.left, t.left, smallSize(form.large));
        y += pad;
        l.decline = QRect(pad + inner - bw, y, bw, bh);  // RTL: the safe answer (no) at the right
        l.apply = QRect(pad, y, bw, bh);
        y += bh + pad;
        l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
        noTitle_ = !form.title;
        if (y <= height()) break;
    }
    return l;
}

void TimeConfirmPanel::paintEvent(QPaintEvent*) {
    const kit::Look look(theme_, window()->size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.fillRect(rect(), look.pal.scrim);
    kit::drawCard(&p, look, l.card);
    const QPoint o = l.card.topLeft();
    auto st = [&](double d, const QColor& c) { return kit::style(look, d, c, Qt::AlignHCenter); };
    const Texts t = texts();
    if (!l.title.isEmpty()) kit::drawBlock(&p, l.title.translated(o), t.title, headStyle(look));
    kit::drawBlock(&p, l.body.translated(o), t.body, st(theme::type::kBody, look.pal.textSecondary));
    kit::drawBlock(&p, l.now.translated(o), t.now, st(theme::type::kBody, look.pal.textPrimary));
    if (!l.proposed.isEmpty()) kit::drawBlock(&p, l.proposed.translated(o), t.proposed, st(theme::type::kBody, look.pal.accentBright));
    if (!l.difference.isEmpty()) kit::drawBlock(&p, l.difference.translated(o), t.difference, st(smallSize(l.large), look.pal.textSecondary));
    kit::drawBlock(&p, l.left.translated(o), t.left, st(smallSize(l.large), look.pal.textMuted));
    kit::drawButton(&p, look, l.decline.translated(o), str(Str::TimeDecline), kit::ButtonKind::Normal, !applyFocused_);
    kit::drawButton(&p, look, l.apply.translated(o), str(info_.ackOnly ? Str::TimeAckApply : Str::TimeApply), kit::ButtonKind::Primary, applyFocused_);
}

void TimeConfirmPanel::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    const QPoint pt = e->pos() - l.card.topLeft();
    if (l.decline.contains(pt)) {
        if (!declineGuarded()) decline();
    } else if (l.apply.contains(pt)) {
        apply();
    }
}

}  // namespace mithnah::settings
