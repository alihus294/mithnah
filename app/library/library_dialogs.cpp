#include "library/library_dialogs.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <iterator>

#include "library/strings_ar.h"
#include "shell/error_presenter.h"
#include "shell/paint_util.h"
#include "text/text_style.h"

namespace mithnah::library {

namespace {
// The sizes of these dialogs (design px at 1920x1080).
constexpr double kEditorHead = 48;   // the editor's title
constexpr double kNoteSize = 32;     // field labels, the line under the body
text::TextStyle strong(text::TextStyle st) {
    st.weight = text::kStrong;
    return st;
}
}  // namespace

// --- ConfirmOverlay ----------------------------------------------------------------------------------------------------------------------

ConfirmOverlay::ConfirmOverlay(theme::ThemeController* theme, const QString& title, const QString& text, const QString& confirmLabel,
                               std::function<void()> onConfirm, QWidget* parent)
    : shell::Overlay(QStringLiteral("library.confirm"), shell::level::kModal, parent),
      theme_(theme),
      title_(title),
      text_(text),
      confirmLabel_(confirmLabel),
      onConfirm_(std::move(onConfirm)) {
    // RTL: the first button (cancel) is at the right, the second at the left, as in the quit dialog
    keys_.add({Qt::Key_Left}, QStringLiteral("select-confirm"), QStringLiteral("اختيار زر الحذف"));
    keys_.add({Qt::Key_Right}, QStringLiteral("select-cancel"), QStringLiteral("اختيار زر الإلغاء"));
    keys_.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("activate"), QStringLiteral("تنفيذ الزر المحدّد"));
}

bool ConfirmOverlay::onAction(const QString& a) {
    if (a == QLatin1String("select-confirm")) confirmSelected_ = true;
    else if (a == QLatin1String("select-cancel")) confirmSelected_ = false;
    else if (a == QLatin1String("activate")) {
        activate();
        return true;
    }
    update();
    return true;
}

void ConfirmOverlay::activate() {
    if (done_) return;
    done_ = true;
    if (confirmSelected_ && onConfirm_) onConfirm_();
    emit closeRequested();
}

ConfirmOverlay::Layout ConfirmOverlay::layout() const {
    const theme::Metrics m = theme_->metrics(size());
    const theme::Palette& pal = theme_->palette();
    Layout l;
    const int pad = static_cast<int>(m.px(theme::space::k6));
    const int cardW = std::min(width() - 2 * pad, static_cast<int>(m.px(1200)));
    const int inner = cardW - 2 * pad;
    int y = pad;
    const int th = static_cast<int>(shell::measureTextBlock(title_, strong(text::uiStyle(static_cast<int>(m.textPx(theme::type::kTitle)), pal.textPrimary)), inner));
    l.title = QRect(pad, y, inner, th);
    y += th + pad / 2;
    const int bh = static_cast<int>(shell::measureTextBlock(text_, text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)), pal.textSecondary), inner));
    l.body = QRect(pad, y, inner, bh);
    y += bh + pad;
    const int btnH = static_cast<int>(m.px(110));
    const int bw = (inner - pad) / 2;
    l.cancel = QRect(pad + inner - bw, y, bw, btnH);
    l.confirm = QRect(pad, y, bw, btnH);
    y += btnH + pad;
    l.card = QRect((width() - cardW) / 2, std::max(0, (height() - y) / 2), cardW, y);
    return l;
}

QRect ConfirmOverlay::confirmRect() const {
    const Layout l = layout();
    return l.confirm.translated(l.card.topLeft());
}
QRect ConfirmOverlay::cancelRect() const {
    const Layout l = layout();
    return l.cancel.translated(l.card.topLeft());
}

void ConfirmOverlay::mousePressEvent(QMouseEvent* e) {
    if (confirmRect().contains(e->pos())) {
        confirmSelected_ = true;
        activate();
    } else if (cancelRect().contains(e->pos())) {
        confirmSelected_ = false;
        activate();
    }
}

void ConfirmOverlay::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    const Layout l = layout();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.scrim);
    p.setBrush(pal.bgRaised);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(l.card, m.px(theme::radius::kXl), m.px(theme::radius::kXl));
    const QPoint o = l.card.topLeft();
    const text::TextStyle ts = strong(text::uiStyle(static_cast<int>(m.textPx(theme::type::kTitle)), pal.textPrimary));
    shell::drawTextBlock(&p, title_, ts, QRectF(l.title).translated(o));
    text::TextStyle bs = text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)), pal.textSecondary);
    shell::drawTextBlock(&p, text_, bs, QRectF(l.body).translated(o));
    auto button = [&](const QRect& r, const QString& label, bool danger, bool selected) {
        const QRect rr = r.translated(o);
        // a filled ground; the focused one has the thick ring in the highlight and its word in bold
        p.setPen(selected ? QPen(pal.accentBright, std::max(4.0, m.px(7))) : QPen(pal.hairline, 1));
        p.setBrush(danger ? pal.danger : selected ? pal.primaryDeep : pal.bgSurface);
        p.drawRoundedRect(rr, m.px(theme::radius::kMd), m.px(theme::radius::kMd));
        const text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(theme::type::kBody)), pal.textPrimary);
        shell::drawCentered(&p, label, selected ? strong(st) : st, QRectF(rr));
    };
    button(l.cancel, strings::cancel(), false, !confirmSelected_);
    button(l.confirm, confirmLabel_, true, confirmSelected_);
}

// --- CustomEditorOverlay -----------------------------------------------------------------------------------------------------------------

CustomEditorOverlay::CustomEditorOverlay(theme::ThemeController* theme, int tab, const content::CustomItem* existing, SaveFn save, QWidget* parent,
                                         shell::OverlayManager* overlays)
    : shell::Overlay(QStringLiteral("library.editor"), shell::level::kModal, parent),
      theme_(theme),
      tab_(tab),
      isNew_(existing == nullptr),
      save_(std::move(save)),
      overlays_(overlays),
      title_(new QLineEdit(this)),
      source_(new QLineEdit(this)),
      body_(new QPlainTextEdit(this)),
      saveBtn_(new QPushButton(strings::save(), this)),
      cancelBtn_(new QPushButton(strings::cancel(), this)) {
    setLayoutDirection(Qt::RightToLeft);
    title_->setMaxLength(content::kTitleMax);
    source_->setMaxLength(content::kSourceMax);
    body_->setTabChangesFocus(true);
    {   // the text itself runs right to left and starts at the right edge (layoutDirection alone leaves the document's paragraphs left-aligned)
        QTextOption opt = body_->document()->defaultTextOption();
        opt.setTextDirection(Qt::RightToLeft);
        opt.setAlignment(Qt::AlignRight | Qt::AlignAbsolute);
        body_->document()->setDefaultTextOption(opt);
    }
    if (existing) {
        title_->setText(existing->title);
        source_->setText(existing->source);
        body_->setPlainText(existing->body);
    }
    initialTitle_ = title_->text();
    initialSource_ = source_->text();
    initialBody_ = body_->toPlainText();
    for (QWidget* w : {static_cast<QWidget*>(title_), static_cast<QWidget*>(source_), static_cast<QWidget*>(body_)}) {
        w->setLayoutDirection(Qt::RightToLeft);
        w->installEventFilter(this);
    }
    connect(title_, &QLineEdit::textChanged, this, [this] { refresh(); });
    connect(source_, &QLineEdit::textChanged, this, [this] { refresh(); });
    connect(body_, &QPlainTextEdit::textChanged, this, [this] { refresh(); });
    connect(saveBtn_, &QPushButton::clicked, this, [this] { submit(); });
    connect(cancelBtn_, &QPushButton::clicked, this, [this] { emit closeRequested(); });
    style();
    refresh();
}

void CustomEditorOverlay::style() {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size().isEmpty() ? QSize(1280, 720) : size());
    const int px = static_cast<int>(m.textPx(theme::type::kBody));
    const QFont f = text::makeFont(text::uiStyle(px));
    for (QWidget* w : {static_cast<QWidget*>(title_), static_cast<QWidget*>(source_), static_cast<QWidget*>(body_), static_cast<QWidget*>(saveBtn_),
                       static_cast<QWidget*>(cancelBtn_)})
        w->setFont(f);
    auto css = [](const QColor& c) { return c.name(QColor::HexRgb); };
    setStyleSheet(QStringLiteral("QLineEdit, QPlainTextEdit { background: %1; color: %2; border: 2px solid %3; border-radius: 12px; padding: 6px 14px; "
                                 "selection-background-color: %4; selection-color: %1; }"
                                 "QPushButton { background: %5; color: %2; border: 2px solid %3; border-radius: 12px; padding: 6px 24px; }"
                                 "QPushButton:focus { border: 4px solid %6; }"
                                 "QPushButton:disabled { color: %7; background: transparent; }")
                      .arg(css(pal.bgInset), css(pal.textPrimary), css(pal.hairlineBright), css(pal.accent), css(pal.bgSurface), css(pal.accentBright),
                           css(pal.textFaint)));
}

void CustomEditorOverlay::showEvent(QShowEvent*) {
    style();
    relayout();
    title_->setFocus(Qt::OtherFocusReason);
}

bool CustomEditorOverlay::canSave() const {
    return !title_->text().trimmed().isEmpty() && !body_->toPlainText().trimmed().isEmpty() && body_->toPlainText().size() <= content::kBodyMax;
}

bool CustomEditorOverlay::hasUnsavedText() const {
    return title_->text() != initialTitle_ || source_->text() != initialSource_ || body_->toPlainText() != initialBody_;
}

QString CustomEditorOverlay::statusLine() const {
    if (!error_.isEmpty()) return error_;
    const int n = body_->toPlainText().size();
    // UX-D1: the title with the counter, then the hint («اختصر النص ...»); the person mends it here, so no support lines
    if (n > content::kBodyMax)
        return shell::ErrorPresenter::panelText(content::kErrBodyTooLong, shell::ErrorPresenter::Help::OnTheSpot, QString(), strings::bodyCounter(n, content::kBodyMax));
    return strings::bodyCounter(n, content::kBodyMax);
}

bool CustomEditorOverlay::statusHasHint() const { return statusLine().contains(QLatin1Char('\n')); }

void CustomEditorOverlay::setSupportContact(const QString& supportContact) {
    supportContact_ = supportContact;
    if (!error_.isEmpty()) update();
}

void CustomEditorOverlay::refresh() {
    error_.clear();
    saveBtn_->setEnabled(canSave());
    if (!size().isEmpty()) relayout();   // the status line may have grown or shrunk by a hint
    update();
}

bool CustomEditorOverlay::submit() {
    if (!canSave()) return false;
    const common::Status s = save_ ? save_(title_->text(), source_->text(), body_->toPlainText()) : common::Status::success();
    if (!s.ok()) {
        // UX-D1: the title and the hint. What the person mends in the dialog (an empty or too long field, a full list) says no more; anything else (the library
        // is not loaded, the store cannot write) is not his to mend, so the support code and whom to call follow.
        static const char* const mended[] = {content::kErrTitleEmpty, content::kErrTitleTooLong, content::kErrSourceTooLong, content::kErrBodyEmpty,
                                             content::kErrBodyTooLong, content::kErrTabFull};
        const bool mend = std::find_if(std::begin(mended), std::end(mended), [&](const char* c) { return s.error().code == c; }) != std::end(mended);
        if (s.error().code == content::kErrItemInvalid) {   // the catalogue speaks of a file, the editor has none: its own words, mended at the spot
            error_ = strings::editorBadCharTitle() + QLatin1Char('\n') + strings::editorBadCharHint();
        } else if (s.error().code == content::kErrNotFound) {   // the catalogue says «حدّث القائمة», which this screen has no button for
            error_ = strings::editorGoneTitle() + QLatin1Char('\n') + strings::editorGoneHint();
        } else {
            error_ = shell::ErrorPresenter::panelText(s.error().code, mend ? shell::ErrorPresenter::Help::OnTheSpot : shell::ErrorPresenter::Help::CallSupport, supportContact_);
        }
        relayout();
        update();
        return false;
    }
    closeAnyway_ = true;   // saved: nothing left to lose
    emit closeRequested();
    return true;
}

bool CustomEditorOverlay::requestClose() {
    if (closeAnyway_ || !hasUnsavedText() || !overlays_) return true;
    // Ruling 167: half-typed text is not thrown away by one stray Esc. The question's default answer is "no" (its focus), and it closes only itself.
    auto* ask = new ConfirmOverlay(theme_, strings::discardTitle(), strings::discardText(), strings::discardYes(),
                                   [this] {
                                       closeAnyway_ = true;
                                       emit closeRequested();
                                   },
                                   parentWidget());
    overlays_->open(ask);
    return false;
}

bool CustomEditorOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(event);
        if ((k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && (k->modifiers() & Qt::ControlModifier)) {
            submit();
            return true;
        }
        if (watched == title_ && (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter)) {
            source_->setFocus();
            return true;
        }
    }
    return Overlay::eventFilter(watched, event);
}

void CustomEditorOverlay::relayout() {
    // Heights follow the text size (about 1.9 em per control or label), see LibraryOverlay::layout().
    const theme::Metrics m = theme_->metrics(size());
    const int bodyPx = static_cast<int>(m.textPx(theme::type::kBody));
    const int smallPx = static_cast<int>(m.textPx(kNoteSize));
    const int pad = static_cast<int>(m.px(20));
    const int gap = static_cast<int>(m.px(10));
    const int labelH = static_cast<int>(std::lround(smallPx * 1.8));
    const int fieldH = static_cast<int>(std::lround(bodyPx * 1.9));
    const int headH = static_cast<int>(std::lround(m.textPx(kEditorHead) * 1.8));
    const int cardW = std::min(width() - 2 * pad, static_cast<int>(m.px(1500)));
    const int inner = cardW - 2 * pad;
    // The line under the body is one line (the counter) until an error stands there with its hint (UX-D1): then it is as many lines as the words need, over the
    // whole width (the note «لم يُحفظ بعد» gives way for as long as the error is up), and the card takes the extra height from the window's, then the field
    // from what is still short.
    const bool tall = statusHasHint();
    const int topPart = pad + headH + labelH + fieldH + gap + labelH + fieldH + gap + labelH;   // from the card's top to the body field
    const int bodyFloor = static_cast<int>(m.px(100));
    auto heightOf = [&](const QString& s) {
        text::TextStyle st = text::uiStyle(smallPx, QColor());
        st.align = Qt::AlignRight;
        return std::max(labelH, static_cast<int>(std::ceil(text::layoutText(s, st, inner).height())));
    };
    int statusH = labelH;
    shownStatus_ = statusLine();
    if (tall) {
        // Paragraphs leave from the end (the support lines, then the hint) until the body field still has its floor; the first paragraph, the title, stays.
        QStringList paragraphs = statusLine().split(QLatin1Char('\n'));
        for (;;) {
            shownStatus_ = paragraphs.join(QLatin1Char('\n'));
            statusH = heightOf(shownStatus_);
            const int cardHere = std::min(height() - pad, static_cast<int>(m.px(980)) + (statusH - labelH));
            const int bodyHere = cardHere - 1 - topPart - statusH - gap - fieldH - pad;
            if (bodyHere >= bodyFloor || paragraphs.size() <= 1) break;
            paragraphs.removeLast();
        }
    }
    const int cardH = std::min(height() - pad, static_cast<int>(m.px(980)) + (statusH - labelH));
    card_ = QRect((width() - cardW) / 2, (height() - cardH) / 2, cardW, cardH);
    const int x = card_.left() + pad;
    int y = card_.top() + pad;
    heading_ = QRect(x, y, inner, headH);
    y += headH;
    titleLabel_ = QRect(x, y, inner, labelH);
    y += labelH;
    title_->setGeometry(x, y, inner, fieldH);
    y += fieldH + gap;
    sourceLabel_ = QRect(x, y, inner, labelH);
    y += labelH;
    source_->setGeometry(x, y, inner, fieldH);
    y += fieldH + gap;
    bodyLabel_ = QRect(x, y, inner, labelH);
    y += labelH;
    const int btnH = fieldH;
    const int bottom = card_.bottom() - pad - btnH;
    const int counterH = statusH;
    const int bodyH = std::max(static_cast<int>(m.px(100)), bottom - counterH - y - gap);
    body_->setGeometry(x, y, inner, bodyH);
    y += bodyH;
    // the plain "not saved yet" line sits at the left end of the counter's row (the counter is right-aligned and short)
    const int unsavedW = tall ? 0 : std::min(inner / 3, static_cast<int>(m.px(280)));
    unsaved_ = QRect(x, y, unsavedW, counterH);
    counter_ = QRect(x + (tall ? 0 : unsavedW + gap), y, inner - (tall ? 0 : unsavedW + gap), counterH);
    const int bw = static_cast<int>(m.px(260));
    saveBtn_->setGeometry(x + inner - bw, bottom, bw, btnH);                 // RTL: the main button at the start (right)
    cancelBtn_->setGeometry(x + inner - 2 * bw - gap, bottom, bw, btnH);
}

void CustomEditorOverlay::resizeEvent(QResizeEvent*) {
    style();
    relayout();
}

void CustomEditorOverlay::paintEvent(QPaintEvent*) {
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), pal.scrim);
    p.setBrush(pal.bgRaised);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(card_, m.px(theme::radius::kXl), m.px(theme::radius::kXl));
    auto label = [&](const QRect& r, const QString& s, const QColor& c, double design, bool head = false) {
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(design)), c);
        st.align = Qt::AlignRight;
        if (head) st.weight = text::kStrong;
        const text::LaidText t = text::layoutText(s, st, r.width(), 1);
        t.paint(&p, QPointF(r.left(), r.top() + (r.height() - t.height()) / 2));
    };
    label(heading_, isNew_ ? strings::editorTitleNew(tab_) : strings::editorTitleEdit(tab_), pal.textPrimary, kEditorHead, true);
    label(titleLabel_, strings::fieldTitle(), pal.textSecondary, kNoteSize);
    label(sourceLabel_, strings::fieldSource(), pal.textSecondary, kNoteSize);
    label(bodyLabel_, strings::fieldBody(), pal.textSecondary, kNoteSize);
    const bool warn = !error_.isEmpty() || body_->toPlainText().size() >= kBodyWarnAt;
    if (statusHasHint()) {   // the error and its hint: as many lines as they need (relayout made the room)
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(kNoteSize)), pal.dangerText);
        st.align = Qt::AlignRight;
        text::layoutText(shownStatus(), st, counter_.width()).paint(&p, QPointF(counter_.left(), counter_.top()));
    } else {
        label(counter_, statusLine(), warn ? pal.dangerText : pal.textMuted, kNoteSize);
    }
    if (hasUnsavedText() && !statusHasHint()) {
        text::TextStyle st = text::uiStyle(static_cast<int>(m.textPx(kNoteSize)), pal.accentBright);
        st.align = Qt::AlignLeft;
        const text::LaidText t = text::layoutText(strings::notSavedYet(), st, unsaved_.width(), 1);
        t.paint(&p, QPointF(unsaved_.left(), unsaved_.top() + (unsaved_.height() - t.height()) / 2));
    }
}

}  // namespace mithnah::library
