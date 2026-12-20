// The small set of painted controls the settings, onboarding, pairing and help screens share (all text through text::layoutText with the
// policy line boxes; all colours and sizes from theme::). Immediate mode: a screen computes its rectangles, paints with these helpers and
// keeps the rectangles it needs for mouse hits. Nothing here owns state.
#pragma once

#include <QColor>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>

#include "text/text_layout.h"
#include "theme/theme_controller.h"

namespace mithnah::settings::kit {

/// Palette and metrics of one paint pass.
struct Look {
    Look(theme::ThemeController* theme, QSize window) : pal(theme->palette()), m(theme->metrics(window)) {}
    const theme::Palette& pal;
    theme::Metrics m;
    int px(double design) const { return static_cast<int>(m.px(design)); }            ///< spacing, radii, chrome
    int textPx(double design) const;                                                   ///< text size (screen unit x text size), at least 10
};

/// A style for one line or block. `align` is physical (Qt::AlignRight is where Arabic starts).
text::TextStyle style(const Look& look, double designPx, const QColor& color, Qt::Alignment align = Qt::AlignRight);
/// Height of one line of a UI text of design size `designPx` (the policy pitch).
int linePitch(const Look& look, double designPx);

/// Where the ink of a set of texts lies around the BASELINE of their line: `above` rows above it, `below` rows below it, each rounded outwards to whole pixels plus
/// kInkMargin row for antialiasing. The union over every text in `samples`, each drawn alone by the painter's own layout (text::rasterInk) at the pixel size of
/// `designPx`, measured from the baseline Qt itself uses (never from a line top: the font carries two ascents, and which one a platform takes is its own business).
/// Cached by size and samples. A box of height() rows holds everything the samples can show when drawInkLine puts the baseline `above` rows under its top.
inline constexpr int kInkMargin = 1;
struct InkSpan {
    int above = 0;
    int below = 0;
    int height() const { return above + below; }
};
InkSpan inkSpan(const Look& look, double designPx, const QStringList& samples);
/// One line placed by its ink box: the baseline on the whole pixel rect.top() + span.above. For text with no stacked marks that has to sit in a box of exactly its own ink
/// (the clock's time and date, ruling 749).
void drawInkLine(QPainter* p, const QRect& rect, const QString& s, const text::TextStyle& st, const InkSpan& span);
/// One line in `rect`, centred vertically by the policy line box; longer text is cut after the first line.
void drawLine(QPainter* p, const QRect& rect, const QString& s, const text::TextStyle& st);
/// A block wrapped to `rect.width()` from rect.top(); returns the height used.
int drawBlock(QPainter* p, const QRect& rect, const QString& s, const text::TextStyle& st);
int blockHeight(const QString& s, const text::TextStyle& st, int width);

enum class ButtonKind { Normal, Primary, Danger };
/// A rounded button with a centred label. `focused` draws the thick accent ring (keyboard focus).
void drawButton(QPainter* p, const Look& look, const QRect& r, const QString& label, ButtonKind kind, bool focused, bool enabled = true,
                double designPx = theme::type::kBody);
/// A card (raised surface with a hairline).
void drawCard(QPainter* p, const Look& look, const QRect& r, bool raised = true);
/// An on/off switch drawn in `r` (RTL: "on" is at the left, the direction the thumb moves is irrelevant to the operator: the label says it).
void drawSwitch(QPainter* p, const Look& look, const QRect& r, bool on, bool focused, bool enabled = true);
/// A focus ring around `r` (rows, list items).
void drawFocusRing(QPainter* p, const Look& look, const QRect& r);
/// A line edit that ACCEPTS Enter/Return after handling it. QLineEdit ignores those keys so a parent can use them; MainWindow then routes the
/// propagated key again, and by then the screen has already moved on (a stage changed, a dialog closed), so Enter would act twice
/// (found by the ASan run: the first-run screen saved on the Enter that had only picked the city).
class LineEdit : public QLineEdit {
public:
    using QLineEdit::QLineEdit;

protected:
    void keyPressEvent(QKeyEvent* e) override {
        QLineEdit::keyPressEvent(e);
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) e->accept();
    }
};

/// Colours, bundled font and right-to-left alignment of a line edit (the only widget text of the app: typing needs a real editor).
void styleLineEdit(QLineEdit* edit, const Look& look, double designPx = 40);

}  // namespace mithnah::settings::kit
