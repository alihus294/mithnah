#include "library/library_overlay.h"

#include <QFileDialog>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include <QApplication>

#include "errors/catalogue.h"
#include "library/library_dialogs.h"
#include "library/strings_ar.h"
#include "shell/paint_util.h"
#include "text/arabic_digits.h"
#include "text/text_style.h"

namespace mithnah::library {

namespace {
constexpr double kPi = 3.14159265358979323846;
// The sizes of this screen (design px at 1920x1080); rows and buttons are theme::type::kBody (40).
constexpr double kHeadSize = 48;    // the screen's title
constexpr double kNoteSize = 32;    // section headings and page counts
constexpr double kFocusBar = 16;    // the thick bar at the start (the right) of the selected row
QString elided(const QString& s, const text::TextStyle& st, int width) {
    const QFontMetrics fm(text::makeFont(st));
    return fm.elidedText(s, Qt::ElideRight, std::max(1, width));
}

void drawStar(QPainter* p, const QRectF& r, bool filled, const QColor& c) {
    const QPointF centre = r.center();
    const double R = std::min(r.width(), r.height()) / 2.0, ri = R * 0.42;
    QPainterPath path;
    for (int i = 0; i < 10; ++i) {
        const double a = -kPi / 2 + i * kPi / 5;
        const double rr = (i % 2 == 0) ? R : ri;
        const QPointF pt(centre.x() + rr * std::cos(a), centre.y() + rr * std::sin(a));
        if (i == 0) path.moveTo(pt);
        else path.lineTo(pt);
    }
    path.closeSubpath();
    p->setPen(QPen(c, std::max(2.0, R / 8)));
    p->setBrush(filled ? QBrush(c) : QBrush(Qt::NoBrush));
    p->drawPath(path);
}
}  // namespace

// Application-wide hook that remembers whether the last input was an Esc key press (see LibraryOverlay::requestClose).
class LibraryOverlay::EscTracker : public QObject {
public:
    explicit EscTracker(QObject* parent) : QObject(parent) {}
    bool pending = false;

protected:
    bool eventFilter(QObject*, QEvent* ev) override {
        if (ev->type() == QEvent::KeyPress) {
            const auto* k = static_cast<QKeyEvent*>(ev);
            if (!k->isAutoRepeat()) pending = k->key() == Qt::Key_Escape && (k->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
        } else if (ev->type() == QEvent::MouseButtonPress) {
            pending = false;
        }
        return false;
    }
};

LibraryOverlay::LibraryOverlay(LibraryService* service, theme::ThemeController* theme, LibraryUi ui, bool favouritesOnly, QWidget* parent)
    : shell::Overlay(QString::fromLatin1(favouritesOnly ? shell::ids::kFavourites : shell::ids::kLibrary), shell::level::kLibrary, parent),
      service_(service),
      theme_(theme),
      ui_(ui),
      favouritesOnly_(favouritesOnly),
      search_(new QLineEdit(this)) {
    setAttribute(Qt::WA_OpaquePaintEvent);
    setLayoutDirection(Qt::RightToLeft);
    search_->setLayoutDirection(Qt::RightToLeft);
    search_->setPlaceholderText(strings::searchPlaceholder());
    search_->setClearButtonEnabled(false);
    search_->setMaxLength(200);
    search_->installEventFilter(this);

    searchTimer_.setSingleShot(true);
    searchTimer_.setInterval(kSearchDebounceMs);
    connect(&searchTimer_, &QTimer::timeout, this, [this] { applyQuery(); });
    connect(search_, &QLineEdit::textChanged, this, [this] { searchTimer_.start(); });
    pageTimer_.setSingleShot(true);
    pageTimer_.setInterval(0);
    connect(&pageTimer_, &QTimer::timeout, this, [this] { computeNextPageCount(); });
    connect(service_, &LibraryService::changed, this, [this] {
        today_ = service_->todaysDua();
        dropOwnPageCounts();   // an edited own item keeps its key but not its page count
        rebuild();
    });
    connect(theme_, &theme::ThemeController::changed, this, [this] {
        pages_.clear();
        restyleSearch();
        rebuild();
    });

    keys_ = helpKeys();

    restyleSearch();
}

void LibraryOverlay::aboutToOpen() {
    if (!escTracker_) {
        escTracker_ = new EscTracker(this);
        qApp->installEventFilter(escTracker_);   // installed after the key router's filter, so it runs first and can tell an Esc from a toggle key
    }
    service_->ensureLoaded();
    today_ = favouritesOnly_ ? std::nullopt : service_->todaysDua();
    rebuild();
}

void LibraryOverlay::restyleSearch() {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size().isEmpty() ? QSize(1280, 720) : size());
    search_->setFont(text::makeFont(text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)))));
    auto css = [](const QColor& c) { return c.name(QColor::HexRgb); };
    search_->setStyleSheet(QStringLiteral("QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 14px; padding: 4px 18px; "
                                          "selection-background-color: %4; selection-color: %2; }"
                                          "QLineEdit:focus { border: 3px solid %5; }")
                               .arg(css(pal.bgInset), css(pal.textPrimary), css(pal.hairline), css(pal.primaryDim), css(pal.accentBright)));
}

// ---- layout -----------------------------------------------------------------------------------------------------------------------------

LibraryOverlay::Layout LibraryOverlay::layout() const {
    // Control heights follow the text size (about 1.9 em), not the policy line box (about 2.6 em): the line box is for reading text with stacked
    // marks, a button label has none, and the screen must show several rows at 1280x720 with the large text size.
    const theme::Metrics m = theme_->metrics(size());
    Layout l;
    const int margin = static_cast<int>(m.px(48));
    const int gap = static_cast<int>(m.px(14));
    const int bodyPx = static_cast<int>(m.textPx(theme::type::kBody));
    const int smallPx = static_cast<int>(m.textPx(kNoteSize));
    const int ctl = static_cast<int>(std::lround(bodyPx * 1.9));
    int y = static_cast<int>(m.px(24));
    const int right = width() - margin, left = margin;
    const int titleH = static_cast<int>(std::lround(m.textPx(kHeadSize) * 1.9));
    const int closeH = std::max(titleH, ctl);
    const int closeW = static_cast<int>(m.px(150));   // the word «إغلاق», as on the settings and slideshow screens (ruling 111)
    l.title = QRect(left + closeW + gap, y, right - left - closeW - gap, closeH);
    l.close = QRect(left, y, closeW, closeH);
    y += closeH + gap;
    if (!favouritesOnly_) {
        const int tabW = static_cast<int>(m.px(250));
        for (int i = 0; i < kTabCount; ++i) l.tabs[i] = QRect(right - (i + 1) * tabW - i * gap, y, tabW, ctl);
        const int addW = static_cast<int>(m.px(270)), smallW = static_cast<int>(m.px(190));
        l.exportBtn = QRect(left, y, smallW, ctl);
        l.importBtn = QRect(l.exportBtn.right() + gap, y, smallW, ctl);
        l.add = QRect(l.importBtn.right() + gap, y, addW, ctl);
        y += ctl + gap;
    }
    l.search = QRect(left, y, right - left, ctl);
    y += ctl + gap;
    if (today_ && query_.isEmpty() && !favouritesOnly_) {
        l.today = QRect(left, y, right - left, ctl + static_cast<int>(m.px(8)));
        const int ow = static_cast<int>(m.px(190));
        l.todayOpen = QRect(l.today.left() + gap / 2, l.today.top() + 4, ow, l.today.height() - 8);
        y += l.today.height() + gap;
    }
    const int bottom = height() - static_cast<int>(m.px(24));
    l.list = QRect(left, y, right - left, std::max(0, bottom - y));
    l.rowH = ctl + static_cast<int>(m.px(10));
    l.headerH = static_cast<int>(std::lround(smallPx * 1.9));
    return l;
}

int LibraryOverlay::itemTop(int idx) const {
    const Layout l = layout();
    int y = 0;
    for (int i = 0; i < idx && i < items_.size(); ++i) y += items_[i].type == Item::Header ? l.headerH : l.rowH;
    return y;
}

int LibraryOverlay::contentHeight() const { return itemTop(items_.size()); }

QRect LibraryOverlay::itemRect(int idx) const {
    const Layout l = layout();
    const int h = items_[idx].type == Item::Header ? l.headerH : l.rowH;
    return QRect(l.list.left(), l.list.top() + itemTop(idx) - scroll_, l.list.width(), h);
}

int LibraryOverlay::itemOfDeck(int deckIndex) const {
    int n = 0;
    for (int i = 0; i < items_.size(); ++i) {
        if (items_[i].type != Item::Deck) continue;
        if (n == deckIndex) return i;
        ++n;
    }
    return -1;
}

int LibraryOverlay::deckRowCount() const {
    int n = 0;
    for (const Item& it : items_) n += it.type == Item::Deck ? 1 : 0;
    return n;
}

std::optional<Row> LibraryOverlay::rowAt(int deckIndex) const {
    const int i = itemOfDeck(deckIndex);
    if (i < 0) return std::nullopt;
    return items_[i].row;
}

QStringList LibraryOverlay::shownTitles(bool withHeaders) const {
    QStringList out;
    for (const Item& it : items_) {
        if (it.type == Item::Header) {
            if (withHeaders) out << it.header;
        } else {
            out << it.row.entry.title;
        }
    }
    return out;
}

LibraryOverlay::Parts LibraryOverlay::parts(const QRect& row, bool custom) const {
    const theme::Metrics m = theme_->metrics(size());
    Parts p;
    const int pad = static_cast<int>(m.px(14));
    const int icon = row.height() - 2 * pad;
    int x = row.right() - static_cast<int>(m.px(kFocusBar)) - pad;   // clear of the focus bar
    p.star = QRect(x - icon, row.top() + pad, icon, icon);
    x = p.star.left() - pad;
    const int pagesW = static_cast<int>(m.px(200));
    int leftEdge = row.left() + pad;
    if (custom) {
        // «حذف» and «تعديل» are words (decision 7), as wide as the word needs plus room, and as tall as the row allows
        const QFontMetrics fm(text::makeFont(text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)))));
        const auto wordW = [&](const QString& w) { return std::max(static_cast<int>(m.px(100)), fm.horizontalAdvance(w) + static_cast<int>(m.px(36))); };
        const int h = row.height() - 2 * pad;
        p.del = QRect(leftEdge, row.top() + pad, wordW(strings::deleteLabel()), h);
        p.edit = QRect(p.del.right() + pad, row.top() + pad, wordW(strings::editLabel()), h);
        leftEdge = p.edit.right() + pad;
    }
    p.pages = QRect(leftEdge, row.top(), pagesW, row.height());
    p.title = QRect(p.pages.right() + pad, row.top(), std::max(10, x - p.pages.right() - pad), row.height());
    return p;
}

QRect LibraryOverlay::rowRect(int deckIndex) const {
    const int i = itemOfDeck(deckIndex);
    return i < 0 ? QRect() : itemRect(i);
}
QRect LibraryOverlay::starRect(int d) const {
    const int i = itemOfDeck(d);
    return i < 0 ? QRect() : parts(itemRect(i), items_[i].row.customTab >= 0).star;
}
QRect LibraryOverlay::editRect(int d) const {
    const int i = itemOfDeck(d);
    return (i < 0 || items_[i].row.customTab < 0) ? QRect() : parts(itemRect(i), true).edit;
}
QRect LibraryOverlay::deleteRect(int d) const {
    const int i = itemOfDeck(d);
    return (i < 0 || items_[i].row.customTab < 0) ? QRect() : parts(itemRect(i), true).del;
}
QRect LibraryOverlay::tabRect(int t) const { return layout().tabs[std::max(0, std::min(2, t))]; }
QRect LibraryOverlay::addRect() const { return layout().add; }
QRect LibraryOverlay::todayOpenRect() const { return layout().todayOpen; }
QRect LibraryOverlay::closeRect() const { return layout().close; }

// ---- model ------------------------------------------------------------------------------------------------------------------------------

void LibraryOverlay::rebuild() {
    QString keepKey;
    if (const auto cur = rowAt(selected_)) keepKey = cur->key();
    items_.clear();
    auto addHeader = [&](const QString& h) {
        Item it;
        it.type = Item::Header;
        it.header = h;
        items_.append(it);
    };
    auto addRows = [&](const QVector<Row>& rows) {
        for (const Row& r : rows) {
            Item it;
            it.type = Item::Deck;
            it.row = r;
            items_.append(it);
        }
    };
    auto onTab = [&](const QVector<Row>& rows) {
        QVector<Row> out;
        for (const Row& r : rows)
            if (r.tab() == tab_) out.append(r);
        return out;
    };
    if (favouritesOnly_) {
        addRows(service_->favouriteRows());
    } else if (!query_.isEmpty()) {
        addRows(service_->rows(tab_, query_));
    } else {
        const QVector<Row> favs = onTab(service_->favouriteRows());
        const QVector<Row> recents = onTab(service_->recentRows());
        const QVector<Row> all = service_->rows(tab_, QString());
        QVector<Row> own, shipped;
        for (const Row& r : all) (r.customTab >= 0 ? own : shipped).append(r);
        if (!favs.isEmpty()) {
            addHeader(strings::sectionFavourites());
            addRows(favs);
        }
        if (!recents.isEmpty()) {
            addHeader(strings::sectionRecents());
            addRows(recents);
        }
        if (!own.isEmpty()) {
            addHeader(strings::sectionOwn());
            addRows(own);
        }
        if (!shipped.isEmpty()) {
            if (!favs.isEmpty() || !recents.isEmpty() || !own.isEmpty()) addHeader(strings::sectionAll());
            addRows(shipped);
        }
    }
    selected_ = deckRowCount() > 0 ? 0 : -1;
    if (!keepKey.isEmpty()) {
        for (int d = 0; d < deckRowCount(); ++d)
            if (rowAt(d)->key() == keepKey) {
                selected_ = d;
                break;
            }
    }
    scroll_ = std::max(0, std::min(scroll_, std::max(0, contentHeight() - layout().list.height())));
    scrollToSelection();
    queuePageCounts();
    update();
}

void LibraryOverlay::setTab(int tab) {
    tab = std::max(0, std::min(kTabCount - 1, tab));
    if (favouritesOnly_ || tab == tab_) return;
    tab_ = tab;
    scroll_ = 0;
    selected_ = -1;
    rebuild();
}


void LibraryOverlay::selectKey(const QString& key) {
    for (int d = 0; d < deckRowCount(); ++d)
        if (rowAt(d)->key() == key) {
            moveSelection(0, true, d);
            return;
        }
}

void LibraryOverlay::applyQuery() {
    searchTimer_.stop();
    const QString q = search_->text().trimmed();
    if (q == query_) return;
    query_ = q;
    scroll_ = 0;
    selected_ = -1;
    rebuild();
}

const shell::KeyMap& LibraryOverlay::helpKeys() {
    static const shell::KeyMap map = [] {
        shell::KeyMap k;
        // RTL: Left means "next tab" (the first tab is at the right edge).
        k.add({Qt::Key_Up}, QStringLiteral("up"), strings::keyUp());
        k.add({Qt::Key_Down}, QStringLiteral("down"), strings::keyDown());
        k.add({Qt::Key_PageUp}, QStringLiteral("pgup"), strings::keyPageUp());
        k.add({Qt::Key_PageDown}, QStringLiteral("pgdn"), strings::keyPageDown());
        k.add({Qt::Key_Home}, QStringLiteral("home"), strings::keyFirst());
        k.add({Qt::Key_End}, QStringLiteral("end"), strings::keyLast());
        k.add({Qt::Key_Return, Qt::Key_Enter}, QStringLiteral("open"), strings::keyOpen());
        k.add({Qt::Key_Left}, QStringLiteral("tab-next"), strings::keyTabNext());
        k.add({Qt::Key_Right}, QStringLiteral("tab-prev"), strings::keyTabPrev());
        k.add({Qt::Key_D}, QStringLiteral("favourite"), strings::keyFavourite(), Qt::ControlModifier);
        k.add({Qt::Key_N}, QStringLiteral("new"), strings::keyNew(), Qt::ControlModifier);
        // Ctrl+E, not F2: F2 is the shell's global key for the floating menu (ruling 168) and a global key never reaches an overlay
        k.add({Qt::Key_E}, QStringLiteral("edit"), strings::keyEdit(), Qt::ControlModifier);
        k.add({Qt::Key_Delete}, QStringLiteral("delete"), strings::keyDelete());
        k.add({Qt::Key_Slash}, QStringLiteral("search"), strings::keySearch());
        k.add({Qt::Key_F}, QStringLiteral("search"), strings::keySearch(), Qt::ControlModifier);
        return k;
    }();
    return map;
}

void LibraryOverlay::flushSearch() {
    if (searchTimer_.isActive()) applyQuery();
}

// ---- page counts (lazy; never in paint) ---------------------------------------------------------------------------------------------------

std::optional<int> LibraryOverlay::shownPageCount(const Row& row) const {
    const auto it = pages_.constFind(row.key());
    return it == pages_.constEnd() ? std::nullopt : std::optional<int>(*it);
}

void LibraryOverlay::dropOwnPageCounts() {
    const QString prefix = deckKey(QString::fromLatin1(content::deckKindName(content::DeckKind::Custom)), QString());
    for (auto it = pages_.begin(); it != pages_.end();) {
        if (it.key().startsWith(prefix)) it = pages_.erase(it);
        else ++it;
    }
    pagePending_.erase(std::remove_if(pagePending_.begin(), pagePending_.end(), [&](const QString& k) { return k.startsWith(prefix); }),
                       pagePending_.end());
}

void LibraryOverlay::queuePageCounts() {
    pagePending_.clear();
    const Layout l = layout();
    for (int i = 0; i < items_.size(); ++i) {
        if (items_[i].type != Item::Deck) continue;
        const QRect r = itemRect(i);
        if (r.bottom() < l.list.top() || r.top() > l.list.bottom()) continue;
        const QString key = items_[i].row.key();
        if (!pages_.contains(key) && !pagePending_.contains(key)) pagePending_ << key;
    }
    if (!pagePending_.isEmpty()) pageTimer_.start();
}

void LibraryOverlay::computeNextPageCount() {
    while (!pagePending_.isEmpty()) {
        const QString key = pagePending_.takeFirst();
        for (const Item& it : items_) {
            if (it.type != Item::Deck || it.row.key() != key) continue;
            const std::optional<int> n = service_->pageCount(it.row);
            pages_.insert(key, n.value_or(0));
            update();
            if (!pagePending_.isEmpty()) pageTimer_.start();
            return;
        }
    }
}

void LibraryOverlay::flushPageCounts() {
    pageTimer_.stop();
    queuePageCounts();
    pageTimer_.stop();
    while (!pagePending_.isEmpty()) {
        const QString key = pagePending_.takeFirst();
        for (const Item& it : items_)
            if (it.type == Item::Deck && it.row.key() == key) {
                pages_.insert(key, service_->pageCount(it.row).value_or(0));
                break;
            }
    }
    update();
}

// ---- selection and scrolling ----------------------------------------------------------------------------------------------------------------

void LibraryOverlay::scrollToSelection() {
    const int i = itemOfDeck(selected_);
    if (i < 0) return;
    const Layout l = layout();
    const int top = itemTop(i), bottom = top + l.rowH;
    if (top - scroll_ < 0) scroll_ = top;
    else if (bottom - scroll_ > l.list.height()) scroll_ = bottom - l.list.height();
    // keep the section header of the first row of a section in view
    if (i > 0 && items_[i - 1].type == Item::Header && itemTop(i - 1) < scroll_) scroll_ = itemTop(i - 1);
    scroll_ = std::max(0, std::min(scroll_, std::max(0, contentHeight() - l.list.height())));
}

void LibraryOverlay::moveSelection(int delta, bool absolute, int target) {
    const int n = deckRowCount();
    if (n == 0) return;
    int next = absolute ? target : (selected_ < 0 ? 0 : selected_ + delta);
    next = std::max(0, std::min(n - 1, next));
    selected_ = next;
    scrollToSelection();
    queuePageCounts();
    update();
}

// ---- actions ------------------------------------------------------------------------------------------------------------------------------

void LibraryOverlay::toast(const QString& key, const QString& title) {
    if (!ui_.toasts) return;
    shell::ToastSpec s;
    s.key = key;
    s.title = title;
    s.durationMs = 5000;
    ui_.toasts->post(s);
}

QString LibraryOverlay::supportContact() const { return ui_.config ? ui_.config->config().supportContact : QString(); }

void LibraryOverlay::show(const common::Error& e) {
    if (ui_.errors) ui_.errors->show(e, supportContact());
}

void LibraryOverlay::openRow(int d) {
    const auto row = rowAt(d);
    if (!row) return;
    const common::Status s = service_->open(*row);
    if (!s.ok()) {
        show(s.error());
        return;
    }
    if (escTracker_) escTracker_->pending = false;
    emit closeRequested();
}

void LibraryOverlay::openSelected() { openRow(selected_); }

void LibraryOverlay::openToday() {
    if (!today_) return;
    const common::Status s = service_->open(*today_);
    if (!s.ok()) {
        show(s.error());
        return;
    }
    if (escTracker_) escTracker_->pending = false;
    emit closeRequested();
}

void LibraryOverlay::toggleFavouriteAt(int d) {
    const auto row = rowAt(d);
    if (!row) return;
    const common::Status s = service_->toggleFavourite(*row);
    if (!s.ok()) show(s.error());
}

void LibraryOverlay::addNew() {
    if (favouritesOnly_ || !ui_.overlays) return;
    const int tab = tab_;
    auto* ed = new CustomEditorOverlay(theme_, tab, nullptr,
                                       [this, tab](const QString& title, const QString& source, const QString& body) -> common::Status {
                                           auto r = service_->addCustom(tab, title, source, body);
                                           if (!r.ok()) return common::Status(r.error());
                                           selectKey(deckKey(QStringLiteral("custom"), content::customDeckIdFor(r.value().id)));
                                           return common::Status::success();
                                       },
                                       parentWidget(), ui_.overlays);
    ed->setSupportContact(supportContact());
    ui_.overlays->open(ed);
}

void LibraryOverlay::editAt(int d) {
    const auto row = rowAt(d);
    if (!row || row->customTab < 0 || !ui_.overlays) return;
    const auto item = service_->customItem(*row);
    if (!item) return;
    const int tab = row->customTab;
    const QString id = row->storeId;
    auto* ed = new CustomEditorOverlay(theme_, tab, &*item,
                                       [this, tab, id](const QString& title, const QString& source, const QString& body) {
                                           return service_->updateCustom(tab, id, title, source, body);
                                       },
                                       parentWidget(), ui_.overlays);
    ed->setSupportContact(supportContact());
    ui_.overlays->open(ed);
}

void LibraryOverlay::deleteAt(int d) {
    const auto row = rowAt(d);
    if (!row || row->customTab < 0 || !ui_.overlays) return;
    const int tab = row->customTab;
    const QString id = row->storeId;
    auto* c = new ConfirmOverlay(theme_, strings::deleteConfirmTitle(), strings::deleteConfirmText(row->entry.title), strings::deleteConfirmYes(),
                                 [this, tab, id] {
                                     const common::Status s = service_->removeCustom(tab, id);
                                     if (!s.ok()) show(s.error());
                                 },
                                 parentWidget());
    ui_.overlays->open(c);
}

void LibraryOverlay::importFile() {
    const QString path = picker_ ? picker_(false)
                                 : QFileDialog::getOpenFileName(this, strings::importLabel(), QString(), QStringLiteral("JSON (*.json)"));
    if (path.isEmpty()) return;
    const auto r = service_->importFromFile(path);
    if (!r.ok()) {
        show(r.error());
        return;
    }
    toast(QStringLiteral("library.import"), strings::importDone(r.value().added(), r.value().skipped(), r.value().rejected()));
}

void LibraryOverlay::exportFile() {
    const QString path = picker_ ? picker_(true)
                                 : QFileDialog::getSaveFileName(this, strings::exportLabel(), QStringLiteral("mithnah-custom-content.json"),
                                                                QStringLiteral("JSON (*.json)"));
    if (path.isEmpty()) return;
    const common::Status s = service_->exportToFile(path);
    if (!s.ok()) {
        show(s.error());
        return;
    }
    toast(QStringLiteral("library.export"), strings::exportDone());
}

// ---- keys -----------------------------------------------------------------------------------------------------------------------------------

bool LibraryOverlay::onAction(const QString& a) {
    const int page = std::max(1, layout().list.height() / std::max(1, layout().rowH) - 1);
    if (a == QLatin1String("up")) moveSelection(-1);
    else if (a == QLatin1String("down")) moveSelection(1);
    else if (a == QLatin1String("pgup")) moveSelection(-page);
    else if (a == QLatin1String("pgdn")) moveSelection(page);
    else if (a == QLatin1String("home")) moveSelection(0, true, 0);
    else if (a == QLatin1String("end")) moveSelection(0, true, deckRowCount() - 1);
    else if (a == QLatin1String("open")) openSelected();
    else if (a == QLatin1String("tab-next")) setTab(tab_ + 1);
    else if (a == QLatin1String("tab-prev")) setTab(tab_ - 1);
    else if (a == QLatin1String("favourite")) toggleFavouriteAt(selected_);
    else if (a == QLatin1String("new")) addNew();
    else if (a == QLatin1String("edit")) editAt(selected_);
    else if (a == QLatin1String("delete")) deleteAt(selected_);
    else if (a == QLatin1String("search")) search_->setFocus(Qt::ShortcutFocusReason);
    else return false;
    return true;
}

bool LibraryOverlay::handleKey(QKeyEvent* e) {
    if (shell::Overlay::handleKey(e)) return true;
    // a printable key with nothing focused starts a search (the letter is not lost)
    if (!(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && !e->text().isEmpty() && e->text().at(0).isPrint() &&
        e->key() != Qt::Key_Space) {
        search_->setFocus(Qt::OtherFocusReason);
        search_->insert(e->text());
        return true;
    }
    return false;
}

void LibraryOverlay::aboutToClose() {
    if (escTracker_) qApp->removeEventFilter(escTracker_);
}

LibraryOverlay::~LibraryOverlay() {
    if (escTracker_) qApp->removeEventFilter(escTracker_);
}

bool LibraryOverlay::eventFilter(QObject* w, QEvent* ev) {
    if (w == search_ && ev->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(ev);
        if (k->modifiers() == Qt::NoModifier || k->modifiers() == Qt::KeypadModifier) {
            if (k->key() == Qt::Key_Down || k->key() == Qt::Key_Up) {
                flushSearch();
                search_->clearFocus();
                setFocus();
                moveSelection(k->key() == Qt::Key_Down ? 0 : 0, true, std::max(0, selected_));
                return true;
            }
            if (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) {
                flushSearch();
                if (selected_ < 0 && deckRowCount() > 0) selected_ = 0;
                openSelected();
                return true;
            }
        }
    }
    return shell::Overlay::eventFilter(w, ev);
}

bool LibraryOverlay::idleCloseBlocked() const { return ui_.overlays && ui_.overlays->isOpen(QStringLiteral("library.editor")); }

bool LibraryOverlay::requestClose() {
    // Only an Esc key press clears the search first (the second Esc closes). F4 / F3, the close button, and opening a deck always close the screen:
    // a deck opened from a search result must not leave the library on top of the slideshow.
    if (escTracker_ && escTracker_->pending && !search_->text().isEmpty()) {
        escTracker_->pending = false;
        search_->clear();
        applyQuery();
        search_->clearFocus();
        return false;
    }
    return true;
}

// ---- mouse ----------------------------------------------------------------------------------------------------------------------------------

void LibraryOverlay::resizeEvent(QResizeEvent*) {
    const Layout l = layout();
    search_->setGeometry(l.search);
    restyleSearch();
    pages_.clear();
    rebuild();
}

void LibraryOverlay::wheelEvent(QWheelEvent* e) {
    const Layout l = layout();
    const int step = std::max(1, l.rowH);
    const int dy = e->angleDelta().y();
    scroll_ -= (dy > 0 ? 1 : dy < 0 ? -1 : 0) * step;
    scroll_ = std::max(0, std::min(scroll_, std::max(0, contentHeight() - l.list.height())));
    queuePageCounts();
    update();
}

void LibraryOverlay::mousePressEvent(QMouseEvent* e) {
    const QPoint pt = e->pos();
    const Layout l = layout();
    search_->clearFocus();
    if (l.close.contains(pt)) {
        if (escTracker_) escTracker_->pending = false;
        emit closeRequested();
        return;
    }
    if (!favouritesOnly_) {
        for (int i = 0; i < kTabCount; ++i)
            if (l.tabs[i].contains(pt)) {
                setTab(i);
                return;
            }
        if (l.add.contains(pt)) {
            addNew();
            return;
        }
        if (l.importBtn.contains(pt)) {
            importFile();
            return;
        }
        if (l.exportBtn.contains(pt)) {
            exportFile();
            return;
        }
        if (today_ && l.todayOpen.isValid() && (l.todayOpen.contains(pt) || l.today.contains(pt))) {
            openToday();
            return;
        }
    }
    if (!l.list.contains(pt)) return;
    int d = 0;
    for (int i = 0; i < items_.size(); ++i) {
        if (items_[i].type != Item::Deck) continue;
        const QRect r = itemRect(i);
        if (r.contains(pt)) {
            selected_ = d;
            const Parts p = parts(r, items_[i].row.customTab >= 0);
            if (p.star.contains(pt)) toggleFavouriteAt(d);
            else if (items_[i].row.customTab >= 0 && p.edit.contains(pt)) editAt(d);
            else if (items_[i].row.customTab >= 0 && p.del.contains(pt)) deleteAt(d);
            else openRow(d);
            update();
            return;
        }
        ++d;
    }
}

// ---- paint ----------------------------------------------------------------------------------------------------------------------------------

void LibraryOverlay::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    const Layout l = layout();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.bgBase);

    const int bodyPx = static_cast<int>(m.textPx(theme::type::kBody));
    auto txt = [&](const QString& s, const QRect& r, const QColor& c, int px, Qt::Alignment al) {
        text::TextStyle st = text::uiStyle(px, c);
        st.align = al;
        const QString e = elided(s, st, r.width());
        shell::drawCentered(&p, e, st, QRectF(r));
    };
    // a button: a filled ground with a lower edge, so it looks pressable; no frame
    auto ground = [&](const QRect& r, const QColor& fill) {
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(r, m.px(theme::radius::kMd), m.px(theme::radius::kMd));
        const int lip = std::max(2, static_cast<int>(m.px(5)));
        const int inset = static_cast<int>(m.px(theme::radius::kMd));
        p.fillRect(QRect(r.left() + inset, r.bottom() - lip + 1, r.width() - 2 * inset, lip), pal.hairlineBright);
    };
    auto button = [&](const QRect& r, const QString& label, bool primary = false) {
        ground(r, primary ? pal.primaryDim : pal.bgSurface);
        txt(label, r.adjusted(8, 0, -8, 0), pal.textPrimary, bodyPx, Qt::AlignHCenter);
    };

    // header
    text::TextStyle ts = text::uiStyle(static_cast<int>(m.textPx(kHeadSize)), pal.textPrimary);
    ts.align = Qt::AlignRight;
    ts.weight = text::kStrong;
    const QString title = favouritesOnly_ ? strings::favouritesTitle() : strings::title();
    const text::LaidText tl = text::layoutText(title, ts, l.title.width(), 1);
    tl.paint(&p, QPointF(l.title.left(), l.title.top() + (l.title.height() - tl.height()) / 2));
    button(l.close, strings::close());

    if (!favouritesOnly_) {
        // no frame round a tab: a quiet line under the strip, and the chosen one in the highlight, bold and underlined
        p.fillRect(QRect(l.tabs[kTabCount - 1].left(), l.tabs[0].bottom() + 1, l.tabs[0].right() - l.tabs[kTabCount - 1].left() + 1, 2), pal.divider);
        for (int i = 0; i < kTabCount; ++i) {
            const bool chosen = i == tab_;
            text::TextStyle st = text::uiStyle(bodyPx, chosen ? pal.accent : pal.textSecondary);
            st.align = Qt::AlignHCenter;
            if (chosen) st.weight = text::kStrong;
            shell::drawCentered(&p, elided(strings::tabName(i), st, l.tabs[i].width()), st, QRectF(l.tabs[i]));
            if (chosen) {
                const int bar = std::max(3, static_cast<int>(m.px(8)));
                p.fillRect(QRect(l.tabs[i].left(), l.tabs[i].bottom() - bar + 1, l.tabs[i].width(), bar), pal.accent);
            }
        }
    }
    // the QLineEdit paints itself; keep its area clear of our fill
    if (today_ && l.today.isValid() && query_.isEmpty() && !favouritesOnly_) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.bgRaised);
        p.drawRoundedRect(l.today, m.px(theme::radius::kLg), m.px(theme::radius::kLg));
        const int pad = static_cast<int>(m.px(24));
        const int small = static_cast<int>(m.textPx(kNoteSize));
        text::TextStyle hs = text::uiStyle(small, pal.accentBright);
        const QString label = strings::todayTitle();
        const int labelW = QFontMetrics(text::makeFont(hs)).horizontalAdvance(label) + pad;
        const QRect labelR(l.today.right() - pad - labelW, l.today.top(), labelW, l.today.height());
        hs.align = Qt::AlignRight;
        const text::LaidText hl = text::layoutText(label, hs, labelR.width(), 1);
        hl.paint(&p, QPointF(labelR.left(), labelR.top() + (labelR.height() - hl.height()) / 2));
        text::TextStyle ns = text::uiStyle(bodyPx, pal.textPrimary);
        ns.align = Qt::AlignRight;
        const QRect nameR(l.todayOpen.right() + pad, l.today.top(), labelR.left() - l.todayOpen.right() - 2 * pad, l.today.height());
        const QString nm = elided(today_->entry.title, ns, nameR.width());
        const text::LaidText nl = text::layoutText(nm, ns, nameR.width(), 1);
        nl.paint(&p, QPointF(nameR.left(), nameR.top() + (nameR.height() - nl.height()) / 2));
        button(l.todayOpen, strings::openLabel(), true);
    }

    // list
    p.save();
    p.setClipRect(l.list);
    if (items_.isEmpty()) {
        const QString msg = !service_->loadProblems().isEmpty() && service_->index().entries().isEmpty()
                                ? strings::libraryUnavailable()
                                : (favouritesOnly_ ? strings::noFavourites() : strings::noResults());
        txt(msg, QRect(l.list.left(), l.list.top() + l.rowH, l.list.width(), l.rowH), pal.textMuted, bodyPx, Qt::AlignHCenter);
    }
    int d = 0;
    for (int i = 0; i < items_.size(); ++i) {
        const QRect r = itemRect(i);
        if (r.bottom() < l.list.top() || r.top() > l.list.bottom()) {
            if (items_[i].type == Item::Deck) ++d;
            continue;
        }
        if (items_[i].type == Item::Header) {
            text::TextStyle hs = text::uiStyle(static_cast<int>(m.textPx(kNoteSize)), pal.accent);
            hs.align = Qt::AlignRight;
            const text::LaidText hl = text::layoutText(items_[i].header, hs, r.width() - 24, 1);
            hl.paint(&p, QPointF(r.left(), r.top() + (r.height() - hl.height()) / 2));
            continue;
        }
        const bool sel = d == selected_;
        const Row& row = items_[i].row;
        p.setPen(Qt::NoPen);
        p.setBrush(sel ? pal.primaryDeep : pal.bgAlt);   // D19: the deep fill, so the row's own texts read on it; the thick bar and the bold title mark the selection
        const QRect rr = r.adjusted(0, 3, 0, -3);
        p.drawRoundedRect(rr, m.px(theme::radius::kMd), m.px(theme::radius::kMd));
        if (sel) {
            const int bar = std::max(6, static_cast<int>(m.px(kFocusBar)));
            p.fillRect(QRect(rr.right() - bar + 1, rr.top(), bar, rr.height()), pal.accentBright);
        }
        const Parts pt = parts(rr, row.customTab >= 0);
        const bool fav = service_->isFavourite(row);
        drawStar(&p, QRectF(pt.star).adjusted(6, 6, -6, -6), fav, fav ? pal.accentBright : sel ? pal.textSecondary : pal.textMuted);
        if (row.customTab >= 0) {
            auto word = [&](const QRect& r, const QString& label, const QColor& ink) {
                ground(r, pal.bgSurface);
                txt(label, r.adjusted(6, 0, -6, 0), ink, bodyPx, Qt::AlignHCenter);
            };
            word(pt.edit, strings::editLabel(), pal.textPrimary);
            word(pt.del, strings::deleteLabel(), pal.dangerText);
        }
        text::TextStyle rs = text::uiStyle(bodyPx, pal.textPrimary);
        rs.align = Qt::AlignRight;
        if (sel) rs.weight = text::kStrong;
        const QString t = elided(row.entry.title, rs, pt.title.width());
        const text::LaidText tl2 = text::layoutText(t, rs, pt.title.width(), 1);
        tl2.paint(&p, QPointF(pt.title.left(), rr.top() + (rr.height() - tl2.height()) / 2));
        if (const auto n = shownPageCount(row); n && *n > 0) {
            text::TextStyle ps = text::uiStyle(static_cast<int>(m.textPx(kNoteSize)), sel ? pal.textSecondary : pal.textMuted);
            ps.align = Qt::AlignLeft;
            const text::LaidText pl = text::layoutText(strings::pages(*n), ps, pt.pages.width(), 1);
            pl.paint(&p, QPointF(pt.pages.left(), rr.top() + (rr.height() - pl.height()) / 2));
        }
        ++d;
    }
    p.restore();

    // the add / import / export buttons share the tabs' row
    if (!favouritesOnly_) {
        button(l.add, strings::addLabel(tab_), true);
        button(l.importBtn, strings::importLabel());
        button(l.exportBtn, strings::exportLabel());
    }
}

}  // namespace mithnah::library
