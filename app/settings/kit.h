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

// The sizes these screens share (design px at 1920x1080, the wall of 1.0.6): a row's label and value, and a section note or hint.
inline constexpr double kRowText = 40;
inline constexpr double kNoteText = 32;
inline constexpr double kButtonMinText = 30;   ///< a label too wide for its button shrinks to fit, never below this
inline constexpr double kFocusBar = 16;        ///< the width of the bar at the start (the right) of the focused row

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
/// style() for a sentence that explains, in the app's own words: its lines stand closer (TextStyle::snug). Never for words somebody typed.
text::TextStyle noteStyle(const Look& look, double designPx, const QColor& color, Qt::Alignment align = Qt::AlignRight);
/// A screen's or a dialog's title: the strong weight. Measure it with this too.
text::TextStyle titleStyle(const Look& look, double designPx, const QColor& color, Qt::Alignment align = Qt::AlignHCenter);
/// Height of one line of a UI text of design size `designPx` (the policy pitch).
int linePitch(const Look& look, double designPx, bool snug = false);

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

/// drawLine at the largest size from `designPx` down to `minDesignPx` at which `s` is one line (never cut where it can shrink instead). `raised`: the line
/// box has more room under the letters than over them, so in a row the words look low; they are raised by a tenth of their size where the rect has that to spare.
void drawFit(QPainter* p, const Look& look, const QRect& rect, const QString& s, double designPx, double minDesignPx, const QColor& color,
             Qt::Alignment align = Qt::AlignRight, bool strong = false, bool raised = false);

enum class ButtonKind { Normal, Primary, Danger, Chosen };   ///< Chosen: the one of a pair that holds now, filled with the highlight
/// The ground of everything that is pressed: shell::paintPressable in this palette.
void drawPressable(QPainter* p, const Look& look, const QRect& r, const QColor& fill, bool focused);
/// A button: drawPressable with a centred label. `focused` (keyboard focus) draws the thick ring in the highlight
/// and the label in bold.
void drawButton(QPainter* p, const Look& look, const QRect& r, const QString& label, ButtonKind kind, bool focused, bool enabled = true,
                double designPx = theme::type::kBody);
/// The ground of a dialog or a panel (no frame).
void drawCard(QPainter* p, const Look& look, const QRect& r, bool raised = true);
/// An on/off switch drawn in `r` (RTL: "on" is at the left, the direction the thumb moves is irrelevant to the operator: the label says it).
void drawSwitch(QPainter* p, const Look& look, const QRect& r, bool on, bool focused, bool enabled = true);
/// The «+» or «-» of a button that adds or takes away, in the middle of `r`: drawn, not written (the font has no minus sign to rely on).
void drawSign(QPainter* p, const Look& look, const QRect& r, bool plus, const QColor& color);
/// The ground of a row or a list item: a lighter ground and no frame. The focused one is lighter still and carries a thick bar in the highlight at its start
/// (the right), so it is seen from across the room and not by colour alone; its text is drawn bold by the caller. `pressable`: it is drawPressable.
void drawRowGround(QPainter* p, const Look& look, const QRect& r, bool focused, bool pressable = false);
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
void styleLineEdit(QLineEdit* edit, const Look& look, double designPx = kRowText);

}  // namespace mithnah::settings::kit
