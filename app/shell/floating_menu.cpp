#include "shell/floating_menu.h"

#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

#include "shell/paint_util.h"
#include "shell/strings_ar.h"

namespace mithnah::shell {

QVector<MenuEntry> defaultMenuEntries() {
    return {
        {QString::fromLatin1(ids::kSettings), strings::menuSettings(), QStringLiteral("F3"), false},
        {QString::fromLatin1(ids::kLibrary), strings::menuLibrary(), QStringLiteral("F4"), false},
        {QString::fromLatin1(ids::kFavourites), strings::menuFavourites(), QString(), false},
        {QString::fromLatin1(ids::kTracker), strings::menuTracker(), QStringLiteral("F5"), false},
        {QString::fromLatin1(ids::kPairing), strings::menuPairing(), QString(), false},
        {QString::fromLatin1(ids::kHelp), strings::menuHelp(), QStringLiteral("F1"), false},
        {QString::fromLatin1(ids::kQuit), strings::menuQuit(), QString(), true},
    };
}

// ---- MenuPanel ---------------------------------------------------------------------------------------------------------------------

MenuPanel::MenuPanel(OverlayManager* overlays, theme::ThemeController* theme, QVector<MenuEntry> entries, QWidget* parent)
    : Overlay(QString::fromLatin1(ids::kMenu), level::kMenu, parent), overlays_(overlays), theme_(theme), entries_(std::move(entries)) {
    setFocusPolicy(Qt::NoFocus);
    keys_.add({Qt::Key_Up}, QStringLiteral("prev"), strings::menuKeyPrev());
    keys_.add({Qt::Key_Down}, QStringLiteral("next"), strings::menuKeyNext());
    keys_.add({Qt::Key_Return, Qt::Key_Enter}, QStringLiteral("choose"), strings::menuKeyChoose());
}

void MenuPanel::select(int index) {
    if (entries_.isEmpty()) return;
    selected_ = std::clamp(index, 0, static_cast<int>(entries_.size()) - 1);
    update();
}

bool MenuPanel::onAction(const QString& action) {
    if (action == QLatin1String("prev")) select(selected_ - 1);
    else if (action == QLatin1String("next")) select(selected_ + 1);
    else if (action == QLatin1String("choose")) activate(selected_);
    else return false;
    return true;
}

QRect MenuPanel::panelRect() const {
    const theme::Metrics m = theme_->metrics(size());
    const int w = static_cast<int>(m.px(680)), rowH = static_cast<int>(m.px(110));
    const int margin = static_cast<int>(m.px(theme::space::k5));
    const int h = rowH * entries_.size() + 2 * static_cast<int>(m.px(theme::space::k3));
    return QRect(margin, height() - h - margin - static_cast<int>(m.px(110)), w, h);
}

QRect MenuPanel::rowRect(int index) const {
    const theme::Metrics m = theme_->metrics(size());
    const QRect p = panelRect();
    const int rowH = static_cast<int>(m.px(110)), padY = static_cast<int>(m.px(theme::space::k3));
    return QRect(p.left(), p.top() + padY + index * rowH, p.width(), rowH);
}

void MenuPanel::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor(0, 0, 0, 90));
    const QRect panel = panelRect();
    p.setBrush(pal.bgRaised);
    p.setPen(QPen(pal.hairlineBright, 2));
    p.drawRoundedRect(panel, m.px(theme::radius::kLg), m.px(theme::radius::kLg));
    for (int i = 0; i < entries_.size(); ++i) {
        const QRect r = rowRect(i).adjusted(static_cast<int>(m.px(24)), 0, -static_cast<int>(m.px(24)), 0);
        const MenuEntry& e = entries_[i];
        if (i == selected_) {   // where Enter goes
            p.setBrush(pal.bgSurface);
            p.setPen(QPen(pal.accentBright, 3));
            p.drawRoundedRect(rowRect(i).adjusted(static_cast<int>(m.px(8)), static_cast<int>(m.px(6)), -static_cast<int>(m.px(8)), -static_cast<int>(m.px(6))), m.px(theme::radius::kSm), m.px(theme::radius::kSm));
        }
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)), e.danger ? pal.dangerText : pal.textPrimary);
        st.align = Qt::AlignRight;
        const text::LaidText t = text::layoutText(e.label, st, r.width(), 1);
        t.paint(&p, QPointF(r.left(), r.top() + (r.height() - t.height()) / 2));
        if (!e.keyName.isEmpty()) {
            text::TextStyle ks = text::uiStyle(static_cast<int>(m.textPx(theme::type::kSmall)), pal.textMuted);
            ks.align = Qt::AlignLeft;
            ks.direction = Qt::LeftToRight;
            const text::LaidText kt = text::layoutText(e.keyName, ks, r.width(), 1);
            kt.paint(&p, QPointF(r.left(), r.top() + (r.height() - kt.height()) / 2));
        }
        if (i + 1 < entries_.size()) {
            p.setPen(QPen(pal.divider, 1));
            p.drawLine(r.left(), rowRect(i).bottom(), r.right(), rowRect(i).bottom());
        }
    }
}

void MenuPanel::setFirst(const QString& label, std::function<void()> press) {
    entries_.prepend({QString(), label, QString(), false});
    first_ = std::move(press);
    select(selected_ + 1);
}

void MenuPanel::activate(int index) {
    if (index < 0 || index >= entries_.size()) return;
    const QString id = entries_[index].overlayId;
    const auto first = id.isEmpty() ? first_ : nullptr;   // closing the panel may delete it
    OverlayManager* overlays = overlays_;
    overlays->forceClose(overlayId());
    if (id.isEmpty()) {
        if (first) first();
        return;
    }
    if (!overlays->isOpen(id)) overlays->open(id);   // on two screens the menu stands beside a running counter: choosing the counter does not end it
}

void MenuPanel::mousePressEvent(QMouseEvent* e) {
    for (int i = 0; i < entries_.size(); ++i) {
        if (rowRect(i).contains(e->pos())) {
            activate(i);
            return;
        }
    }
    emit closeRequested();   // click outside the list
}

// ---- FloatingMenu ------------------------------------------------------------------------------------------------------------------

FloatingMenu::FloatingMenu(OverlayManager* overlays, theme::ThemeController* theme, QWidget* parent) : QWidget(parent), overlays_(overlays), theme_(theme) {
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_NoSystemBackground);
    connect(theme_, &theme::ThemeController::changed, this, [this] { relayout(); update(); });
}

QColor FloatingMenu::labelColor() const { return !onDesk_ && labelColor_.isValid() ? labelColor_ : theme_->palette().textSecondary; }

void FloatingMenu::setLabelColor(const QColor& color) {
    if (color == labelColor_) return;
    labelColor_ = color;
    update();
}

void FloatingMenu::attach() {
    overlays_->registerFactory(QString::fromLatin1(ids::kMenu), [this](QWidget* parent) -> Overlay* {
        QVector<MenuEntry> shown;
        for (const MenuEntry& e : defaultMenuEntries())
            if (e.overlayId == QLatin1String(ids::kQuit) || overlays_->hasFactory(e.overlayId)) shown.push_back(e);
        auto* panel = new MenuPanel(overlays_, theme_, shown, parent);
        if (firstLabel_) panel->setFirst(firstLabel_(), firstPress_);
        return panel;
    });
    connect(overlays_, &OverlayManager::opened, this, [this](const QString& id) {
        if (id != QLatin1String(ids::kMenu)) overlays_->forceClose(QString::fromLatin1(ids::kMenu));
    });
}

void FloatingMenu::setFirst(std::function<QString()> label, std::function<void()> press) {
    firstLabel_ = std::move(label);
    firstPress_ = std::move(press);
}

void FloatingMenu::toggleFromKeyboard() {
    const QString menu = QString::fromLatin1(ids::kMenu);
    if (overlays_->isOpen(menu)) {
        overlays_->close(menu);
        return;
    }
    if (overlays_->count() == 0 || (overlays_->desk() && !overlays_->topOnDesk())) {
        overlays_->open(menu);
    }
}

QRect menuPillRect(QSize window) {
    const theme::Metrics m(window);
    const int w = static_cast<int>(m.px(280)), h = static_cast<int>(m.px(96)), margin = static_cast<int>(m.px(theme::space::k5));
    return QRect(margin, window.height() - h - margin, w, h);   // the end side in RTL is the left
}

QRect deskMenuRect(QSize window) {
    const theme::Metrics m(window);
    const int w = static_cast<int>(m.px(360)), h = static_cast<int>(m.px(104)), side = static_cast<int>(m.px(theme::space::k8));
    return QRect(side, window.height() - h - static_cast<int>(m.px(theme::space::k5)), w, h);
}

void paintMenuLabel(QPainter* p, const QRectF& rect, const QColor& color, double textScale) {
    // the approved wall (1920x1080): 54 px at the text size "large" (1.25), on a baseline 71.3 above the window's edge, which is 47.3 above this rectangle's
    const double unit = rect.height() / 96;
    const int px = std::max(6, static_cast<int>(54 * unit * textScale / 1.25));
    text::TextStyle style = text::uiStyle(px, color);
    style.align = Qt::AlignLeft;
    const text::LaidText laid = text::layoutText(strings::menuTrigger(), style, rect.width(), 1);
    const double word = laid.lineWidth(0), gap = 0.32 * px, mark = 0.72 * px, base = rect.bottom() - 47.3 * unit;
    const double left = rect.center().x() - (word + gap + mark) / 2;
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    laid.paint(p, QPointF(left - laid.lineInset(0), base - laid.geometry().baseline()));
    const double stroke = 0.08 * px, from = left + word + gap + stroke / 2, to = from + mark - stroke;
    p->setPen(QPen(color, stroke, Qt::SolidLine, Qt::RoundCap));
    for (const double up : {0.06, 0.31, 0.56}) p->drawLine(QPointF(from, base - up * px), QPointF(to, base - up * px));
    p->restore();
}

void FloatingMenu::relayout() {
    if (!parentWidget()) return;
    setGeometry(onDesk_ ? deskMenuRect(parentWidget()->size()) : menuPillRect(parentWidget()->size()));
}

void FloatingMenu::moveTo(QWidget* window, bool onDesk) {
    if (window == parentWidget() && onDesk == onDesk_) return;
    onDesk_ = onDesk;
    setParent(window);
    relayout();
    show();
}

void FloatingMenu::paintEvent(QPaintEvent*) {
    QPainter p(this);
    if (onDesk_) {
        const theme::Palette& pal = theme_->palette();
        const theme::Metrics m = theme_->metrics(parentWidget()->size());
        p.fillRect(rect(), pal.bgBase);
        paintPressable(&p, rect(), pal.bgSurface, pal.hairlineBright, pal.accentBright, m.px(theme::radius::kMd), false, 0);
        const double px = m.textPx(theme::type::kBody), unit = px * 1.25 / (54 * theme_->textScale());   // the label of the size of the other buttons' words
        const double bottom = height() / 2.0 + 0.24 * px + 47.3 * unit;                                   // its baseline, for the word to stand in the middle
        paintMenuLabel(&p, QRectF(0, bottom - 96 * unit, width(), 96 * unit), pal.textPrimary, theme_->textScale());
        return;
    }
    paintMenuLabel(&p, QRectF(rect()), labelColor(), theme_->textScale());
}

void FloatingMenu::mousePressEvent(QMouseEvent*) {
    overlays_->toggle(QString::fromLatin1(ids::kMenu));
}

}  // namespace mithnah::shell
