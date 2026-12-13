#include "settings/time_confirm.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

#include "settings/kit.h"
#include "settings/strings_ar.h"

namespace mithnah::settings {

namespace {
// Key help of this panel only (shown by help while the panel is open); the settings string table has no row for it.
const QString& moveHint() {
    static const QString s = QString::fromUtf8("التنقل بين «نعم» و«لا»");
    return s;
}
}  // namespace

TimeConfirmPanel::TimeConfirmPanel(TimeProposalBackend* backend, theme::ThemeController* theme,
                                   std::function<QString(const common::CivilDateTime&)> format, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(dialog_ids::kTimeConfirm), shell::level::kCritical - 1, parent),
      backend_(backend),
      theme_(theme),
      format_(std::move(format)) {
    if (backend_) {
        if (const auto cur = backend_->current()) info_ = *cur;
        connect(backend_, &TimeProposalBackend::changed, this, [this] {
            const auto cur = backend_ ? backend_->current() : std::nullopt;
            if (!cur || cur->id != info_.id) {
                answered_ = true;  // gone or replaced: nothing left to decline
                emit closeRequested();
            }
        });
    }
    // ruling 166: the keys answer the FOCUSED button, which is «لا» when the panel opens, so Enter / Space on a fresh panel never apply
    keys_.add({Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down, Qt::Key_Tab, Qt::Key_Backtab}, QStringLiteral("move"), moveHint());
    keys_.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("answer"), str(Str::KeyActivate));
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
}

common::Status TimeConfirmPanel::apply() {
    if (answered_ || !backend_) return common::Status::failure("time.no_pending_proposal", "panel without proposal");
    answered_ = true;
    const common::Status s = backend_->confirm(info_.id);
    if (onApplied) onApplied(s);
    emit closeRequested();
    return s;
}

void TimeConfirmPanel::decline() { emit closeRequested(); }

bool TimeConfirmPanel::onAction(const QString& action) {
    if (action == QLatin1String("move")) {
        applyFocused_ = !applyFocused_;
        update();
    } else if (action == QLatin1String("answer")) {
        if (applyFocused_) apply();
        else decline();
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

TimeConfirmPanel::Layout TimeConfirmPanel::computeLayout() const {
    const kit::Look look(theme_, window()->size());
    Layout l;
    const int pad = look.px(theme::space::k6);
    const int cardW = std::min(width() - 2 * pad, look.px(1200));
    const int inner = cardW - 2 * pad;
    int y = pad;
    auto place = [&](QRect* r, const QString& s, double design) {
        const int h = kit::blockHeight(s, kit::style(look, design, look.pal.textPrimary, Qt::AlignHCenter), inner);
        *r = QRect(pad, y, inner, h);
        y += h;
    };
    place(&l.title, str(Str::TimeTitle), theme::type::kTitle);
    place(&l.body, str(Str::TimeText).arg(info_.deviceName), theme::type::kBody);
    y += pad / 2;
    place(&l.now, str(Str::TimeNow) + QStringLiteral(": ") + format_(info_.currentWall), theme::type::kBody);
    place(&l.proposed, str(Str::TimeProposed) + QStringLiteral(": ") + format_(info_.proposedWall), theme::type::kBody);
    y += pad;
    const int bh = look.px(110);
    const int bw = (inner - pad) / 2;
    l.decline = QRect(pad + inner - bw, y, bw, bh);  // RTL: the safe answer (no) at the right
    l.apply = QRect(pad, y, bw, bh);
    y += bh + pad;
    l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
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
    kit::drawBlock(&p, l.title.translated(o), str(Str::TimeTitle), st(theme::type::kTitle, look.pal.textPrimary));
    kit::drawBlock(&p, l.body.translated(o), str(Str::TimeText).arg(info_.deviceName), st(theme::type::kBody, look.pal.textSecondary));
    kit::drawBlock(&p, l.now.translated(o), str(Str::TimeNow) + QStringLiteral(": ") + format_(info_.currentWall), st(theme::type::kBody, look.pal.textPrimary));
    kit::drawBlock(&p, l.proposed.translated(o), str(Str::TimeProposed) + QStringLiteral(": ") + format_(info_.proposedWall), st(theme::type::kBody, look.pal.accentBright));
    kit::drawButton(&p, look, l.decline.translated(o), str(Str::TimeDecline), kit::ButtonKind::Normal, !applyFocused_);
    kit::drawButton(&p, look, l.apply.translated(o), str(Str::TimeApply), kit::ButtonKind::Primary, applyFocused_);
}

void TimeConfirmPanel::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    const QPoint pt = e->pos() - l.card.topLeft();
    if (l.decline.contains(pt)) decline();
    else if (l.apply.contains(pt)) apply();
}

}  // namespace mithnah::settings
