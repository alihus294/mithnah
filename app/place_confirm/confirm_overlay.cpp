#include "place_confirm/confirm_overlay.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

#include "place_confirm/strings_ar.h"
#include "settings/click_guard.h"
#include "theme/tokens.h"

namespace mithnah::place_confirm {

namespace kit = mithnah::settings::kit;
namespace guard = mithnah::settings::guard;

ConfirmOverlay::ConfirmOverlay(shell::FeatureHost& host, const Card& card, DefaultFocus focus, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(ids::kPlaceConfirm), shell::level::kModal, parent), host_(host), card_(card) {
    setFocusPolicy(Qt::StrongFocus);
    button_ = focus == DefaultFocus::Yes ? 0 : 1;
    shownAtMs_ = guard::nowMs();
    keys_.add({Qt::Key_Left, Qt::Key_Right}, QStringLiteral("switch"), str(Str::KeySwitch));
    keys_.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("activate"), str(Str::KeyChoose));
    connect(&host_.theme, &theme::ThemeController::changed, this, [this] { update(); });
}

void ConfirmOverlay::setCard(const Card& card, DefaultFocus focus) {
    card_ = card;
    button_ = focus == DefaultFocus::Yes ? 0 : 1;
    decided_ = false;
    shownAtMs_ = guard::nowMs();
    update();
}

void ConfirmOverlay::accept() {
    if (decided_) return;
    decided_ = true;
    emit accepted();
    emit closeRequested();
}

void ConfirmOverlay::decline() {
    if (decided_) return;
    decided_ = true;
    emit declined();
    emit closeRequested();
}

void ConfirmOverlay::activate() {
    if (button_ == 0) accept();
    else decline();
}

bool ConfirmOverlay::onAction(const QString& a) {
    if (a == QLatin1String("switch")) {
        button_ = 1 - button_;
        update();
    } else if (a == QLatin1String("activate")) {
        activate();
    } else {
        return false;
    }
    return true;
}

bool ConfirmOverlay::requestClose() {
    if (!decided_) decline();   // Esc answers «لا»
    return true;
}

// The same geometry as the Confirm stage of the location screen (a test holds the two to the same pixels).
ConfirmOverlay::Layout ConfirmOverlay::computeLayout() const {
    const kit::Look look(&host_.theme, window()->size());
    Layout l;
    const int margin = look.px(theme::space::k6);
    const int W = std::min(width() - 2 * margin, look.px(1500));
    const int x0 = (width() - W) / 2;
    int y = margin;
    const int th = kit::blockHeight(str(Str::Title), kit::titleStyle(look, theme::type::kTitle, look.pal.textPrimary), W);
    l.title = QRect(x0, y, W, th);
    y += th;
    y += kit::blockHeight(QString(), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter), W) + look.px(theme::space::k3);
    const int btnH = kit::linePitch(look, theme::type::kBody) + look.px(26);
    const int btnW = (W - look.px(theme::space::k4)) / 2;
    const int gap = look.px(theme::space::k4);
    const int bottom = height() - margin;
    l.buttons[0] = QRect(x0 + W - btnW, bottom - btnH, btnW, btnH);  // right: «نعم»
    l.buttons[1] = QRect(x0, bottom - btnH, btnW, btnH);
    const int contentBottom = bottom - btnH - gap;
    l.card = QRect(x0, y, W, std::max(0, contentBottom - y));
    return l;
}

CardLayout ConfirmOverlay::cardLayout() const {
    const kit::Look look(&host_.theme, window()->size());
    return layoutCard(look, computeLayout().card, card_);
}

QRect ConfirmOverlay::buttonRect(int i) const { return computeLayout().buttons[i]; }

void ConfirmOverlay::paintEvent(QPaintEvent*) {
    const kit::Look look(&host_.theme, window()->size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.fillRect(rect(), look.pal.bgBase);
    p.setRenderHint(QPainter::Antialiasing);
    kit::drawBlock(&p, l.title, str(Str::Title), kit::titleStyle(look, theme::type::kTitle, look.pal.textPrimary));
    paintCard(&p, look, l.card, card_);
    for (int i = 0; i < 2; ++i)
        kit::drawButton(&p, look, l.buttons[i], str(i == 0 ? Str::Yes : Str::No), i == 0 ? kit::ButtonKind::Primary : kit::ButtonKind::Normal, button_ == i, true,
                        theme::type::kBody);
}

void ConfirmOverlay::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    for (int i = 0; i < 2; ++i) {
        if (!l.buttons[i].contains(e->pos())) continue;
        if (i == 0 && guard::nowMs() - shownAtMs_ < kClickGuardMs) {   // too soon after the card appeared: not an answer to this card
            shownAtMs_ = guard::nowMs();   // nor is the second press of the same double click (ruling 890)
            return;
        }
        button_ = i;
        activate();
        return;
    }
}

void ConfirmOverlay::showEvent(QShowEvent*) {
    shownAtMs_ = guard::nowMs();   // the guard counts from the moment the card is on screen
    setFocus(Qt::OtherFocusReason);
}

}  // namespace mithnah::place_confirm
