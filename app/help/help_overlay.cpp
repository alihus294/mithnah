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

HelpOverlay::HelpOverlay(shell::FeatureHost& host, HelpHub* hub, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(shell::ids::kHelp), shell::level::kHelp, parent), host_(host), hub_(hub) {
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
    content_ = buildHelp(host_.keys(), host_.overlays(), *hub_, host_.config.config(), host_.helpSources());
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
constexpr double kCalloutNotePx = 30;   ///< design px of the callout's second line (the first is 36)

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
    for (const Section& s : content_.sections)
        if (!s.collapsed) allRows += s.rows;
    return capColumnWidth(allRows, pageWidth, look);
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
    add(Line::Kind::Title, str(Str::Title), str(Str::Subtitle),
        kit::linePitch(look, theme::type::kTitle) + kit::blockHeight(str(Str::Subtitle), kit::style(look, kit::kNoteText, look.pal.textMuted), width) + look.px(10));
    bool othersHeader = false;
    for (const Section& s : content_.sections) {
        if (s.collapsed) {   // closed screens: one line each under one heading (ruling 107); their keys are on their own screen's F1
            if (!othersHeader) add(Line::Kind::Section, str(Str::SectionOthers), QString(), kit::linePitch(look, kit::kRowText) + look.px(20));
            othersHeader = true;
            add(Line::Kind::Closed, s.title, str(Str::CollapsedHint), kit::linePitch(look, kit::kRowText) + look.px(10));
            continue;
        }
        add(Line::Kind::Section, s.title, QString(), kit::linePitch(look, kit::kRowText) + look.px(20));
        for (const KeyRow& r : s.rows) {
            const int dh = kit::blockHeight(r.description, kit::style(look, kit::kRowText, look.pal.textPrimary), width - keyW - gap);
            add(Line::Kind::Key, r.keys, r.description, std::max(dh, capHeight(r.keys, look)) + look.px(10));
        }
    }
    add(Line::Kind::Section, str(Str::SectionConfig), QString(), kit::linePitch(look, kit::kRowText) + look.px(20));
    for (const InfoRow& r : content_.config) add(Line::Kind::Info, r.label, r.value, kit::linePitch(look, kit::kRowText) + look.px(10));
    const QString support = supportText(content_.supportContact), note = supportNote(content_.supportContact);
    const int innerW = width - 4 * look.px(16);
    add(Line::Kind::Callout, support, note,
        kit::blockHeight(support, kit::style(look, kit::kRowText, look.pal.textPrimary, Qt::AlignHCenter), innerW) +
            (note.isEmpty() ? 0 : look.px(10) + kit::blockHeight(note, kit::style(look, kCalloutNotePx, look.pal.textMuted, Qt::AlignHCenter), innerW)) + 4 * look.px(16));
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
                kit::drawLine(&p, QRect(x0, r.top(), W, kit::linePitch(look, theme::type::kTitle)), l.a, kit::style(look, theme::type::kTitle, look.pal.textPrimary, Qt::AlignHCenter));
                kit::drawBlock(&p, QRect(x0, r.top() + kit::linePitch(look, theme::type::kTitle), W, l.height), l.b, kit::style(look, kit::kNoteText, look.pal.textMuted, Qt::AlignHCenter));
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
            case Line::Kind::Closed:
                kit::drawLine(&p, r, l.a, kit::style(look, kit::kRowText, look.pal.textPrimary, Qt::AlignRight));
                kit::drawLine(&p, r, l.b, kit::style(look, kit::kRowText, look.pal.textMuted, Qt::AlignLeft));
                break;
            case Line::Kind::Info:
                kit::drawLine(&p, r, l.a, kit::style(look, kit::kRowText, look.pal.textMuted, Qt::AlignRight));
                kit::drawLine(&p, r, l.b, kit::style(look, kit::kRowText, look.pal.textPrimary, Qt::AlignLeft));
                break;
            case Line::Kind::Callout:
                kit::drawCard(&p, look, r, false);
                {
                    const QRect inner = r.adjusted(look.px(16) * 2, look.px(16) * 2, -look.px(16) * 2, 0);
                    const int h1 = kit::drawBlock(&p, inner, l.a, kit::style(look, kit::kRowText, look.pal.accentBright, Qt::AlignHCenter));
                    kit::drawBlock(&p, inner.adjusted(0, h1 + look.px(10), 0, 0), l.b, kit::style(look, kCalloutNotePx, look.pal.textMuted, Qt::AlignHCenter));   // line 2, quieter (ruling 559)
                }
                break;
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
}

}  // namespace mithnah::help
