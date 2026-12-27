#include "help/help_overlay.h"

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>

#include "help/strings_ar.h"
#include "text/arabic_digits.h"
#include "text/text_layout.h"

namespace mithnah::help {

namespace kit = mithnah::settings::kit;

HelpOverlay::HelpOverlay(shell::FeatureHost& host, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(shell::ids::kHelp), shell::level::kHelp, parent), host_(host) {
    keys_.add({Qt::Key_Up}, QStringLiteral("up"), str(Str::KeyScroll));
    keys_.add({Qt::Key_Down}, QStringLiteral("down"), str(Str::KeyScroll));
    keys_.add({Qt::Key_PageUp}, QStringLiteral("pageUp"), str(Str::KeyPage));
    keys_.add({Qt::Key_PageDown}, QStringLiteral("pageDown"), str(Str::KeyPage));
    keys_.add({Qt::Key_Home}, QStringLiteral("first"), str(Str::KeyEnds));
    keys_.add({Qt::Key_End}, QStringLiteral("last"), str(Str::KeyEnds));
    connect(&host_.theme, &theme::ThemeController::changed, this, [this] { update(); });
    connect(&host_.config, &config::ConfigStore::changed, this, [this] { refresh(); });
    // another screen opened on top of the F1 level would be hidden behind this one: help gives way
    connect(&host_.overlays(), &shell::OverlayManager::opened, this, [this](const QString& id) {
        if (id != QLatin1String(shell::ids::kHelp)) emit closeRequested();
    });
    refresh();
}

void HelpOverlay::refresh() {
    content_ = buildHelp(host_.overlays(), host_.config.config());
    update();
}

bool HelpOverlay::onAction(const QString& a) {
    if (a == QLatin1String("up")) scrollBy(-height() / 12);
    else if (a == QLatin1String("down")) scrollBy(height() / 12);
    else if (a == QLatin1String("pageUp")) scrollBy(-height() * 3 / 4);
    else if (a == QLatin1String("pageDown")) scrollBy(height() * 3 / 4);
    else if (a == QLatin1String("first")) scrollBy(-1000000);
    else if (a == QLatin1String("last")) scrollBy(1000000);
    else return false;
    return true;
}

void HelpOverlay::scrollBy(int delta) {
    scroll_ = std::clamp(scroll_ + delta, 0, std::max(0, maxScroll_));
    update();
}

void HelpOverlay::wheelEvent(QWheelEvent* e) {
    scrollBy(-e->angleDelta().y() / 2);
    e->accept();
}

void HelpOverlay::mousePressEvent(QMouseEvent*) { emit closeRequested(); }

namespace {
constexpr double kSupportPx = 56;       ///< design px of the support line
constexpr double kSupportNotePx = 30;   ///< design px of the line under it

/// The key cap holds Arabic names (a key may have several: «زر الإدخال (Enter) / زر المسافة»). A name never wraps (ruling 208): several keys stand one under
/// the other, each in its own cap, and the cap column is as wide as the longest single name needs (at most half the page).
QStringList keyNames(const QString& keys) { return HelpOverlay::keyCaps(keys); }

int oneCapHeight(const kit::Look& look) { return kit::linePitch(look, kit::kRowText) + look.px(12); }
int capGap(const kit::Look& look) { return look.px(6); }
int capHeight(const QString& keys, const kit::Look& look) {
    const int n = std::max<int>(1, keyNames(keys).size());
    return n * oneCapHeight(look) + (n - 1) * capGap(look);
}

int capColumnWidth(const QVector<KeyRow>& rows, int width, const kit::Look& look) {
    double widest = 0;
    for (const KeyRow& r : rows)
        for (const QString& k : keyNames(r.keys)) {
            const text::LaidText t = text::layoutText(k, kit::style(look, kit::kRowText, look.pal.accentBright), 100000);
            if (t.lineCount() > 0) widest = std::max(widest, t.lineWidth(0));   // the shaped width of the name, not the block's
        }
    return std::clamp(static_cast<int>(widest) + look.px(40), width * 28 / 100, width / 2);
}
}  // namespace

QStringList HelpOverlay::keyCaps(const QString& keys) { return keys.split(QStringLiteral(" / "), Qt::SkipEmptyParts); }

QString HelpOverlay::supportText(const QString& contact) {
    return contact.isEmpty() ? str(Str::SupportAsk) : str(Str::SupportTitle) + QStringLiteral(" ") + text::contactText(contact);
}

QString HelpOverlay::supportNote(const QString& contact) { return contact.isEmpty() ? str(Str::SupportNone) : QString(); }

int HelpOverlay::keyColumnWidth(int pageWidth, const kit::Look& look) const {
    QVector<KeyRow> allRows;
    for (const Section& s : content_.sections) allRows += s.rows;
    return capColumnWidth(allRows, pageWidth, look);
}

QRect HelpOverlay::closeButton() const {
    const kit::Look look(&host_.theme, window()->size());
    const int margin = look.px(theme::space::k6);
    return QRect(margin, margin, look.px(300), kit::linePitch(look, theme::type::kBody) + look.px(26));
}

QVector<HelpOverlay::Line> HelpOverlay::lines(int width, const kit::Look& look) const {
    QVector<Line> out;
    const int keyW = keyColumnWidth(width, look);
    const int gap = look.px(16);
    auto add = [&](Line::Kind k, const QString& a, const QString& b, int h) {
        Line l;
        l.kind = k;
        l.a = a;
        l.b = b;
        l.height = h;
        out.push_back(l);
    };
    add(Line::Kind::Title, str(Str::Title), QString(), kit::linePitch(look, theme::type::kTitle));
    const QString support = supportText(content_.supportContact), note = supportNote(content_.supportContact);
    add(Line::Kind::Support, support, note,
        kit::blockHeight(support, kit::titleStyle(look, kSupportPx, look.pal.accentBright, Qt::AlignHCenter), width) +
            kit::blockHeight(note, kit::style(look, kSupportNotePx, look.pal.textMuted, Qt::AlignHCenter), width) + look.px(16));
    add(Line::Kind::Heading, str(Str::Heading), QString(), kit::linePitch(look, kit::kRowText));
    for (const Str task : {Str::TaskAnnounce, Str::TaskTime, Str::TaskDua, Str::TaskTracker, Str::TaskPhone})
        add(Line::Kind::Task, str(task), QString(), kit::blockHeight(str(task), kit::noteStyle(look, kit::kRowText, look.pal.textPrimary), width));
    add(Line::Kind::Keys, str(Str::KeysLine), QString(), kit::blockHeight(str(Str::KeysLine), kit::noteStyle(look, kit::kNoteText, look.pal.textMuted), width) + look.px(16));
    for (const Section& s : content_.sections) {
        add(Line::Kind::Section, s.title, QString(), kit::linePitch(look, kit::kRowText) + look.px(20));
        for (const KeyRow& r : s.rows) {
            const int dh = kit::blockHeight(r.description, kit::style(look, kit::kRowText, look.pal.textPrimary), width - keyW - gap);
            add(Line::Kind::Key, r.keys, r.description, std::max(dh, capHeight(r.keys, look)) + look.px(10));
        }
    }
    return out;
}

void HelpOverlay::paintEvent(QPaintEvent*) {
    const kit::Look look(&host_.theme, window()->size());
    QPainter p(this);
    p.fillRect(rect(), look.pal.bgBase);
    p.setRenderHint(QPainter::Antialiasing);
    const int margin = look.px(theme::space::k6);
    const int W = std::min(width() - 2 * margin, look.px(1500));
    const int x0 = (width() - W) / 2;
    const QVector<Line> ls = lines(W, look);
    int total = 0;
    for (const Line& l : ls) total += l.height;
    maxScroll_ = std::max(0, total + 2 * margin - height());
    scroll_ = std::clamp(scroll_, 0, maxScroll_);
    p.setClipRect(rect());
    int y = margin - scroll_;
    const int keyW = keyColumnWidth(W, look);
    const int gap = look.px(16);
    for (const Line& l : ls) {
        const QRect r(x0, y, W, l.height);
        y += l.height;
        if (r.bottom() < 0 || r.top() > height()) continue;
        switch (l.kind) {
            case Line::Kind::Title:
                kit::drawLine(&p, r, l.a, kit::titleStyle(look, theme::type::kTitle, look.pal.textPrimary));
                break;
            case Line::Kind::Support: {
                const int h1 = kit::drawBlock(&p, r, l.a, kit::titleStyle(look, kSupportPx, look.pal.accentBright, Qt::AlignHCenter));
                kit::drawBlock(&p, r.adjusted(0, h1, 0, 0), l.b, kit::style(look, kSupportNotePx, look.pal.textMuted, Qt::AlignHCenter));   // quieter (ruling 559)
                break;
            }
            case Line::Kind::Heading:
                kit::drawLine(&p, r, l.a, kit::style(look, kit::kRowText, look.pal.accent, Qt::AlignRight));
                break;
            case Line::Kind::Task:
                kit::drawBlock(&p, r, l.a, kit::noteStyle(look, kit::kRowText, look.pal.textPrimary, Qt::AlignRight));
                break;
            case Line::Kind::Keys:
                kit::drawBlock(&p, r.adjusted(0, look.px(16), 0, 0), l.a, kit::noteStyle(look, kit::kNoteText, look.pal.textMuted, Qt::AlignRight));
                break;
            case Line::Kind::Section:
                kit::drawLine(&p, r.adjusted(0, look.px(10), 0, 0), l.a, kit::style(look, kit::kRowText, look.pal.accent, Qt::AlignRight));
                p.setPen(QPen(look.pal.divider, 2));
                p.drawLine(r.left(), r.bottom() - 2, r.right(), r.bottom() - 2);
                break;
            case Line::Kind::Key: {
                p.setPen(QPen(look.pal.hairlineBright, 2));
                p.setBrush(look.pal.bgSurface);
                // right-to-left like the rest of the page: the key names are Arabic words with a Latin cap in brackets inside (isolated), not a Latin cell
                const QStringList names = keyNames(l.a);
                for (int k = 0; k < names.size(); ++k) {   // one cap per key
                    const QRect cap(r.right() - keyW, r.top() + k * (oneCapHeight(look) + capGap(look)), keyW, oneCapHeight(look));
                    p.setPen(QPen(look.pal.hairlineBright, 2));
                    p.drawRoundedRect(cap, look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
                    kit::drawLine(&p, cap.adjusted(look.px(8), look.px(6), -look.px(8), 0), names[k], kit::style(look, kit::kRowText, look.pal.accentBright, Qt::AlignHCenter));
                }
                kit::drawBlock(&p, QRect(r.left(), r.top(), W - keyW - gap, r.height()), l.b, kit::style(look, kit::kRowText, look.pal.textPrimary, Qt::AlignRight));
                break;
            }
        }
    }
    if (maxScroll_ > 0) {
        const double frac = double(height()) / (total + 2 * margin);
        const int bh = std::max(look.px(40), int(height() * frac));
        const int by = int((height() - bh) * (double(scroll_) / maxScroll_));
        p.setPen(Qt::NoPen);
        p.setBrush(look.pal.hairlineBright);
        p.drawRoundedRect(QRect(look.px(6), by, look.px(8), bh), 4, 4);
    }
    kit::drawButton(&p, look, closeButton(), str(Str::Close), kit::ButtonKind::Normal, false);
}

}  // namespace mithnah::help
