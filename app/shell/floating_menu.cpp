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

void MenuPanel::activate(int index) {
    if (index < 0 || index >= entries_.size()) return;
    const QString id = entries_[index].overlayId;
    overlays_->forceClose(overlayId());
    overlays_->toggle(id);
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

FloatingMenu::FloatingMenu(OverlayManager* overlays, theme::ThemeController* theme, IdleMonitor* idle, QWidget* parent)
    : QWidget(parent), overlays_(overlays), theme_(theme), watch_(idle->watch(12000)) {
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_NoSystemBackground);
    connect(watch_, &IdleWatch::becameIdle, this, [this] {
        faded_ = true;
        update();
    });
    connect(watch_, &IdleWatch::becameActive, this, [this] {
        faded_ = false;
        update();
    });
    connect(theme_, &theme::ThemeController::changed, this, [this] { relayout(); update(); });
}

void FloatingMenu::attach() {
    overlays_->registerFactory(QString::fromLatin1(ids::kMenu), [this](QWidget* parent) -> Overlay* {
        QVector<MenuEntry> shown;
        for (const MenuEntry& e : defaultMenuEntries())
            if (e.overlayId == QLatin1String(ids::kQuit) || overlays_->hasFactory(e.overlayId)) shown.push_back(e);
        return new MenuPanel(overlays_, theme_, shown, parent);
    });
    connect(overlays_, &OverlayManager::opened, this, [this](const QString& id) {
        if (id != QLatin1String(ids::kMenu)) overlays_->forceClose(QString::fromLatin1(ids::kMenu));
    });
}

void FloatingMenu::toggleFromKeyboard() {
    const QString menu = QString::fromLatin1(ids::kMenu);
    if (overlays_->isOpen(menu)) {
        overlays_->close(menu);
        return;
    }
    if (overlays_->count() == 0) {
        watch_->touch();
        overlays_->open(menu);
    }
}

QRect menuPillRect(QSize window) {
    const theme::Metrics m(window);
    const int w = static_cast<int>(m.px(280)), h = static_cast<int>(m.px(96)), margin = static_cast<int>(m.px(theme::space::k5));
    return QRect(margin, window.height() - h - margin, w, h);   // the end side in RTL is the left
}

void paintMenuPill(QPainter* p, const QRectF& rect, const theme::Palette& pal, const theme::Metrics& m, bool faded) {
    p->setRenderHint(QPainter::Antialiasing);
    p->setOpacity(faded ? kMenuPillFadedOpacity : 1.0);
    p->setBrush(pal.bgSurface);
    p->setPen(QPen(pal.hairlineBright, 2));
    p->drawRoundedRect(QRectF(rect.left() + 1, rect.top() + 1, rect.width() - 2, rect.height() - 2), rect.height() / 2.0, rect.height() / 2.0);
    drawCentered(p, strings::menuTrigger(), text::uiStyle(static_cast<int>(m.textPx(theme::type::kSmall)), pal.textPrimary), rect);
}

void FloatingMenu::relayout() {
    if (!parentWidget()) return;
    setGeometry(menuPillRect(parentWidget()->size()));
}

void FloatingMenu::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(parentWidget() ? parentWidget()->size() : size());
    QPainter p(this);
    paintMenuPill(&p, QRectF(rect()), pal, m, faded_);
}

void FloatingMenu::mousePressEvent(QMouseEvent*) {
    watch_->touch();
    overlays_->toggle(QString::fromLatin1(ids::kMenu));
}

}  // namespace mithnah::shell
