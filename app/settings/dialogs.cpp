#include "settings/dialogs.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QWheelEvent>

#include <algorithm>

#include "settings/click_guard.h"
#include "settings/kit.h"
#include "security/pin.h"
#include "settings/strings_ar.h"
#include "settings/typing_hint.h"
#include "shell/pin_pad.h"

namespace mithnah::settings {

// ---- ListDialog ------------------------------------------------------------------------------------------------------------------

ListDialog::ListDialog(const QString& id, theme::ThemeController* theme, const QString& title, QWidget* parent)
    : shell::Overlay(id, shell::level::kModal, parent), theme_(theme), title_(title) {
    keys_.add({Qt::Key_Up}, QStringLiteral("up"), QString());
    keys_.add({Qt::Key_Down}, QStringLiteral("down"), QString());
    keys_.add({Qt::Key_Home}, QStringLiteral("home"), QString());
    keys_.add({Qt::Key_End}, QStringLiteral("end"), QString());
    keys_.add({Qt::Key_PageUp}, QStringLiteral("pgup"), QString());
    keys_.add({Qt::Key_PageDown}, QStringLiteral("pgdn"), QString());
    keys_.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("choose"), QString());
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
}

void ListDialog::setTitle(const QString& title) {
    title_ = title;
    update();
}
void ListDialog::setFooter(const QString& footer) {
    footer_ = footer;
    update();
}

void ListDialog::setCancelLabel(const QString& label) {
    cancelLabel_ = label;
    update();
}
QString ListDialog::cancelLabel() const { return cancelLabel_.isEmpty() ? str(Str::Cancel) : cancelLabel_; }

void ListDialog::setItems(const QVector<ListItem>& items, int selected) {
    items_ = items;
    selected_ = items_.isEmpty() ? 0 : std::clamp(selected, 0, static_cast<int>(items_.size()) - 1);
    first_ = 0;
    ensureVisible();
    update();
}

void ListDialog::select(int index) {
    if (items_.isEmpty()) return;
    selected_ = std::clamp(index, 0, static_cast<int>(items_.size()) - 1);
    ensureVisible();
    update();
}

void ListDialog::choose(int index) {
    if (index < 0 || index >= items_.size() || !items_[index].enabled) return;
    selected_ = index;
    const bool close = onChoose ? onChoose(index) : true;
    if (close) {
        chosen_ = true;
        emit closeRequested();
    } else {
        update();
    }
}

bool ListDialog::onAction(const QString& a) {
    const Layout l = computeLayout();
    const int page = std::max(1, l.visibleRows - 1);
    if (a == QLatin1String("up")) select(selected_ - 1);
    else if (a == QLatin1String("down")) select(selected_ + 1);
    else if (a == QLatin1String("home")) select(0);
    else if (a == QLatin1String("end")) select(static_cast<int>(items_.size()) - 1);
    else if (a == QLatin1String("pgup")) select(selected_ - page);
    else if (a == QLatin1String("pgdn")) select(selected_ + page);
    else if (a == QLatin1String("choose")) choose(selected_);
    return true;  // a modal swallows everything else
}

void ListDialog::aboutToClose() {
    if (!chosen_ && onCancel) {
        auto cb = onCancel;
        onCancel = nullptr;
        cb();
    }
}

ListDialog::Layout ListDialog::computeLayout() const {
    const kit::Look look(theme_, window()->size());
    Layout l;
    const int pad = look.px(theme::space::k5);
    const int cardW = std::min(width() - 2 * pad, look.px(1100));
    const int inner = cardW - 2 * pad;
    int y = pad;
    const int titleH = kit::blockHeight(title_, kit::style(look, theme::type::kTitle * 0.75, look.pal.textPrimary, Qt::AlignHCenter), inner);
    l.title = QRect(pad, y, inner, titleH);
    y += titleH;
    const int footerH = kit::blockHeight(footer_, kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter), inner);
    l.footer = QRect(pad, y, inner, footerH);
    y += footerH + pad / 2;
    l.rowHeight = kit::linePitch(look, 36) + look.px(12);
    const int buttonH = kit::linePitch(look, theme::type::kBody) + look.px(24);
    const int maxCardH = height() - 2 * look.px(theme::space::k4);
    const int roomForList = maxCardH - y - buttonH - pad - pad / 2;
    l.visibleRows = std::max(1, std::min(static_cast<int>(items_.size()), roomForList / l.rowHeight));
    if (items_.isEmpty()) l.visibleRows = 0;
    const int listH = l.visibleRows * l.rowHeight;
    l.list = QRect(pad, y, inner, listH);
    y += listH + pad / 2;
    l.cancel = QRect(pad + inner / 4, y, inner / 2, buttonH);
    y += buttonH + pad;
    l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
    return l;
}

QRect ListDialog::rowRect(int index) const {
    const Layout l = computeLayout();
    if (index < first_ || index >= first_ + l.visibleRows || index >= items_.size()) return QRect();
    return QRect(l.list.left(), l.list.top() + (index - first_) * l.rowHeight, l.list.width(), l.rowHeight).translated(l.card.topLeft());
}

QRect ListDialog::cancelRect() const {
    const Layout l = computeLayout();
    return l.cancel.translated(l.card.topLeft());
}

void ListDialog::ensureVisible() {
    if (items_.isEmpty() || width() <= 0) return;
    const Layout l = computeLayout();
    if (l.visibleRows <= 0) return;
    if (selected_ < first_) first_ = selected_;
    if (selected_ >= first_ + l.visibleRows) first_ = selected_ - l.visibleRows + 1;
    first_ = std::clamp(first_, 0, std::max(0, static_cast<int>(items_.size()) - l.visibleRows));
}

void ListDialog::resizeEvent(QResizeEvent*) { ensureVisible(); }

void ListDialog::paintEvent(QPaintEvent*) {
    if (!painted_) {
        painted_ = true;
        paintedAtMs_ = guard::nowMs();
    }
    const kit::Look look(theme_, window()->size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.fillRect(rect(), look.pal.scrim);
    kit::drawCard(&p, look, l.card);
    const QPoint o = l.card.topLeft();
    kit::drawBlock(&p, l.title.translated(o), title_, kit::style(look, theme::type::kTitle * 0.75, look.pal.textPrimary, Qt::AlignHCenter));
    kit::drawBlock(&p, l.footer.translated(o), footer_, kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter));
    const int pad = look.px(12);
    for (int i = 0; i < l.visibleRows; ++i) {
        const int idx = first_ + i;
        if (idx >= items_.size()) break;
        const ListItem& it = items_[idx];
        const QRect r = QRect(l.list.left(), l.list.top() + i * l.rowHeight, l.list.width(), l.rowHeight).translated(o);
        if (idx == selected_) {
            p.setPen(Qt::NoPen);
            p.setBrush(look.pal.bgSurface);
            p.drawRoundedRect(r.adjusted(0, 2, 0, -2), look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
            kit::drawFocusRing(&p, look, r.adjusted(0, 2, 0, -2));
        }
        const QColor c = !it.enabled ? look.pal.textFaint : it.danger ? look.pal.dangerText : look.pal.textPrimary;
        const int detailW = it.detail.isEmpty() ? 0 : r.width() / 3;
        kit::drawLine(&p, QRect(r.left() + pad + detailW, r.top(), r.width() - 2 * pad - detailW, r.height()), it.label,
                      kit::style(look, 36, c, Qt::AlignRight));
        if (detailW) kit::drawLine(&p, QRect(r.left() + pad, r.top(), detailW, r.height()), it.detail, kit::style(look, 28, look.pal.textMuted, Qt::AlignLeft));
    }
    kit::drawButton(&p, look, l.cancel.translated(o), cancelLabel(), kit::ButtonKind::Normal, false);
}

void ListDialog::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    const QPoint pt = e->pos() - l.card.topLeft();
    if (l.cancel.contains(pt)) {
        emit closeRequested();
        return;
    }
    if (l.list.contains(pt)) {
        // The second press of a double click that opened the list lands on whatever row is under the finger: a row is not pressed before the list has been
        // seen for kClickGuardMs, counted from its first paint (a slow PC draws it late).
        if (!painted_ || guard::nowMs() - paintedAtMs_ < kClickGuardMs) return;
        const int idx = first_ + (pt.y() - l.list.top()) / std::max(1, l.rowHeight);
        if (idx >= 0 && idx < items_.size()) choose(idx);
    }
}

void ListDialog::wheelEvent(QWheelEvent* e) {
    const int steps = e->angleDelta().y() / 120;
    if (steps != 0) select(selected_ - steps);
    e->accept();
}

// ---- TextDialog ------------------------------------------------------------------------------------------------------------------

namespace {
/// Lines `s` takes in a block `width` wide (0 for nothing).
int linesOf(const QString& s, const text::TextStyle& st, int width) {
    if (s.isEmpty() || width <= 0) return 0;
    return text::layoutText(s, st, width).lineCount();
}
}  // namespace

TextDialog::TextDialog(const QString& id, theme::ThemeController* theme, const QString& title, const QString& hint, const QString& initial,
                       int maxChars, QWidget* parent)
    : shell::Overlay(id, shell::level::kModal, parent),
      theme_(theme),
      title_(title),
      hint_(hint),
      seen_(initial),
      maxChars_(maxChars),
      edit_(new kit::LineEdit(initial, this)) {
    edit_->setMaxLength(maxChars);
    edit_->setFrame(false);
    edit_->setLayoutDirection(Qt::RightToLeft);
    edit_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(edit_, &QLineEdit::returnPressed, this, [this] { submit(); });
    connect(edit_, &QLineEdit::textChanged, this, [this] {
        // what was refused is not what is typed now; the limit line and the Latin-letters hint follow the text too. The «changed meanwhile» sentence stays
        // until «حفظ» or «إلغاء» (ruling 796): it is about the phone's text, not about what is typed.
        if (error_ != str(Str::TextChanged)) error_.clear();
        update();
    });
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
    placeEdit();
}

void TextDialog::setHintLatin(const QString& hint) {
    hintLatin_ = hint;
    update();
}

QString TextDialog::shownHint() const {
    return !hintLatin_.isEmpty() && typing::latinWithoutArabic(edit_->text()) ? hintLatin_ : hint_;
}

QString TextDialog::message() const {
    if (!error_.isEmpty()) return error_;
    return typing::atLimit(edit_->text(), maxChars_) ? str(Str::LimitReached) : QString();   // said at the limit and not before (ruling 645)
}

void TextDialog::submit() {
    const QString v = edit_->text().trimmed();
    // A refused text keeps the dialog and the text, and says why beside the field (ruling 645); nothing is closed and nothing reaches the 6001 toast.
    const auto refuse = [this](const QString& why) {
        error_ = why;
        update();
    };
    if (validate) {
        const QString err = validate(v);
        if (!err.isEmpty()) return refuse(err);
    }
    switch (typing::check(v)) {
        case typing::Problem::Empty:
            if (!emptyMessage_.isEmpty()) return refuse(emptyMessage_);
            break;
        case typing::Problem::BadChars: return refuse(str(Str::TextBadChars));
        case typing::Problem::NoLetter: return refuse(str(Str::TextNoLetter));
        case typing::Problem::None: break;
    }
    // Written from a phone while this was typed: the save says so and keeps the text, and remembers the phone's text it showed; the next save replaces it. A
    // second change by a phone after that warns again (rulings 662, 796). Typing does not disarm it.
    if (liveText) {
        const QString now = liveText();
        if (now != seen_ && now != v) {
            seen_ = now;
            return refuse(str(Str::TextChanged));
        }
    }
    if (onSubmit) {
        if (!onSubmit(v)) return;   // refused by the setting: the dialog stays, the text stays
    } else if (onAccept) {
        onAccept(v);
    }
    accepted_ = true;
    emit closeRequested();
}

void TextDialog::aboutToClose() {
    if (!accepted_ && onCancel) {
        auto cb = onCancel;
        onCancel = nullptr;
        cb();
    }
}

TextDialog::Layout TextDialog::computeLayout() const {
    const kit::Look look(theme_, window()->size());
    Layout l;
    const int pad = look.px(theme::space::k5);
    const int cardW = std::min(width() - 2 * pad, look.px(1100));
    const int inner = cardW - 2 * pad;
    const text::TextStyle titleStyle = kit::style(look, theme::type::kTitle * 0.75, look.pal.textPrimary, Qt::AlignHCenter);
    const text::TextStyle smallStyle = kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter);
    const int pitch = kit::linePitch(look, theme::type::kSmall);
    const int titleH = kit::blockHeight(title_, titleStyle, inner);
    const QString msg = message();
    const int fieldH = kit::linePitch(look, 40) + look.px(16);
    const int bh = kit::linePitch(look, theme::type::kBody) + look.px(24);
    // Ruling 663: the dialog measures itself. What is never cut: the title, the field, the message and the two buttons. What goes, from its last line: the hint.
    // Ruling 793: «حفظ» and «إلغاء» do not move when a message comes or goes, at any size. The hint and the message share one region of small lines.
    //   - Where the whole hint fits with two lines kept free for a message, those two lines are kept free always (slotReserved): the region is hint + 2.
    //   - Where it does not, the region is what ruling 663 gives the hint with no message (the whole hint if it fits, else its first lines), and a message takes
    //     its own lines out of the hint's, so the card stays as tall as it was.
    //   A message longer than the room it has pushes the hint out first, and only then the card grows.
    // The hint's room is the longer of its two forms (the Latin-letters line may be longer), so the field does not jump while typing.
    const int fixed0 = pad + titleH + pad / 2 + fieldH + pad / 2 + bh + pad;
    constexpr int kSlotLines = 2;
    l.hintLinesFull = std::max(linesOf(hint_, smallStyle, inner), linesOf(hintLatin_, smallStyle, inner));
    l.messageLines = linesOf(msg, smallStyle, inner);
    l.slotReserved = pitch > 0 && fixed0 + (kSlotLines + l.hintLinesFull) * pitch <= height();
    int region = l.slotReserved ? l.hintLinesFull + kSlotLines : l.hintLinesFull;   // lines of hint and message together, at rest
    while (!l.slotReserved && region > 0 && pitch > 0 && fixed0 + region * pitch > height()) --region;
    const int taken = std::max(l.messageLines, l.slotReserved ? kSlotLines : 0);     // lines the place of the message takes
    const int room = std::max(0, std::min(l.hintLinesFull, region - taken));
    l.hintLines = std::min(room, linesOf(shownHint(), smallStyle, inner));
    const int msgH = taken * pitch;
    int y = pad;
    l.title = QRect(pad, y, inner, titleH);
    y += titleH;
    l.hint = QRect(pad, y, inner, room * pitch);
    y += room * pitch;
    y += pad / 2;
    l.field = QRect(pad, y, inner, fieldH);
    y += fieldH;
    l.error = QRect(pad, y, inner, msgH);
    y += msgH;
    y += pad / 2;
    const int bw = (inner - pad) / 2;
    l.cancel = QRect(pad + inner - bw, y, bw, bh);  // RTL: cancel at the right
    l.save = QRect(pad, y, bw, bh);
    y += bh + pad;
    l.card = QRect((width() - cardW) / 2, std::max(0, std::min((height() - y) / 3, height() - y)), cardW, y);
    return l;
}

TextDialog::Geometry TextDialog::measured() const {
    const Layout l = computeLayout();
    Geometry g;
    const QPoint o = l.card.topLeft();
    g.card = l.card;
    g.field = l.field.translated(o);
    g.save = l.save.translated(o);
    g.cancel = l.cancel.translated(o);
    g.hintLines = l.hintLines;
    g.hintLinesFull = l.hintLinesFull;
    g.messageLines = l.messageLines;
    g.slotReserved = l.slotReserved;
    return g;
}

void TextDialog::placeEdit() {
    if (width() <= 0) return;
    const kit::Look look(theme_, window()->size());
    const Layout l = computeLayout();
    edit_->setFont(text::makeFont(kit::style(look, 40, look.pal.textPrimary)));
    QPalette pal = edit_->palette();
    pal.setColor(QPalette::Base, look.pal.bgInset);
    pal.setColor(QPalette::Text, look.pal.textPrimary);
    pal.setColor(QPalette::Highlight, look.pal.primaryDim);
    pal.setColor(QPalette::HighlightedText, look.pal.textPrimary);
    edit_->setPalette(pal);
    edit_->setGeometry(l.field.translated(l.card.topLeft()).adjusted(look.px(10), look.px(4), -look.px(10), -look.px(4)));
}

void TextDialog::resizeEvent(QResizeEvent*) { placeEdit(); }

void TextDialog::focusInEvent(QFocusEvent*) { edit_->setFocus(Qt::OtherFocusReason); }  // the overlay manager focuses the overlay: pass it on

void TextDialog::showEvent(QShowEvent*) {
    placeEdit();
    edit_->setFocus(Qt::OtherFocusReason);
    edit_->selectAll();
}

void TextDialog::paintEvent(QPaintEvent*) {
    const kit::Look look(theme_, window()->size());
    const Layout l = computeLayout();
    placeEdit();
    QPainter p(this);
    p.fillRect(rect(), look.pal.scrim);
    kit::drawCard(&p, look, l.card);
    const QPoint o = l.card.topLeft();
    kit::drawBlock(&p, l.title.translated(o), title_, kit::style(look, theme::type::kTitle * 0.75, look.pal.textPrimary, Qt::AlignHCenter));
    if (l.hintLines > 0) {   // the hint loses lines from its last line when the window is too small for all of it (ruling 663)
        const text::LaidText hint = text::layoutText(shownHint(), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter), l.hint.width(), l.hintLines);
        hint.paint(&p, l.hint.translated(o).topLeft());
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(look.pal.bgInset);
    p.setPen(QPen(edit_->hasFocus() ? look.pal.accentBright : look.pal.hairlineBright, 3));
    p.drawRoundedRect(l.field.translated(o), look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
    kit::drawBlock(&p, l.error.translated(o), message(), kit::style(look, theme::type::kSmall, error_.isEmpty() ? look.pal.textPrimary : look.pal.dangerText, Qt::AlignHCenter));
    kit::drawButton(&p, look, l.cancel.translated(o), str(Str::Cancel), kit::ButtonKind::Normal, false);
    kit::drawButton(&p, look, l.save.translated(o), str(Str::Save), kit::ButtonKind::Primary, false);
}

void TextDialog::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    const QPoint pt = e->pos() - l.card.topLeft();
    if (l.cancel.contains(pt)) emit closeRequested();
    else if (l.save.contains(pt)) submit();
    else edit_->setFocus(Qt::MouseFocusReason);
}

// ---- PinFlowDialog ---------------------------------------------------------------------------------------------------------------

PinFlowDialog::PinFlowDialog(security::SecretsStore* secrets, theme::ThemeController* theme, PinFlow::Kind kind, QWidget* parent, const QString& supportContact)
    : shell::Overlay(dialog_ids::kPin, shell::level::kModal, parent), secrets_(secrets), flow_(secrets, kind, supportContact), panel_(new PinEntryPanel(theme, this)) {
    connect(panel_, &PinEntryPanel::submitted, this, [this](const QString& pin) { submit(pin); });
    connect(panel_, &PinEntryPanel::cancelled, this, [this] { emit closeRequested(); });
    connect(panel_, &PinEntryPanel::retryRequested, this, [this] { emit closeRequested(); });
    refresh();
}

void PinFlowDialog::resizeEvent(QResizeEvent*) { panel_->setGeometry(rect()); }

void PinFlowDialog::refresh() {
    panel_->setGeometry(rect());
    panel_->clearPin();
    const PinFlow::Stage st = flow_.stage();
    QString title, text;
    switch (st) {
        case PinFlow::Stage::Current:
            title = flow_.kind() == PinFlow::Kind::Clear ? str(Str::FlowClearTitle) : str(Str::FlowCurrentTitle);
            text = flow_.kind() == PinFlow::Kind::Clear ? str(Str::FlowClearText) : str(Str::FlowCurrentText);
            break;
        case PinFlow::Stage::New:
            title = flow_.kind() == PinFlow::Kind::Set ? str(Str::FlowSetTitle) : str(Str::FlowNewTitle);
            text = str(Str::FlowNewText);
            break;
        case PinFlow::Stage::Confirm:
            title = str(Str::FlowConfirmTitle);
            text = str(Str::FlowConfirmText);
            break;
        case PinFlow::Stage::Done:
        case PinFlow::Stage::Failed:
            title = str(Str::PinHeader);
            break;
    }
    panel_->setTexts(title, text, str(Str::GateHint));
    panel_->setMessage(flow_.message());
    panel_->setPrimaryLabel(st == PinFlow::Stage::Confirm ? str(Str::Save) : str(Str::Next));
    panel_->setMode(st == PinFlow::Stage::Failed ? PinEntryPanel::Mode::Unavailable : PinEntryPanel::Mode::Entry);
}

void PinFlowDialog::submit(const QString& pin) {
    if (panel_->checking() || flow_.checking()) return;   // one check at a time
    // Whatever takes long (the check of the current PIN, the set/change and the clear: all on a PinWorker, PBKDF2 off this thread) starts
    // only after "checking" has been painted and stays up until the answer. Typing the first digits of a step takes no time and shows nothing.
    const PinFlow::Stage before = flow_.stage();
    const bool slow = before == PinFlow::Stage::Current || before == PinFlow::Stage::Confirm;
    if (slow && shell::PinPad::normalizeDigits(pin).size() >= security::kPinMinDigits) panel_->setChecking(true);
    QPointer<PinFlowDialog> self(this);
    flow_.submitAsync(pin, [self](PinFlow::Stage st) {
        if (self) self->stageDone(st);
    });
}

void PinFlowDialog::stageDone(PinFlow::Stage st) {
    panel_->setChecking(false);
    if (flow_.finished()) {
        if (!reported_ && onFinished) {
            reported_ = true;
            onFinished(st, st == PinFlow::Stage::Done ? flow_.doneText() : flow_.message());
        }
        if (st == PinFlow::Stage::Done) {
            emit closeRequested();
            return;
        }
    }
    refresh();
}

void PinFlowDialog::aboutToClose() {
    flow_.cancel();
    panel_->setChecking(false);
}

bool PinFlowDialog::handleKey(QKeyEvent* e) {
    panel_->handleKey(e);
    return true;  // modal: nothing else gets a key
}

}  // namespace mithnah::settings
