#include "wall/wall_layout.h"

#include <algorithm>

#include "shell/floating_menu.h"
#include "wall/wall_format.h"
#include "wall/wall_looks.h"

namespace mithnah::wall {

namespace {
/// Where the baseline stands below the middle of a line, in em: half of the UI font's ascent less its descent (1.069 and 0.634 of the em, the same in
/// the regular and the bold file). It is how the approved pages placed their lines, so the numbers of the design can be used as they are.
constexpr double kBaselineEm = (1.069 - 0.634) / 2;
double baseIn(double top, double lineHeight, double px) { return top + lineHeight / 2 + kBaselineEm * px; }
}  // namespace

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
    const bool bottomUsed = in.eventToday || in.announcement || notices == 0;
    const double kb = notices >= 2 ? std::min(k, 1.0) : k;            // several notices do not grow with the text size: the prayers need the room
    const double pitch = 62 * kb;                                     // between an announcement's two lines
    const bool two = in.announcement && in.announcementLines > 1 && L.announcementMaxLines > 1;
    const double lineTop = H - 148, lineBottom = H - 8;
    double stackTop = lineTop;                                        // where the prayers must end
    if (bottomUsed) {
        const double top = lineTop - (two ? pitch : 0);
        const double closeW = in.announcement ? 76 : 0;
        L.bottom = rect(textLeft, top, textW, lineBottom - top);
        L.bottomLine = slot(textLeft, two ? lineTop + 4 : top, textW, lineBottom - (two ? lineTop + 4 : top), lastBase, kBottom * kb);
        L.bottomLarge = slot(textLeft, lineTop, textW, lineBottom - lineTop, H - 1080 + baseIn(954, 70, kMartyrdom), kMartyrdom * kb);
        if (in.announcement) {
            L.bottomClose = rect(textLeft, lastBase - 52, 64, 64);
            const QRectF line = rect(textLeft + closeW, top, textW - closeW, lineBottom - top);
            L.bottomLine.box = line;                                  // the two lines share the box; each stands on its own baseline
            if (two) {
                L.bottomLine.px = kBottomTwoLines * kb * u;
                L.bottomUpper = Slot{line, (lastBase - pitch) * u, kBottomTwoLines * kb * u};
            }
        }
        stackTop = top;
    }
    if (notices > 0) {
        const double rowH = std::max(54.0, 62 * kb);
        const double noticePx = std::max(40.0, kNotice * kb);         // a warning is read from across the hall at every text size
        const int above = bottomUsed ? notices : notices - 1;         // with nothing to say, the bottom line's place is the lowest notice's
        double y = stackTop - above * rowH;
        stackTop = y;
        int left = above;
        for (auto item : {std::make_pair(in.timeWarning, &L.timeWarning), std::make_pair(in.notice, &L.notice)}) {
            if (!item.first) continue;
            if (left-- > 0) {
                *item.second = slot(kMargin, y, W - 2 * kMargin, rowH, baseIn(y, rowH, noticePx), noticePx);
                y += rowH;
            } else {
                *item.second = slot(textLeft, lineTop, textW, lineBottom - lineTop, lastBase, noticePx);
            }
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
    const double m = std::min(k, room / (hasNext ? 394.0 : 318.0));
    L.content = m;
    const double y0 = top + std::max(0.0, (room - 420 * m) / 2);
    const double inner = W - 2 * kColumnsMargin;
    const int last = in.cells - 1;
    double fixed = 0;
    int shared = in.cells;
    if (hasNext) {
        fixed += kNextColumn;
        --shared;
    }
    if (in.next != last) {
        fixed += kMidnightColumn;
        --shared;
    }
    const double share = shared > 0 ? (inner - fixed) / shared : 0;
    double x = W - kColumnsMargin;                                    // from the right
    L.cells.resize(in.cells);                                         // not push_back: gcc 11 warns falsely inside QVector there
    WallLayout::Cell* cells = L.cells.data();
    for (int i = 0; i < in.cells; ++i) {
        WallLayout::Cell& c = cells[i];
        c.next = hasNext && i == in.next;
        const double w = c.next ? kNextColumn : i == last ? kMidnightColumn : share;
        x -= w;
        const double pad = 4;
        auto line = [&](double from, double to, double base, double px) {
            return slot(x + pad, y0 + m * from, w - 2 * pad, m * (to - from), y0 + m * base, m * px);
        };
        c.box = rect(x, y0, w, std::min(room - (y0 - top), 420 * m));
        if (c.next) {
            c.name = line(2, 136, baseIn(26, 112, kNextName), kNextName);
            c.time = line(136, 272, baseIn(138, 150, kNextTime), kNextTime);
            L.remaining = line(274, 394, baseIn(288, 96, kRemaining), kRemaining);
        } else {
            c.name = line(62, 180, baseIn(76, 100, kCellName), kCellName);
            c.time = line(182, 310, baseIn(176, 130, kCellTime), kCellTime);
        }
    }
    return L;
}

}  // namespace mithnah::wall
