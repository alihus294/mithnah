#include "integration/usb_prompt.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <utility>

#include "integration/strings_ar.h"
#include "shell/key_map.h"
#include "shell/paint_util.h"
#include "text/arabic_digits.h"

namespace mithnah::integration {

namespace {

QString keyName(int key) {
    shell::KeyBinding b;
    b.key = key;
    return shell::KeyMap::keyNameAr(b);   // «زر الإدخال (Enter)», «زر الخروج (Esc)»: the names of the help screen (rulings 154, 208)
}

}  // namespace

UsbPrompt::UsbPrompt(theme::ThemeController* theme, QString title, QString body, Focus opensOn, QWidget* parent)
    : Overlay(QString::fromLatin1(kId), shell::level::kCritical, parent), theme_(theme), title_(std::move(title)), body_(std::move(body)), opensOn_(opensOn), focus_(opensOn) {
    setMouseTracking(true);   // a mouse movement over the card is input for the idle time too (the manager's application filter sees it)
    steady_.start();
    shownAtMs_ = nowMs();
    qApp->installEventFilter(this);   // removed with this object
}

void UsbPrompt::setGuardClock(std::function<qint64()> nowMs) {
    clock_ = std::move(nowMs);
    shownAtMs_ = this->nowMs();
}

QString UsbPrompt::closingNotice() const { return strings::usbClosesBy(static_cast<int>(kCloseAfterMs / 60000)); }

QString UsbPrompt::noKeys() const { return keyName(Qt::Key_Escape); }   // true with either focus

void UsbPrompt::answerYes() {
    if (answered_) return;
    answered_ = true;
    emit answered(true);
    emit closeRequested();
}

void UsbPrompt::answerNo() {
    if (answered_) return;
    emit closeRequested();   // the manager closes it through requestClose(), which answers "no" (the same path as Esc and the idle close)
}

bool UsbPrompt::handleKey(QKeyEvent* e) {
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        // ruling 435: a fresh press after the guard arms the answer; its release gives it. Auto-repeat (a key held from before) never comes here:
        // the key router keeps it (ruling 701).
        if (nowMs() - shownAtMs_ >= kClickGuardMs) enterDown_ = true;
        return true;
    }
    if (opensOn_ == Focus::No) {   // ruling 763; «نعم» is drawn at the right, so the right arrow goes to it and the left one to «لا»
        Focus to = focus_;
        switch (e->key()) {
            case Qt::Key_Right: to = Focus::Yes; break;
            case Qt::Key_Left: to = Focus::No; break;
            case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_Tab: case Qt::Key_Backtab: to = focus_ == Focus::Yes ? Focus::No : Focus::Yes; break;
            default: break;
        }
        // As with Enter, only a fresh press after the guard counts: a key meant for the screen before this one, or held since then, does not bring
        // the focus to «نعم».
        if (to != focus_ && !e->isAutoRepeat() && nowMs() - shownAtMs_ >= kClickGuardMs) {
            focus_ = to;
            enterDown_ = false;   // an Enter pressed on one button does not answer the other
            update();
        }
    }
    return true;   // every other key stays here (Esc goes through requestClose); the manager counts it as input all the same
}

bool UsbPrompt::eventFilter(QObject*, QEvent* event) {
    if (event->type() != QEvent::KeyRelease || !enterDown_) return false;
    auto* k = static_cast<QKeyEvent*>(event);
    // a held key also sends auto-repeated releases, which the router does not see: only the real one, when the key is let go, answers
    if ((k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && !k->isAutoRepeat()) {
        enterDown_ = false;
        if (focus_ == Focus::Yes) answerYes();
        else answerNo();
    }
    return false;
}

// Esc, the «لا» button and the idle close (rulings 373, 374) all come here: "no", exactly once.
bool UsbPrompt::requestClose() {
    if (!answered_) {
        answered_ = true;
        emit answered(false);
    }
    return true;
}

void UsbPrompt::showEvent(QShowEvent*) { shownAtMs_ = nowMs(); }

void UsbPrompt::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    if (l.no.contains(e->pos())) {
        answerNo();
    } else if (l.yes.contains(e->pos())) {
        if (nowMs() - shownAtMs_ < kClickGuardMs) return;   // too soon after the card appeared: not an answer to this card
        answerYes();
    }
}

UsbPrompt::Layout UsbPrompt::computeLayout() const {
    // The design width first; when the card would not fit the window (a 720p screen with the largest text), a wider card wraps fewer lines,
    // then the whole window's width with tighter spacing. The buttons and the key names under them must always be on the screen.
    Layout l;
    for (const auto& step : {std::make_pair(1300, 1.0), std::make_pair(1800, 1.0), std::make_pair(2400, 0.5), std::make_pair(2400, 0.25)}) {
        l = layoutFor(step.first, step.second);
        if (l.card.height() <= height()) break;
    }
    return l;
}

UsbPrompt::Layout UsbPrompt::layoutFor(int cardDesignW, double spacing) const {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    Layout l;
    const int margin = static_cast<int>(m.px(theme::space::k6));
    const int pad = static_cast<int>(m.px(theme::space::k6) * spacing);
    const int cardW = std::min(width() - 2 * margin, static_cast<int>(m.px(cardDesignW)));
    const int inner = cardW - 2 * pad;
    auto st = [&](double design, QColor c) {
        text::TextStyle s = text::uiStyle(static_cast<int>(m.textPx(design)), c);
        s.align = Qt::AlignHCenter;
        return s;
    };
    int y = pad;
    auto place = [&](QRect* r, const QString& s, double design, QColor c, int after) {
        const int h = static_cast<int>(shell::measureTextBlock(s, st(design, c), inner));
        *r = QRect(pad, y, inner, h);
        y += h + after;
    };
    text::TextStyle head = st(theme::type::kTitle, pal.textPrimary);
    head.weight = text::kStrong;
    l.title = QRect(pad, y, inner, static_cast<int>(shell::measureTextBlock(title_, head, inner)));
    y += l.title.height() + pad;
    place(&l.body, body_, theme::type::kBody, pal.textSecondary, pad / 2);
    place(&l.notice, closingNotice(), theme::type::kBody, pal.textSecondary, pad);   // ruling 434: body size, not muted
    const int bh = static_cast<int>(m.px(110));
    const int bw = (inner - pad) / 2;
    // right to left: «نعم» first, at the right (as the place confirmation)
    l.yes = QRect(pad + inner - bw, y, bw, bh);
    l.no = QRect(pad, y, bw, bh);
    y += bh + pad / 4;
    const text::TextStyle keyStyle = st(theme::type::kSmall, pal.textSecondary);
    l.yesKeys = keyName(Qt::Key_Return);
    double keysHeight = std::max(shell::measureTextBlock(l.yesKeys, keyStyle, bw), shell::measureTextBlock(noKeys(), keyStyle, bw));
    if (opensOn_ == Focus::No) {
        // ruling 763: the keys that reach «نعم» from «لا»; where they would take a second line, the shorter form. The card keeps its height
        // when the focus moves.
        QString reach = strings::usbArrowThen(keyName(Qt::Key_Right), l.yesKeys);
        if (text::layoutText(reach, keyStyle, bw).lineCount() > 1) {
            shell::KeyBinding enter;
            enter.key = Qt::Key_Enter;
            reach = strings::usbArrowThen(keyName(Qt::Key_Right), text::ltrIsolate(shell::KeyMap::keyName(enter)));
        }
        keysHeight = std::max(keysHeight, shell::measureTextBlock(reach, keyStyle, bw));
        if (focus_ == Focus::No) l.yesKeys = reach;
    }
    const int kh = static_cast<int>(keysHeight);
    l.yesKey = QRect(l.yes.left(), y, bw, kh);
    l.noKey = QRect(l.no.left(), y, bw, kh);
    y += kh + pad;
    const QPoint o((width() - cardW) / 2, std::max(0, (height() - y) / 2));
    l.card = QRect(0, 0, cardW, y).translated(o);
    for (QRect* r : {&l.title, &l.body, &l.notice, &l.yes, &l.no, &l.yesKey, &l.noKey}) r->translate(o);
    return l;
}

void UsbPrompt::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.scrim);
    p.setBrush(pal.bgRaised);
    p.setPen(QPen(pal.hairlineBright, 2));
    p.drawRoundedRect(l.card, m.px(theme::radius::kXl), m.px(theme::radius::kXl));
    auto st = [&](double design, QColor c) {
        text::TextStyle s = text::uiStyle(static_cast<int>(m.textPx(design)), c);
        s.align = Qt::AlignHCenter;
        return s;
    };
    text::TextStyle head = st(theme::type::kTitle, pal.textPrimary);
    head.weight = text::kStrong;
    shell::drawTextBlock(&p, title_, head, QRectF(l.title));
    shell::drawTextBlock(&p, body_, st(theme::type::kBody, pal.textSecondary), QRectF(l.body));
    shell::drawTextBlock(&p, closingNotice(), st(theme::type::kBody, pal.textSecondary), QRectF(l.notice));
    auto button = [&](const QRect& r, const QString& label, bool primary, bool focused) {
        p.setPen(QPen(focused ? pal.accentBright : pal.hairline, focused ? 4 : 2));
        p.setBrush(primary ? pal.primaryDeep : pal.bgSurface);   // the light text stays readable on both
        p.drawRoundedRect(r, m.px(theme::radius::kMd), m.px(theme::radius::kMd));
        shell::drawCentered(&p, label, text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)), pal.textPrimary), QRectF(r));
    };
    button(l.yes, strings::usbYes(), true, focus_ == Focus::Yes);
    button(l.no, strings::usbNo(), false, focus_ == Focus::No);
    shell::drawTextBlock(&p, l.yesKeys, st(theme::type::kSmall, pal.textSecondary), QRectF(l.yesKey));
    shell::drawTextBlock(&p, noKeys(), st(theme::type::kSmall, pal.textSecondary), QRectF(l.noKey));
}

}  // namespace mithnah::integration
