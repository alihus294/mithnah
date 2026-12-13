#include "onboarding/location_overlay.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>

#include "config/region_profile.h"
#include "onboarding/strings_ar.h"
#include "settings/kit.h"
#include "shell/place_text.h"
#include "text/arabic_digits.h"

namespace mithnah::onboarding {

namespace kit = mithnah::settings::kit;

namespace {
constexpr int kMaxResults = 40;
constexpr int kCoordsRowId = -1;
constexpr int kSecondRowId = -2;  // skip (first run) or close (settings)

QString coordText(double v) { return text::ltrIsolate(text::toArabicIndic(QString::number(v, 'f', 4))); }
}  // namespace

void QueryEdit::keyPressEvent(QKeyEvent* e) {
    switch (e->key()) {
        case Qt::Key_Up: emit moveRequested(-1); e->accept(); return;
        case Qt::Key_Down: emit moveRequested(1); e->accept(); return;
        case Qt::Key_PageUp: emit moveRequested(-5); e->accept(); return;
        case Qt::Key_PageDown: emit moveRequested(5); e->accept(); return;
        default: settings::kit::LineEdit::keyPressEvent(e);
    }
}

LocationOverlay::LocationOverlay(shell::FeatureHost& host, OnboardingHub* hub, Mode mode, QWidget* parent)
    : shell::Overlay(mode == Mode::Onboarding ? QString::fromLatin1(shell::ids::kOnboarding) : QString::fromLatin1(ids::kLocationPicker),
                     mode == Mode::Onboarding ? shell::level::kOnboarding : shell::level::kModal, parent),
      host_(host),
      hub_(hub),
      mode_(mode),
      query_(new QueryEdit(this)),
      lat_(new kit::LineEdit(this)),
      lng_(new kit::LineEdit(this)),
      name_(new kit::LineEdit(this)) {
    setFocusPolicy(Qt::StrongFocus);
    for (QLineEdit* e : {static_cast<QLineEdit*>(query_), lat_, lng_, name_}) {
        e->setFrame(false);
        e->setLayoutDirection(Qt::RightToLeft);
        e->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    name_->setMaxLength(config::kMaxLocationName + 20);  // longer is refused with a message, not silently cut
    query_->setMaxLength(60);
    query_->setPlaceholderText(str(Str::SearchHint));   // drawn by the edit itself: the card painted behind it is covered by the opaque edit
    lat_->setMaxLength(24);
    lng_->setMaxLength(24);
    connect(query_, &QLineEdit::textChanged, this, [this](const QString& q) {
        selected_ = 0;
        first_ = 0;
        button_ = -1;
        Q_UNUSED(q);
        rebuildItems();
        update();
    });
    connect(query_, &QLineEdit::returnPressed, this, [this] { activate(); });
    connect(query_, &QueryEdit::moveRequested, this, [this](int d) { moveSelection(d); });
    connect(lat_, &QLineEdit::returnPressed, this, [this] { lng_->setFocus(); });
    connect(lng_, &QLineEdit::returnPressed, this, [this] { name_->setFocus(); });
    connect(name_, &QLineEdit::returnPressed, this, [this] { submitCoords(); });
    for (QLineEdit* e : {lat_, lng_, name_}) connect(e, &QLineEdit::textChanged, this, [this] {
        if (!error_.isEmpty()) {
            error_.clear();
            update();
        }
    });
    connect(&host_.theme, &theme::ThemeController::changed, this, [this] { layoutWidgets(); update(); });
    // the first run is answered elsewhere (a phone, an import): nothing is left to ask
    connect(&host_.config, &config::ConfigStore::changed, this, [this] {
        if (mode_ == Mode::Onboarding && host_.config.config().onboardingCompleted) finish();
    });

    cities_ = hub_ ? hub_->cities() : nullptr;
    button_ = -1;
    if (mode_ == Mode::Onboarding && !config::buildRegion().placeNameAr.isEmpty()) {   // the first thing a new mosque is asked (ruling 174)
        stage_ = Stage::Region;
        button_ = 0;   // «نعم»
    }
    rebuildItems();
    rebuildKeys();
}

// ---- items and stages ------------------------------------------------------------------------------------------------------------

void LocationOverlay::rebuildItems() {
    items_.clear();
    if (stage_ != Stage::Search) return;
    if (cities_) {
        const QString q = query_->text();
        if (q.trimmed().isEmpty()) {
            for (const Shortcut& s : cities_->shortcuts()) {
                const auto city = cities_->byId(s.cityId);
                if (!city) continue;
                Item it;
                it.label = s.labelAr;
                it.detail = shell::place::countryNameAr(city->country);
                it.cityId = city->id;
                items_.push_back(it);
            }
        } else {
            for (const City& c : cities_->search(q, kMaxResults)) {
                Item it;
                it.label = c.displayName();
                it.detail = shell::place::countryNameAr(c.country);   // the Latin spelling is the label only when there is no Arabic name
                it.cityId = c.id;
                items_.push_back(it);
            }
        }
    }
    selected_ = std::clamp(selected_, 0, std::max(0, static_cast<int>(items_.size()) - 1));
}

void LocationOverlay::setStage(Stage s) {
    stage_ = s;
    error_.clear();
    button_ = (s == Stage::Search) ? -1 : 0;
    rebuildItems();
    rebuildKeys();
    layoutWidgets();
    if (s == Stage::Search) query_->setFocus(Qt::OtherFocusReason);
    else if (s == Stage::Coords) lat_->setFocus(Qt::OtherFocusReason);
    else setFocus(Qt::OtherFocusReason);
    update();
}

const shell::KeyMap& LocationOverlay::searchKeys() {
    static const shell::KeyMap map = [] {
        shell::KeyMap m;
        m.add({Qt::Key_Up}, QStringLiteral("up"), str(Str::KeyUp));
        m.add({Qt::Key_Down}, QStringLiteral("down"), str(Str::KeyDown));
        m.add({Qt::Key_Return, Qt::Key_Enter}, QStringLiteral("activate"), str(Str::KeyChoose));
        m.add({Qt::Key_Left, Qt::Key_Right}, QStringLiteral("switch"), str(Str::KeySwitch));
        return m;
    }();
    return map;
}

void LocationOverlay::rebuildKeys() {
    keys_ = shell::KeyMap();
    switch (stage_) {
        case Stage::Search:
            keys_ = searchKeys();
            break;
        case Stage::Region:
        case Stage::Confirm:
        case Stage::SkipConfirm:
            keys_.add({Qt::Key_Left, Qt::Key_Right}, QStringLiteral("switch"), str(Str::KeySwitch));
            keys_.add({Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}, QStringLiteral("activate"), str(Str::KeyChoose));
            break;
        case Stage::Coords: break;  // the fields own the keys
    }
}

QString LocationOverlay::buttonLabel(int i) const {
    switch (stage_) {
        case Stage::Search:
            return i == 0 ? str(Str::CoordsButton) : (mode_ == Mode::Onboarding ? str(Str::Skip).arg(config::buildRegion().placeNameAr) : str(Str::Close));
        case Stage::Region: return i == 0 ? str(Str::RegionYes) : str(Str::RegionNo);
        case Stage::Confirm: return i == 0 ? str(Str::ConfirmYes) : str(Str::ConfirmNo);
        case Stage::Coords: return i == 0 ? str(Str::Save) : str(Str::Back);
        case Stage::SkipConfirm: return i == 0 ? str(Str::SkipNo) : str(Str::SkipYes);
    }
    return QString();
}

void LocationOverlay::setQuery(const QString& query) { query_->setText(query); }

void LocationOverlay::select(int index) {
    if (items_.isEmpty()) return;
    selected_ = std::clamp(index, 0, static_cast<int>(items_.size()) - 1);
    button_ = -1;
    ensureVisible();
    update();
}

void LocationOverlay::moveSelection(int delta) {
    if (stage_ != Stage::Search) return;
    if (button_ >= 0) {  // up from the buttons returns to the list
        if (delta < 0) {
            button_ = -1;
            query_->setFocus();
            update();
        }
        return;
    }
    const int last = static_cast<int>(items_.size()) - 1;
    if (delta > 0 && selected_ >= last) {  // down past the end reaches the two buttons
        button_ = 0;
        setFocus(Qt::OtherFocusReason);
        update();
        return;
    }
    select(selected_ + delta);
}

void LocationOverlay::ensureVisible() {
    const Layout l = computeLayout();
    if (l.visibleRows <= 0) return;
    if (selected_ < first_) first_ = selected_;
    if (selected_ >= first_ + l.visibleRows) first_ = selected_ - l.visibleRows + 1;
    first_ = std::max(0, first_);
}

void LocationOverlay::choose(int index) {
    if (index < 0 || index >= items_.size() || !cities_) return;
    const auto city = cities_->byId(items_[index].cityId);
    if (!city) return;
    pending_ = city;
    setStage(Stage::Confirm);
}

void LocationOverlay::activate() {
    switch (stage_) {
        case Stage::Search:
            if (button_ == 0) showCoords();
            else if (button_ == 1) { if (mode_ == Mode::Onboarding) askSkip(); else emit closeRequested(); }
            else if (!items_.isEmpty()) choose(selected_);
            break;
        case Stage::Region: button_ == 1 ? regionNo() : regionYes(); break;
        case Stage::Confirm: button_ == 1 ? confirmNo() : confirmYes(); break;
        case Stage::Coords: button_ == 1 ? back() : submitCoords(); break;
        case Stage::SkipConfirm: button_ == 1 ? skipYes() : skipNo(); break;
    }
}

bool LocationOverlay::onAction(const QString& a) {
    if (a == QLatin1String("up")) moveSelection(-1);
    else if (a == QLatin1String("down")) moveSelection(1);
    else if (a == QLatin1String("activate")) activate();
    else if (a == QLatin1String("switch")) {
        if (stage_ == Stage::Search) {
            if (button_ >= 0) { button_ = 1 - button_; update(); }
        } else {
            button_ = 1 - std::max(0, button_);
            update();
        }
    } else return false;
    return true;
}

// ---- stage actions ---------------------------------------------------------------------------------------------------------------

void LocationOverlay::regionYes() {
    if (stage_ != Stage::Region) return;
    const common::Status s = confirmDefaultLocation(host_.config, host_.clock);
    if (!s.ok()) {
        error_ = str(Str::SaveFailed);
        host_.errors().show(s.error());
        update();
        return;
    }
    finish();
}

void LocationOverlay::regionNo() {
    if (stage_ != Stage::Region) return;
    setStage(Stage::Search);
}

void LocationOverlay::confirmYes() {
    if (stage_ != Stage::Confirm || !pending_) return;
    LocationChoice c;
    c.lat = pending_->lat;
    c.lng = pending_->lng;
    c.name = pending_->displayName();
    c.zone = pending_->zone;
    c.source = QStringLiteral("city");
    save(c);
}

void LocationOverlay::confirmNo() {
    if (stage_ != Stage::Confirm) return;
    pending_.reset();
    setStage(Stage::Search);
}

void LocationOverlay::showCoords() {
    if (stage_ != Stage::Search && stage_ != Stage::Confirm) return;
    pending_.reset();
    const config::Config& c = host_.config.config();
    lat_->setText(coordText(c.location.lat).remove(QChar(0x2066)).remove(QChar(0x2069)));
    lng_->setText(coordText(c.location.lng).remove(QChar(0x2066)).remove(QChar(0x2069)));
    name_->clear();
    setStage(Stage::Coords);
}

void LocationOverlay::submitCoords() {
    if (stage_ != Stage::Coords) return;
    const auto lat = parseLatitude(lat_->text());
    if (!lat) { error_ = str(Str::ErrLat); lat_->setFocus(); update(); return; }
    const auto lng = parseLongitude(lng_->text());
    if (!lng) { error_ = str(Str::ErrLng); lng_->setFocus(); update(); return; }
    const QString name = name_->text().trimmed();
    if (name.size() > config::kMaxLocationName) { error_ = str(Str::ErrName); name_->setFocus(); update(); return; }
    LocationChoice c;
    c.lat = *lat;
    c.lng = *lng;
    c.name = name.isEmpty() ? str(Str::DefaultName) : name;
    c.source = QStringLiteral("manual");
    if (cities_) {
        if (const auto near = cities_->nearest(*lat, *lng)) c.zone = near->zone;  // the zone of the nearest listed city
    }
    save(c);
}

void LocationOverlay::askSkip() {
    if (mode_ != Mode::Onboarding || stage_ == Stage::SkipConfirm) return;
    skipFrom_ = stage_ == Stage::Region ? Stage::Region : Stage::Search;
    setStage(Stage::SkipConfirm);
}

void LocationOverlay::skipNo() {
    if (stage_ != Stage::SkipConfirm) return;
    setStage(skipFrom_);
}

void LocationOverlay::skipYes() {
    if (stage_ != Stage::SkipConfirm) return;
    const common::Status s = skipOnboarding(host_.config);
    if (!s.ok()) {
        error_ = str(Str::SaveFailed);
        host_.errors().show(s.error());
        update();
        return;
    }
    finish();
}

void LocationOverlay::back() {
    switch (stage_) {
        case Stage::Search:
        case Stage::Region:
            if (mode_ == Mode::Onboarding) askSkip();
            else emit closeRequested();
            break;
        case Stage::Confirm:
        case Stage::Coords:
        case Stage::SkipConfirm: setStage(Stage::Search); break;
    }
}

void LocationOverlay::save(const LocationChoice& choice) {
    const bool first = mode_ == Mode::Onboarding;
    const common::Status s = applyLocation(host_.config, host_.clock, choice, first, first && hub_ ? hub_->regions() : nullptr);
    if (!s.ok()) {
        error_ = str(Str::SaveFailed);
        host_.errors().show(s.error());
        update();
        return;
    }
    finish();
}

void LocationOverlay::finish() {
    done_ = true;
    emit closeRequested();
}

bool LocationOverlay::requestClose() {
    if (done_) return true;
    if (mode_ == Mode::Settings) {
        if (stage_ == Stage::Search) return true;
        back();
        return false;
    }
    back();  // first run: Esc goes back; at the first stage it asks to skip; nothing else closes it
    return false;
}

// ---- layout and painting ---------------------------------------------------------------------------------------------------------

LocationOverlay::Layout LocationOverlay::computeLayout() const {
    const kit::Look look(&host_.theme, window()->size());
    Layout l;
    const int margin = look.px(theme::space::k6);
    const int W = std::min(width() - 2 * margin, look.px(1500));
    const int x0 = (width() - W) / 2;
    int y = margin;
    const QString title = stage_ == Stage::Confirm ? str(Str::ConfirmTitle)
                          : stage_ == Stage::Region ? str(Str::RegionTitle).arg(config::buildRegion().placeNameAr)
                          : stage_ == Stage::Coords ? str(Str::CoordsTitle)
                          : stage_ == Stage::SkipConfirm ? str(Str::SkipTitle)
                          : (mode_ == Mode::Onboarding ? str(Str::Title) : str(Str::SettingsTitle));
    const int th = kit::blockHeight(title, kit::style(look, theme::type::kTitle, look.pal.textPrimary, Qt::AlignHCenter), W);
    l.title = QRect(x0, y, W, th);
    y += th;
    const QString sub = stage_ == Stage::Search ? (mode_ == Mode::Onboarding ? str(Str::Subtitle) : str(Str::SettingsSubtitle)) : QString();
    const int sh = kit::blockHeight(sub, kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter), W);
    l.subtitle = QRect(x0, y, W, sh);
    y += sh + look.px(theme::space::k3);
    const int btnH = kit::linePitch(look, theme::type::kBody) + look.px(26);
    const int btnW = (W - look.px(theme::space::k4)) / 2;
    const int gap = look.px(theme::space::k4);
    const int fieldH = kit::linePitch(look, 40) + look.px(16);
    const int bottom = height() - margin;
    l.buttons[0] = QRect(x0 + W - btnW, bottom - btnH, btnW, btnH);  // right: the main / safe choice
    l.buttons[1] = QRect(x0, bottom - btnH, btnW, btnH);
    const int contentBottom = bottom - btnH - gap;
    l.message = QRect(x0, contentBottom - kit::linePitch(look, theme::type::kSmall) * 2, W, kit::linePitch(look, theme::type::kSmall) * 2);
    switch (stage_) {
        case Stage::Search: {
            l.field = QRect(x0, y, W, fieldH);
            y += fieldH + gap;
            l.rowHeight = kit::linePitch(look, 40) + look.px(22);
            l.list = QRect(x0, y, W, std::max(0, l.message.top() - y));
            l.visibleRows = std::max(0, l.list.height() / l.rowHeight);
            break;
        }
        case Stage::Coords: {
            const int labelH = kit::linePitch(look, theme::type::kSmall);
            const int hintH = kit::blockHeight(str(Str::CoordsHint), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter), W);
            l.card = QRect(x0, y, W, hintH);
            y += hintH + gap;
            // latitude (right) and longitude (left) share a row so the three fields and the message fit a 720 px screen
            const int half = (W - gap) / 2;
            l.coordLabel[0] = QRect(x0 + W - half, y, half, labelH);
            l.coordLabel[1] = QRect(x0, y, half, labelH);
            l.coordField[0] = QRect(x0 + W - half, y + labelH, half, fieldH);
            l.coordField[1] = QRect(x0, y + labelH, half, fieldH);
            y += labelH + fieldH + gap / 2;
            l.coordLabel[2] = QRect(x0, y, W, labelH);
            l.coordField[2] = QRect(x0, y + labelH, W, fieldH);
            break;
        }
        case Stage::Region:
        case Stage::Confirm:
        case Stage::SkipConfirm: l.card = QRect(x0, y, W, std::max(0, contentBottom - y)); break;
    }
    return l;
}

void LocationOverlay::layoutWidgets() {
    if (width() <= 0) return;
    const kit::Look look(&host_.theme, window()->size());
    const Layout l = computeLayout();
    const int padX = look.px(12), padY = look.px(4);
    auto place = [&](QLineEdit* e, const QRect& r, bool visible) {
        e->setVisible(visible);
        if (!visible) return;
        kit::styleLineEdit(e, look, 40);
        e->setGeometry(r.adjusted(padX, padY, -padX, -padY));
    };
    place(query_, l.field, stage_ == Stage::Search && cities_ != nullptr);
    place(lat_, l.coordField[0], stage_ == Stage::Coords);
    place(lng_, l.coordField[1], stage_ == Stage::Coords);
    place(name_, l.coordField[2], stage_ == Stage::Coords);
}

void LocationOverlay::resizeEvent(QResizeEvent*) { layoutWidgets(); }

void LocationOverlay::focusInEvent(QFocusEvent*) {
    // the overlay manager gives the keyboard to the overlay itself: pass it on to the field the stage types in
    if (stage_ == Stage::Search && cities_ && button_ < 0) query_->setFocus(Qt::OtherFocusReason);
    else if (stage_ == Stage::Coords) lat_->setFocus(Qt::OtherFocusReason);
}

void LocationOverlay::showEvent(QShowEvent*) {
    layoutWidgets();
    if (stage_ == Stage::Search && cities_) query_->setFocus(Qt::OtherFocusReason);
    else setFocus(Qt::OtherFocusReason);
}

void LocationOverlay::paintEvent(QPaintEvent*) {
    const kit::Look look(&host_.theme, window()->size());
    const Layout l = computeLayout();
    QPainter p(this);
    p.fillRect(rect(), look.pal.bgBase);
    p.setRenderHint(QPainter::Antialiasing);

    const QString title = stage_ == Stage::Confirm ? str(Str::ConfirmTitle)
                          : stage_ == Stage::Region ? str(Str::RegionTitle).arg(config::buildRegion().placeNameAr)
                          : stage_ == Stage::Coords ? str(Str::CoordsTitle)
                          : stage_ == Stage::SkipConfirm ? str(Str::SkipTitle)
                          : (mode_ == Mode::Onboarding ? str(Str::Title) : str(Str::SettingsTitle));
    kit::drawBlock(&p, l.title, title, kit::style(look, theme::type::kTitle, look.pal.textPrimary, Qt::AlignHCenter));
    if (stage_ == Stage::Search)
        kit::drawBlock(&p, l.subtitle, mode_ == Mode::Onboarding ? str(Str::Subtitle) : str(Str::SettingsSubtitle),
                       kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter));

    const int pad = look.px(14);
    switch (stage_) {
        case Stage::Search: {
            if (!cities_) {
                kit::drawBlock(&p, l.list, str(Str::LoadFailed), kit::style(look, theme::type::kBody, look.pal.dangerText, Qt::AlignHCenter));
                break;
            }
            p.setBrush(look.pal.bgInset);
            p.setPen(QPen(query_->hasFocus() ? look.pal.accentBright : look.pal.hairlineBright, 3));
            p.drawRoundedRect(l.field, look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
            if (query_->text().isEmpty())
                kit::drawLine(&p, l.field.adjusted(pad, 0, -pad, 0), str(Str::SearchHint), kit::style(look, 34, look.pal.textFaint, Qt::AlignRight));
            // list
            p.save();
            p.setClipRect(l.list);
            const bool presets = query_->text().trimmed().isEmpty();
            int y = l.list.top();
            if (items_.isEmpty()) {
                kit::drawBlock(&p, l.list.adjusted(0, look.px(10), 0, 0), str(Str::NoResults), kit::style(look, theme::type::kBody, look.pal.textMuted, Qt::AlignHCenter));
            }
            for (int i = first_; i < items_.size() && y + l.rowHeight <= l.list.bottom() + 1; ++i, y += l.rowHeight) {
                const QRect r(l.list.left(), y, l.list.width(), l.rowHeight - look.px(6));
                const bool sel = i == selected_ && button_ < 0;
                p.setPen(QPen(sel ? look.pal.accentBright : look.pal.hairline, sel ? 3 : 1));
                p.setBrush(sel ? look.pal.primaryDeep : look.pal.bgSurface);
                p.drawRoundedRect(r, look.m.px(theme::radius::kMd), look.m.px(theme::radius::kMd));
                kit::drawLine(&p, r.adjusted(pad, 0, -pad, 0), items_[i].label, kit::style(look, 40, look.pal.textPrimary, Qt::AlignRight));
                kit::drawLine(&p, r.adjusted(pad, 0, -pad, 0), items_[i].detail, kit::style(look, 30, look.pal.textMuted, Qt::AlignLeft));
            }
            p.restore();
            kit::drawLine(&p, QRect(l.list.left(), l.list.top() - 0, l.list.width(), 0), QString(), kit::style(look, 30, look.pal.textMuted));
            Q_UNUSED(presets);
            kit::drawBlock(&p, l.message, str(Str::OfflineNote), kit::style(look, theme::type::kSmall, look.pal.textFaint, Qt::AlignHCenter));
            break;
        }
        case Stage::Confirm: {
            if (!pending_) break;
            kit::drawCard(&p, look, l.card);
            const QRect inner = l.card.adjusted(pad * 2, pad * 2, -pad * 2, -pad * 2);
            int y = inner.top();
            auto line = [&](const QString& label, const QString& value, double px) {
                const int h = kit::linePitch(look, px) + look.px(8);
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), label, kit::style(look, px, look.pal.textMuted, Qt::AlignRight));
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), value, kit::style(look, px, look.pal.textPrimary, Qt::AlignLeft));
                y += h;
            };
            kit::drawLine(&p, QRect(inner.left(), y, inner.width(), kit::linePitch(look, theme::type::kHeading)), pending_->displayName(),
                          kit::style(look, theme::type::kHeading, look.pal.accentBright, Qt::AlignHCenter));
            y += kit::linePitch(look, theme::type::kHeading) + look.px(12);
            // ruling 152: no code, no zone id, no Latin comma; a country the table does not know has no line
            const QString country = shell::place::countryNameAr(pending_->country);
            if (!country.isEmpty()) line(str(Str::ConfirmCountry), country, theme::type::kBody);
            line(str(Str::ConfirmCoords), shell::place::coordinatesText(pending_->lat, pending_->lng), theme::type::kBody);
            const QString zone = shell::place::zoneValue(pending_->zone, shell::place::defaultTzDir(), host_.clock.read().utc);
            if (!zone.isEmpty()) line(str(Str::ConfirmZone), zone, theme::type::kBody);
            break;
        }
        case Stage::Region: {
            // what "yes" confirms, from the config the screen will keep: the place, its point and its time
            kit::drawCard(&p, look, l.card);
            const QRect inner = l.card.adjusted(pad * 2, pad * 2, -pad * 2, -pad * 2);
            const config::Config& c = host_.config.config();
            int y = inner.top();
            const int hh = kit::linePitch(look, theme::type::kHeading);
            kit::drawLine(&p, QRect(inner.left(), y, inner.width(), hh), config::buildRegion().placeNameAr,
                          kit::style(look, theme::type::kHeading, look.pal.accentBright, Qt::AlignHCenter));
            y += hh + look.px(12);
            auto line = [&](const QString& label, const QString& value) {
                const int h = kit::linePitch(look, theme::type::kBody) + look.px(8);
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), label, kit::style(look, theme::type::kBody, look.pal.textMuted, Qt::AlignRight));
                kit::drawLine(&p, QRect(inner.left(), y, inner.width(), h), value, kit::style(look, theme::type::kBody, look.pal.textPrimary, Qt::AlignLeft));
                y += h;
            };
            line(str(Str::ConfirmCoords), shell::place::coordinatesText(c.location.lat, c.location.lng));
            const QString zone = shell::place::zoneValue(c.zone, shell::place::defaultTzDir(), host_.clock.read().utc);
            if (!zone.isEmpty()) line(str(Str::ConfirmZone), zone);
            y += look.px(12);
            kit::drawBlock(&p, QRect(inner.left(), y, inner.width(), std::max(0, inner.bottom() - y)), str(Str::RegionText),
                           kit::style(look, theme::type::kBody, look.pal.textSecondary, Qt::AlignHCenter));
            break;
        }
        case Stage::SkipConfirm:
            kit::drawCard(&p, look, l.card);
            kit::drawBlock(&p, l.card.adjusted(pad * 2, pad * 2, -pad * 2, -pad * 2), str(Str::SkipText).arg(config::buildRegion().placeNameAr), kit::style(look, theme::type::kBody, look.pal.textSecondary, Qt::AlignHCenter));
            break;
        case Stage::Coords: {
            kit::drawBlock(&p, l.card, str(Str::CoordsHint), kit::style(look, theme::type::kSmall, look.pal.textMuted, Qt::AlignHCenter));
            const QLineEdit* edits[3] = {lat_, lng_, name_};
            const Str labels[3] = {Str::Lat, Str::Lng, Str::Name};
            for (int i = 0; i < 3; ++i) {
                kit::drawLine(&p, l.coordLabel[i], str(labels[i]), kit::style(look, theme::type::kSmall, look.pal.textSecondary, Qt::AlignRight));
                p.setBrush(look.pal.bgInset);
                p.setPen(QPen(edits[i]->hasFocus() ? look.pal.accentBright : look.pal.hairlineBright, 3));
                p.drawRoundedRect(l.coordField[i], look.m.px(theme::radius::kSm), look.m.px(theme::radius::kSm));
            }
            break;
        }
    }
    if (!error_.isEmpty())
        kit::drawBlock(&p, l.message, error_, kit::style(look, theme::type::kSmall, look.pal.dangerText, Qt::AlignHCenter));
    for (int i = 0; i < 2; ++i) {
        const bool focus = button_ == i;
        kit::drawButton(&p, look, l.buttons[i], buttonLabel(i), i == 0 && stage_ != Stage::Search ? kit::ButtonKind::Primary : kit::ButtonKind::Normal, focus, true,
                        stage_ == Stage::Search ? 34 : theme::type::kBody);
    }
}

void LocationOverlay::mousePressEvent(QMouseEvent* e) {
    const Layout l = computeLayout();
    for (int i = 0; i < 2; ++i) {
        if (!l.buttons[i].contains(e->pos())) continue;
        button_ = i;
        activate();
        return;
    }
    if (stage_ == Stage::Search && l.list.contains(e->pos()) && l.rowHeight > 0) {
        const int idx = first_ + (e->pos().y() - l.list.top()) / l.rowHeight;
        if (idx >= 0 && idx < items_.size()) {
            select(idx);
            choose(idx);
        }
    }
}

void LocationOverlay::wheelEvent(QWheelEvent* e) {
    if (stage_ != Stage::Search) return;
    const Layout l = computeLayout();
    const int maxFirst = std::max(0, static_cast<int>(items_.size()) - l.visibleRows);
    first_ = std::clamp(first_ - (e->angleDelta().y() > 0 ? 1 : -1), 0, maxFirst);
    update();
    e->accept();
}

}  // namespace mithnah::onboarding
