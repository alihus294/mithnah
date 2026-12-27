#include "wall/wall_layout.h"

#include <algorithm>
#include <initializer_list>

#include "shell/floating_menu.h"
#include "wall/wall_format.h"
#include "wall/wall_looks.h"

namespace mithnah::wall {

namespace {
/// Where the baseline stands below the middle of a line, in em: half of the UI font's ascent less its descent (1.069 and 0.634 of the em, the same in
/// the regular and the bold file). It is how the approved pages placed their lines, so the numbers of the design can be used as they are.
constexpr double kBaselineEm = (1.069 - 0.634) / 2;
double baseIn(double top, double lineHeight, double px) { return top + lineHeight / 2 + kBaselineEm * px; }

/// The advances of the bold digits from ٠ to ٩, of the round colon (shell::kColonEm), and of the bold names of the five cells, in em.
constexpr double kDigitEm[] = {0.358, 0.343, 0.453, 0.507, 0.450, 0.402, 0.476, 0.485, 0.485, 0.456};
constexpr double kColonEm = 0.22;
constexpr double kNameEm[] = {1.97, 2.75, 2.00, 2.57, 4.75};
constexpr double kWidestTimeEm = 4 * 0.507 + kColonEm;
}  // namespace

double timeEm(const QString& time) {
    double em = 0;
    bool colon = false;
    for (const QChar c : time) {
        const int digit = c.unicode() - 0x0660;
        if (digit >= 0 && digit <= 9) em += kDigitEm[digit];
        else if (c == QLatin1Char(':') && !colon) colon = true;
        else return kWidestTimeEm;
    }
    return colon ? em + kColonEm : kWidestTimeEm;
}

double nameEm(int cell) { return cell >= 0 && cell < 5 ? kNameEm[cell] : 4.75; }

QVector<QRectF> WallLayout::zones() const {
    QVector<QRectF> out;
    for (const QRectF& r : {logo, clock.box, mosque.box, date.box, gregorian.box, prayerRow, timeWarning.box, notice.box, bottom, menu})
        if (!r.isEmpty()) out.push_back(r);
    return out;
}

WallLayout computeLayout(const LayoutInput& in) {
    using namespace design;
    WallLayout L;
    L.size = in.size;
    const double u = std::min(in.size.width() / 1920.0, in.size.height() / 1080.0);
    L.unit = u;
    const double k = in.textScale / kDesignTextScale;
    L.textFactor = k;
    const double W = in.size.width() / u, H = in.size.height() / u;   // the window in design px: at least 1920 x 1080
    L.channel = channelY(in.size);
    const double channel = L.channel / u;                             // 500 on a 16:9 wall

    auto rect = [u](double x, double y, double w, double h) { return QRectF(x * u, y * u, w * u, h * u); };
    auto slot = [&](double x, double y, double w, double h, double base, double px) { return Slot{rect(x, y, w, h), base * u, px * u}; };

    // ---- now: above the channel. The block of 490 stands in the middle of a taller zone ----
    const double dy = std::max(0.0, (channel - 500) / 2);
    // centred on 830 with room for the drift. The star ends before it, but on a very wide or a tall window the plate, and the star, are larger.
    // In a tall window (portrait, which no mosque screen of ours is) the clock keeps its size and lies over the star's edge.
    const double star = 290 * std::max(in.size.width() / 1920.0, in.size.height() / 1080.0) / u;
    const double clockLeft = std::max(415.0, std::min(star, 427 + (W - 1920))), clockRight = clockLeft + 827;
    L.clock = slot(clockLeft, 40 + dy, clockRight - clockLeft, 390, baseIn(78, 370, kClock) + dy, kClock);
    const double right = W - kMargin, sideLeft = 1254 + (W - 1920), sideW = right - sideLeft;
    double nameW = sideW;
    if (in.hasLogo) {
        const double h = 96, w = std::min(160.0, h * std::max(0.1, in.logoAspect));
        L.logo = rect(right - w, 44 + dy, w, std::min(h, w / std::max(0.1, in.logoAspect)));
        nameW -= w + 24;
    }
    const double nameTop = 8 + dy, nameH = 196;
    L.mosque = slot(sideLeft, nameTop, nameW, nameH, baseIn(44, 96, kMosque) + dy + (k - 1) * 20, kMosque * k);
    auto nameLines = [&](int n, double px, double pitch, double first) {
        QVector<Slot> out;
        for (int i = 0; i < n; ++i) out.push_back(slot(sideLeft, nameTop, nameW, nameH, first + dy + i * pitch * k, px * k));
        return out;
    };
    L.mosqueTwo = nameLines(2, kMosqueLong, 66, baseIn(30, 66, kMosqueLong) + (k - 1) * 35);
    L.mosqueThree = nameLines(3, kMosqueLongest, 56, 50 + (k - 1) * 20);
    L.announcementMaxLines = in.announcementMaxLines();
    L.date = slot(sideLeft, 206 + dy, sideW, 112, baseIn(212, 100, kDate) + dy + (k - 1) * 15, kDate * k);
    L.gregorian = slot(sideLeft, 320 + dy, sideW, 110, baseIn(316, 76, kGregorian) + dy + (k - 1) * 30, kGregorian * k);

    // ---- the bottom line and the notices above it, from the window's lower edge ----
    L.menu = QRectF(shell::menuPillRect(in.size));
    const double textLeft = L.menu.right() / u + 24, textW = right - textLeft;
    const double lastBase = H - 1080 + baseIn(962, 70, kBottom);
    const int notices = int(in.timeWarning) + int(in.notice);
    const double kb = notices >= 2 ? std::min(k, 1.0) : k;            // several notices do not grow with the text size: the prayers need the room
    const double pitch = 62 * kb;                                     // between an announcement's two lines
    const bool two = in.announcement && in.announcementLines > 1 && L.announcementMaxLines > 1;
    const double lineTop = H - 148, lineBottom = H - 8;
    const double bottomTop = lineTop - (two ? pitch : 0);
    const double closeW = in.announcement ? 76 : 0;
    L.bottom = rect(textLeft, bottomTop, textW, lineBottom - bottomTop);
    L.bottomLine = slot(textLeft, two ? lineTop + 4 : bottomTop, textW, lineBottom - (two ? lineTop + 4 : bottomTop), lastBase, kBottom * kb);
    L.bottomLarge = slot(textLeft, lineTop, textW, lineBottom - lineTop, H - 1080 + baseIn(954, 70, kMartyrdom), kMartyrdom * kb);
    if (in.announcement) {
        L.bottomClose = rect(textLeft, lastBase - 52, 64, 64);
        const QRectF line = rect(textLeft + closeW, bottomTop, textW - closeW, lineBottom - bottomTop);
        L.bottomLine.box = line;                                  // the two lines share the box; each stands on its own baseline
        if (two) {
            L.bottomLine.px = kBottomTwoLines * kb * u;
            L.bottomUpper = Slot{line, (lastBase - pitch) * u, kBottomTwoLines * kb * u};
        }
    }
    double stackTop = bottomTop;                                        // where the prayers must end
    if (notices > 0) {
        const double rowH = std::max(54.0, 62 * kb);
        const double noticePx = std::max(40.0, kNotice * kb);         // a warning is read from across the hall at every text size
        double y = stackTop = bottomTop - notices * rowH;                   // above the bottom line, which no notice takes (ruling 893)
        for (auto item : {std::make_pair(in.timeWarning, &L.timeWarning), std::make_pair(in.notice, &L.notice)}) {
            if (!item.first) continue;
            *item.second = slot(kMargin, y, W - 2 * kMargin, rowH, baseIn(y, rowH, noticePx), noticePx);
            y += rowH;
        }
    }

    // ---- the prayers: between the channel and what stands at the bottom ----
    const double top = channel + 12, room = stackTop - top;
    L.prayerRow = rect(0, top, W, room);
    if (!in.prayersAvailable) {
        L.unavailable = rect(kMargin, top + 10, W - 2 * kMargin, room - 20);
        L.unavailablePx = kUnavailable * k * u;
        return L;
    }
    const bool hasNext = in.next >= 0 && in.next < in.cells;
    const int last = in.cells - 1;
    // the rows of the block, from its top: the names, the times (one baseline for all five), and what remains under the next one
    const double blockH = hasNext ? 350 : 248;
    const double inner = W - 2 * kColumnsMargin;
    // across: the same clear gap between neighbours, whatever the width of their times. The next prayer keeps the width of its remaining time while the
    // others have room beside it, then only its own time's; if the times still stand too close, all of them get smaller (ruling 896).
    QVector<double> timeHalf(in.cells), nameHalf(in.cells), half(in.cells);   // half widths, from the middle of the column
    double m = std::min(k, room / blockH), gap = 0, rightHalf = 0;
    auto place = [&](double nextHalf) {
        for (int i = 0; i < in.cells; ++i) {
            const bool next = hasNext && i == in.next;
            timeHalf[i] = in.timeEms.value(i, kWidestTimeEm) / 2 * m * (next ? kNextTime : kCellTime);
            nameHalf[i] = nameEm(i) / 2 * (next ? kNextName * m : std::min(kCellName * m, kCellNameMost));
            half[i] = next ? std::max(timeHalf[i], nextHalf) : timeHalf[i];
        }
        // at the two ends a name, or what remains, may be wider than its time
        auto end = [&](int i) { return std::max({half[i], nameHalf[i], hasNext && i == in.next ? kNextWidth / 2 : 0.0}); };
        rightHalf = end(0);
        double used = rightHalf - half[0] + end(last) - half[last];
        for (double h : half) used += 2 * h;
        gap = last > 0 ? (inner - used) / last : 0;
        if (gap < kTimesGapEm * kCellTime * m) return false;
        for (int i = 0; i < last; ++i)
            if (half[i] + gap + half[i + 1] - nameHalf[i] - nameHalf[i + 1] < kNamesGap) return false;
        return true;
    };
    while (!place(kNextWidth / 2) && !place(0) && m > 0.3) m -= 0.0025;
    L.content = m;
    const double y0 = top + std::max(0.0, (room - blockH * m) / 2);
    double x = W - kColumnsMargin - rightHalf;                        // the middle of the first column, from the right
    L.cells.resize(in.cells);                                         // not push_back: gcc 11 warns falsely inside QVector there
    WallLayout::Cell* cells = L.cells.data();
    for (int i = 0; i < in.cells; ++i) {
        WallLayout::Cell& c = cells[i];
        c.next = hasNext && i == in.next;
        const double pad = 4;                                         // a glyph may reach past its advance
        auto line = [&](double halfW, double from, double to, double base, double px) {
            return slot(x - halfW - pad, y0 + m * from, 2 * (halfW + pad), m * (to - from), y0 + m * base, px);
        };
        c.box = rect(x - half[i] - gap / 2, y0, 2 * half[i] + gap, blockH * m);
        if (c.next) {
            c.name = line(nameHalf[i], 0, 100, 70, m * kNextName);
            c.time = line(timeHalf[i], 100, 246, 232, m * kNextTime);
            L.remaining = line(kNextWidth / 2 - pad, 248, 350, 322, m * kRemaining);
        } else {
            c.name = line(nameHalf[i], 0, 118, hasNext ? 88 : 70, std::min(m * kCellName, kCellNameMost));
            c.time = line(timeHalf[i], 118, 248, 232, m * kCellTime);
        }
        if (i < last) x -= half[i] + gap + half[i + 1];
    }
    return L;
}

}  // namespace mithnah::wall
